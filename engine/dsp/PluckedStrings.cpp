#include "dsp/PluckedStrings.h"

#include <algorithm>

namespace label
{

using namespace model;

namespace
{
    constexpr double modelRate = 48000.0;   // the rate the numbers below were chosen at

    struct Mode { double hz, q, gain; };

    struct Design
    {
        double ring, reference, slope, longest; // seconds to fall 60 dB: ring * (reference / hz) ^ slope
        double damping;                         // how fast the high overtones go
        double position;                        // where it is plucked, along the string
        double dark, bright;                    // the plectrum's highest sound, softest and hardest
        double dry;
        std::array<Mode, 3> body;
        double release;                         // seconds to fall to 37% once let go
        double buzz;
        bool wideBridge;                        // the biwa's: the buzz lasts as long as the string
        double strike;
    };

    const Design& designOf (int instrument)
    {
        static const std::array<Design, PluckedStrings::numInstruments> designs { {
            { 3.6, 262.0, 0.45, 6.0, 0.07, 0.11, 2500.0, 9500.0, 1.0, { { { 185, 6, 1.4 }, { 410, 7, 1.1 }, { 930, 8, 0.8 } } }, 0.45, 0.35, false, 0.10 },
            { 1.7, 262.0, 0.50, 2.2, 0.03, 0.06, 9000.0, 9000.0, 0.5, { { { 520, 4, 1.2 }, { 980, 5, 1.2 }, { 1900, 6, 0.6 } } }, 0.10, 0.35, false, 0.45 },
            { 2.4, 130.0, 0.45, 3.2, 0.045, 0.07, 3500.0, 8500.0, 0.55, { { { 210, 4, 1.1 }, { 440, 5, 1.0 }, { 1150, 5, 0.7 } } }, 0.25, 0.55, true, 0.55 },
        } };
        return designs[(size_t) juce::jlimit (0, PluckedStrings::numInstruments - 1, instrument)];
    }

    double ringScale (double knob) { return std::exp2 (4.0 * (juce::jlimit (0.0, 1.0, knob) - 0.5)); } // a quarter to four times
    double fall (double t, double tau) { return std::exp (-t / tau); }
}

void PluckedStrings::prepare (double sampleRate)
{
    rate = sampleRate;
    juce::ignoreUnused (bodyGains()); // measured here, not when the first note comes
    voices.clear();
    voices.resize (mostVoices);
    for (auto& v : voices)
    {
        // The lowest key bent down as far as it goes, and room for the plectrum's place on it.
        v.line.assign ((size_t) (rate / hzOf (-12.0)) + 16, 0.0);
        v.pluck.assign ((size_t) (2.0 * rate / hzOf (0.0)) + 16, 0.0);
    }
    clear();
}

void PluckedStrings::clear()
{
    for (auto& v : voices)
        v.on = false;
    plucks.fill (0);
    pedal = false;
}

/** How much each instrument's body has to be turned up or down for every note to be as loud, every four
    semitones. Measured by playing them, once. */
const std::array<std::array<float, 33>, PluckedStrings::numInstruments>& PluckedStrings::bodyGains()
{
    static const auto gains = []
    {
        std::array<std::array<float, 33>, numInstruments> all {};
        PluckedStrings one;
        one.rate = modelRate;
        Voice voice;
        voice.line.assign ((size_t) (modelRate / hzOf (-12.0)) + 16, 0.0);
        voice.pluck.assign ((size_t) (2.0 * modelRate / hzOf (0.0)) + 16, 0.0);

        for (int i = 0; i < numInstruments; ++i)
            for (int n = 0; n < 33; ++n)
            {
                Settings s;
                s.instrument = i;
                s.buzz = i == koto ? 0.0 : 0.5;
                one.start (voice, s, juce::jmin (127, n * 4), 0.8, 1.0);
                voice.velocity = 0.0; // the string alone, without the plectrum's knock
                double peak = 1.0e-6;
                for (int k = 0; k < 6000; ++k)
                    peak = juce::jmax (peak, std::abs (one.next (voice, s)));
                all[(size_t) i][(size_t) n] = (float) (1.0 / peak);
            }
        return all;
    }();
    return gains;
}

void PluckedStrings::start (Voice& v, const Settings& s, int note, double velocity, double bodyGain)
{
    const auto& d = designOf (s.instrument);
    v.on = v.held = true;
    v.pedalled = v.fading = false;
    v.instrument = s.instrument;
    v.note = note;
    v.velocity = velocity;
    v.bodyGain = bodyGain;
    v.level = 1.0;
    v.at = v.played = 0;
    v.envelope = v.quiet = 0.0;
    v.frequency = hzOf (note);
    v.bent = 1.0e9;
    std::fill (v.line.begin(), v.line.end(), 0.0);
    v.noise.seed ((juce::uint32) (note + 1) * 131u + plucks[(size_t) note]++ * 7919u + (juce::uint32) s.instrument * 104729u);

    // The loss is per sample, so it is less at a higher rate for the same sound.
    v.damping = juce::jmin (0.5, d.damping * juce::square (rate / modelRate));
    const auto seconds = juce::jmin (d.longest, d.ring * std::pow (d.reference / v.frequency, d.slope)) * ringScale (s.ring);
    v.loss = std::pow (10.0, -3.0 / (v.frequency * seconds));
    tune (v, s.bend);

    // The plectrum: noise one period long, heard again upside down from the string's other end.
    const auto period = juce::jlimit (2, (int) v.pluck.size() / 2, (int) (rate / v.frequency));
    const auto place = juce::jmax (1, (int) (period * d.position));
    Filter soften;
    soften.set (d.dark + (d.bright - d.dark) * velocity, 0.707, rate);
    v.pluckLength = period + place;
    std::fill (v.pluck.begin(), v.pluck.begin() + v.pluckLength, 0.0);
    double peak = 1.0e-9;
    for (int i = 0; i < period; ++i)
    {
        soften.run (v.noise.next());
        const auto shaped = s.instrument == koto ? soften.low * std::pow (std::sin (juce::MathConstants<double>::pi * (i + 0.5) / period), 0.6) : soften.low;
        v.pluck[(size_t) i] += shaped;
        v.pluck[(size_t) (i + place)] -= 0.95 * shaped;
    }
    for (int i = 0; i < v.pluckLength; ++i)
        peak = juce::jmax (peak, std::abs (v.pluck[(size_t) i]));
    for (int i = 0; i < v.pluckLength; ++i)
        v.pluck[(size_t) i] /= peak;

    for (size_t i = 0; i < 3; ++i)
    {
        const auto& m = d.body[i];
        v.body[i].clear();
        v.body[i].set (m.hz, m.q, rate);
        // The low-pass side of the resonance: a body gives the lows below it too. `low` is q at its centre.
        v.bodyMix[i] = m.gain / (2.0 * std::sin (twoPi * m.hz / modelRate) * m.q);
    }
    v.buzzLow.clear();
    v.buzzHigh.clear();
    v.buzzHigh.set (d.wideBridge ? 900.0 : 1500.0, 0.6, rate);
    v.buzzLow.set (d.wideBridge ? 6500.0 : 7500.0, 0.6, rate);
    v.strike.clear();
    v.strikeTop.clear();
    v.strike.set (s.instrument == koto ? 1800.0 : 700.0, 0.707, rate);
    v.strikeTop.set (s.instrument == koto ? 7000.0 : s.instrument == shamisen ? 3500.0 : 5000.0, 0.707, rate);
}

/** Sets the loop's length for the note, bent: whole samples, and four weights for the part between two. */
void PluckedStrings::tune (Voice& v, double bend)
{
    if (juce::exactlyEqual (bend, v.bent))
        return;
    v.bent = bend;
    const auto period = juce::jlimit (3.2, (double) v.line.size() - 8.0, rate / (v.frequency * std::exp2 (bend / 12.0)));
    const auto length = period - 1.0; // the loss below takes one sample itself
    v.delay = juce::jmax (1, (int) length - 1);
    const auto d = length - v.delay;
    const std::array<double, 4> h { -(d - 1) * (d - 2) * (d - 3) / 6, d * (d - 2) * (d - 3) / 2, -d * (d - 1) * (d - 3) / 2, d * (d - 1) * (d - 2) / 6 };
    const std::array<double, 3> l { v.damping / 2, 1.0 - v.damping, v.damping / 2 };
    v.loop.fill (0.0);
    for (size_t i = 0; i < 4; ++i)
        for (size_t j = 0; j < 3; ++j)
            v.loop[i + j] += h[i] * l[j] * v.loss;
}

double PluckedStrings::next (Voice& v, const Settings& s)
{
    const auto& d = designOf (v.instrument);
    const auto size = (int) v.line.size();

    // The string.
    auto y = v.played < v.pluckLength ? v.pluck[(size_t) v.played] : 0.0;
    for (int i = 0, from = v.at - v.delay; i < 6; ++i, --from)
        y += v.loop[(size_t) i] * v.line[(size_t) (from < 0 ? from + size : from)];
    v.line[(size_t) v.at] = y;
    if (++v.at == size)
        v.at = 0;

    // It grazes the neck or the bridge, and rattles there.
    auto sound = y;
    if (const auto amount = 2.0 * s.buzz * d.buzz; amount > 0.0)
    {
        double rattle;
        if (d.wideBridge)
        {
            v.envelope += (y * y - v.envelope) * juce::jmin (1.0, twoPi * 18.0 / rate);
            const auto loud = std::sqrt (juce::jmax (v.envelope, 1.0e-9));
            rattle = std::tanh (7.0 * juce::jmax (y / loud / 3.0 - 0.22, 0.0)) * loud * 3.0;
        }
        else
            rattle = std::tanh (5.0 * juce::jmax (y - 0.12, 0.0));
        v.buzzHigh.run (rattle);
        v.buzzLow.run (v.buzzHigh.high);
        sound += amount * v.buzzLow.low;
    }

    // The body.
    auto out = d.dry * sound;
    for (size_t i = 0; i < 3; ++i)
    {
        v.body[i].run (sound);
        out += v.bodyMix[i] * v.body[i].low;
    }
    out *= v.bodyGain;

    // The plectrum itself, knocking on the skin or the wood.
    if (const auto t = v.played / rate; t < 0.12 && v.velocity > 0.0)
    {
        v.strike.run (v.noise.next());
        v.strikeTop.run (v.instrument == shamisen ? v.noise.next() : v.strike.high);
        const auto scrape = v.strikeTop.low;
        const auto knock = v.instrument == koto     ? scrape * fall (t, 0.003)
                         : v.instrument == shamisen ? std::sin (twoPi * 240.0 * t) * fall (t, 0.018) + 0.5 * scrape * fall (t, 0.007)
                                                    : std::sin (twoPi * 185.0 * t) * fall (t, 0.020) + 0.6 * std::sin (twoPi * 430.0 * t) * fall (t, 0.011) + 0.7 * scrape * fall (t, 0.006);
        out += d.strike * v.velocity * knock;
    }

    ++v.played;
    return out;
}

void PluckedStrings::noteOn (const Settings& s, int note, float velocity)
{
    if (voices.empty() || ! juce::isPositiveAndBelow (note, 128))
        return;

    // The same string again: what it was doing stops.
    int ringing = 0;
    Voice* oldest = nullptr;
    for (auto& v : voices)
    {
        if (! v.on || v.fading)
            continue;
        if (v.note == note)
        {
            v.fading = true;
            continue;
        }
        ++ringing;
        if (oldest == nullptr || v.age < oldest->age)
            oldest = &v;
    }
    if (ringing >= mostRinging && oldest != nullptr)
        oldest->fading = true;

    // A free one, or the one that has faded furthest.
    auto* use = &voices.front();
    for (auto& v : voices)
    {
        if (! v.on)
        {
            use = &v;
            break;
        }
        if (v.fading && (! use->fading || v.level < use->level))
            use = &v;
    }

    const auto& gains = bodyGains()[(size_t) juce::jlimit (0, numInstruments - 1, s.instrument)];
    const auto place = note / 4;
    const auto between = (note % 4) / 4.0;
    start (*use, s, note, velocity, gains[(size_t) place] + (gains[(size_t) juce::jmin (32, place + 1)] - gains[(size_t) place]) * between);
    use->age = ++clock;
}

void PluckedStrings::letGo (Voice& v)
{
    v.held = false;
    v.pedalled = pedal;
}

void PluckedStrings::noteOff (int note)
{
    for (auto& v : voices)
        if (v.on && v.held && v.note == note)
            letGo (v);
}

void PluckedStrings::setPedal (bool down)
{
    pedal = down;
    if (! down)
        for (auto& v : voices)
            v.pedalled = false;
}

void PluckedStrings::releaseAll()
{
    pedal = false;
    for (auto& v : voices)
        v.held = v.pedalled = false;
}

void PluckedStrings::fadeAll()
{
    releaseAll();
    for (auto& v : voices)
        v.fading = true;
}

void PluckedStrings::render (const Settings& s, float* out, int count)
{
    const auto fast = std::exp (-1.0 / (0.004 * rate));
    for (auto& v : voices)
    {
        if (! v.on)
            continue;

        tune (v, s.bend);
        const auto slow = std::exp (-1.0 / (designOf (v.instrument).release * ringScale (s.ring) * rate));
        const auto fade = v.fading ? fast : v.held || v.pedalled ? 1.0 : slow;
        for (int i = 0; i < count; ++i)
        {
            const auto x = next (v, s) * v.level * v.velocity;
            v.level *= fade;
            out[i] += (float) x;
            v.quiet = std::abs (x) > 1.0e-5 ? 0.0 : v.quiet + 1.0;
            if (v.quiet > 0.1 * rate || v.level < 1.0e-5)
            {
                v.on = false;
                break;
            }
        }
    }
}

int PluckedStrings::numSounding() const
{
    return (int) std::count_if (voices.begin(), voices.end(), [] (const Voice& v) { return v.on; });
}

double PluckedStrings::ringSeconds (const Settings& s)
{
    // To -60 dB.
    return designOf (s.instrument).release * ringScale (s.ring) * 6.9;
}

} // namespace label
