// Rendering a recording with notes moved in pitch (time and pitch step 6, part 3: docs/plan-time.md,
// daw/PitchRender). Pitches are measured with daw/AudioPitch (Harvest), in cents.
#include "TestHelpers.h"
#include "daw/AudioPitch.h"
#include "daw/PitchRender.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 44100.0;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    /** A voice-like tone: harmonics of `hz` through a vowel formant, `seconds` long, `channels` alike. */
    juce::AudioBuffer<float> tone (double hz, double seconds, int channels = 1)
    {
        juce::AudioBuffer<float> b (channels, (int) std::lround (seconds * rate));
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = i / rate;
            double v = 0.0;
            for (int h = 1; h * hz < 5000.0; ++h)
                v += std::sin (twoPi * h * hz * t) * (0.3 + 1.0 / (1.0 + std::pow ((h * hz - 700.0) / 250.0, 2.0))) / h;
            for (int c = 0; c < channels; ++c)
                b.setSample (c, i, (float) (0.2 * v));
        }
        return b;
    }

    /** The pitch (MIDI) every 5 ms of channel 0. */
    std::vector<double> pitchOf (const juce::AudioBuffer<float>& b)
    {
        const auto hz = audiopitch::track (b.getReadPointer (0), b.getNumSamples(), rate);
        std::vector<double> midi;
        for (auto f : hz)
            midi.push_back (f > 0.0f ? audiopitch::midiOf (f) : 0.0);
        return midi;
    }

    /** Every pitch from `from` to `to` seconds is within `cents` of `expected`. */
    void checkPitch (const std::vector<double>& midi, double from, double to, double expected, double cents)
    {
        double worst = 0.0;
        for (auto i = (size_t) std::lround (from / audiopitch::framePeriod); i <= (size_t) std::lround (to / audiopitch::framePeriod) && i < midi.size(); ++i)
            worst = std::max (worst, std::abs (midi[i] - expected) * 100.0);
        INFO (from << "-" << to << " s: want " << expected << ", worst " << worst << " cents off");
        CHECK (worst <= cents);
    }
}

TEST_CASE ("pitch render: the shift where it's asked for, ramps between, nothing elsewhere")
{
    using pitchrender::Shift;
    const std::vector<Shift> shifts { { 1.0, 2.0, 1.0 }, { 2.0, 3.0, -2.0 } };
    CHECK (pitchrender::shiftAt (shifts, 0.5) == 0.0);
    CHECK (pitchrender::shiftAt (shifts, 0.99) == doctest::Approx (0.0)); // where its ramp starts
    CHECK (pitchrender::shiftAt (shifts, 1.0) == doctest::Approx (0.5));
    CHECK (pitchrender::shiftAt (shifts, 1.5) == doctest::Approx (1.0));
    CHECK (pitchrender::shiftAt (shifts, 2.0) == doctest::Approx (-0.5)); // halfway from +1 to -2
    CHECK (pitchrender::shiftAt (shifts, 2.5) == doctest::Approx (-2.0));
    CHECK (pitchrender::shiftAt (shifts, 3.02) == 0.0);
}

TEST_CASE ("pitch render: no shifts is an exact copy")
{
    const auto in = tone (220.0, 0.5, 2);
    const auto out = pitchrender::render (in, rate, {});
    REQUIRE (out.getNumChannels() == 2);
    REQUIRE (out.getNumSamples() == in.getNumSamples());
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < in.getNumSamples(); ++i)
            REQUIRE (out.getSample (c, i) == in.getSample (c, i));

    const auto zero = pitchrender::render (in, rate, { { 0.1, 0.3, 0.0 } });
    CHECK (zero.getSample (0, 1000) == in.getSample (0, 1000));
}

TEST_CASE ("pitch render: shifted stretches land on their pitch to within 10 cents; the rest keeps its own")
{
    const auto in = tone (220.0, 2.0); // A3 (57)
    const auto out = pitchrender::render (in, rate, { { 0.5, 1.0, 1.0 }, { 1.2, 1.6, -2.5 } });
    REQUIRE (out.getNumSamples() == in.getNumSamples());

    const auto midi = pitchOf (out);
    checkPitch (midi, 0.1, 0.45, 57.0, 5.0);
    checkPitch (midi, 0.56, 0.94, 58.0, 10.0);
    checkPitch (midi, 1.26, 1.54, 54.5, 10.0);
    checkPitch (midi, 1.66, 1.9, 57.0, 5.0);
}

TEST_CASE ("pitch render: a shift starts where it's asked for, within 10 ms")
{
    const auto in = tone (220.0, 1.5);
    const auto midi = pitchOf (pitchrender::render (in, rate, { { 0.6, 1.2, 2.0 } }));
    // Halfway up (one semitone) is crossed at the shift's start, and halfway back at its end.
    auto crossing = [&] (size_t from, bool rising)
    {
        for (auto i = from; i + 1 < midi.size(); ++i)
            if (rising ? (midi[i] < 58.0 && midi[i + 1] >= 58.0) : (midi[i] >= 58.0 && midi[i + 1] < 58.0))
                return (double) (i + 1) * audiopitch::framePeriod;
        return -1.0;
    };
    const auto up = crossing (20, true), down = crossing ((size_t) (0.9 / audiopitch::framePeriod), false);
    INFO ("up at " << up << " s, down at " << down << " s");
    CHECK (std::abs (up - 0.6) <= 0.01);
    CHECK (std::abs (down - 1.2) <= 0.01);
}

TEST_CASE ("pitch render: timing doesn't move: clicks outside a shift stay on their sample")
{
    // A click either side of a shifted tone: the copy has them at the same places.
    juce::AudioBuffer<float> in (1, (int) (2.0 * rate));
    in.clear();
    const auto mid = tone (220.0, 1.0);
    in.copyFrom (0, (int) (0.5 * rate), mid, 0, 0, mid.getNumSamples());
    in.setSample (0, (int) (0.2 * rate), 0.9f);
    in.setSample (0, (int) (1.8 * rate), 0.9f);

    const auto out = pitchrender::render (in, rate, { { 0.6, 1.4, 3.0 } });
    auto loudestNear = [&] (double t)
    {
        int best = 0;
        float peak = 0.0f;
        for (int i = (int) ((t - 0.05) * rate); i < (int) ((t + 0.05) * rate); ++i)
            if (std::abs (out.getSample (0, i)) > peak)
                peak = std::abs (out.getSample (0, i)), best = i;
        return best / rate;
    };
    CHECK (std::abs (loudestNear (0.2) - 0.2) <= 0.001);
    CHECK (std::abs (loudestNear (1.8) - 1.8) <= 0.001);
}

TEST_CASE ("pitch render: stereo stays stereo; a stop ends it")
{
    const auto in = tone (330.0, 1.0, 2);
    const auto out = pitchrender::render (in, rate, { { 0.2, 0.8, 1.0 } });
    REQUIRE (out.getNumChannels() == 2);
    // Both channels were alike, and come out alike (to the stretcher's rounding: -80 dB measured).
    float worst = 0.0f;
    for (int i = 0; i < out.getNumSamples(); ++i)
        worst = std::max (worst, std::abs (out.getSample (0, i) - out.getSample (1, i)));
    CHECK (worst < 1.0e-3f); // -60 dB

    const auto stopped = pitchrender::render (in, rate, { { 0.2, 0.8, 1.0 } }, [] { return true; });
    CHECK (stopped.getNumSamples() == 0);
}

namespace
{
    /** A voice-like tone (as `tone`) whose pitch (MIDI) follows `midiAt` (seconds). */
    juce::AudioBuffer<float> sung (const std::function<double (double)>& midiAt, double seconds)
    {
        juce::AudioBuffer<float> b (1, (int) std::lround (seconds * rate));
        double phase = 0.0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto hz = 440.0 * std::pow (2.0, (midiAt (i / rate) - 69.0) / 12.0);
            double v = 0.0;
            for (int h = 1; h * hz < 5000.0; ++h)
                v += std::sin (h * phase) * (0.3 + 1.0 / (1.0 + std::pow ((h * hz - 700.0) / 250.0, 2.0))) / h;
            b.setSample (0, i, (float) (0.2 * v));
            phase = std::fmod (phase + twoPi * hz / rate, twoPi * 64.0);
        }
        return b;
    }

    /** A slow drift (40 cents either way, every 2 s) and a vibrato (50 cents, 5.5 Hz) around A3. */
    double drift (double t) { return 0.4 * std::sin (twoPi * 0.5 * t); }
    double vibrato (double t) { return 0.5 * std::sin (twoPi * 5.5 * t); }
}

TEST_CASE ("pitch drift: flattening pulls the slow wander to the note's centre and leaves vibrato")
{
    using pitchrender::Shift;
    const auto frame = audiopitch::framePeriod;
    std::vector<float> hz;
    for (int i = 0; i < (int) (2.0 / frame); ++i)
        hz.push_back ((float) (440.0 * std::pow (2.0, (57.0 + drift (i * frame) + vibrato (i * frame) - 69.0) / 12.0)));
    // A gap in the voicing inside the stretch (a dropout) is averaged across.
    for (int i = 240; i < 244; ++i)
        hz[(size_t) i] = 0.0f;

    CHECK_FALSE (pitchrender::flattens ({ { 0.2, 1.8, 1.0 } }));
    CHECK (pitchrender::flattens ({ { 0.2, 1.8, 0.0, 0.5 } }));

    const auto full = pitchrender::driftFix ({ { 0.2, 1.8, 0.0, 1.0 } }, hz);
    const auto half = pitchrender::driftFix ({ { 0.2, 1.8, 0.0, 0.5 } }, hz);
    REQUIRE (full.size() == hz.size());

    // The centre: what the fix brings the slow part to (a constant), read in the middle.
    const auto centre = full[(size_t) (1.0 / frame)] + drift (1.0);
    INFO ("centre " << centre << " semitones from A3");
    CHECK (std::abs (centre) < 0.1);

    double worstFull = 0.0, worstHalf = 0.0;
    for (auto i = (size_t) (0.5 / frame); i < (size_t) (1.5 / frame); ++i)
    {
        // Flattened: the fix undoes the drift (to the centre), with no vibrato in it.
        worstFull = std::max (worstFull, std::abs (full[i] - (centre - drift (i * frame))));
        worstHalf = std::max (worstHalf, std::abs (half[i] - 0.5 * (centre - drift (i * frame))));
    }
    INFO ("full: worst " << worstFull * 100.0 << " cents; half: " << worstHalf * 100.0);
    CHECK (worstFull <= 0.05);
    CHECK (worstHalf <= 0.03);

    // Nothing well outside the stretch.
    CHECK (full[(size_t) (0.1 / frame)] == 0.0f);
    CHECK (full[(size_t) (1.9 / frame)] == 0.0f);
    CHECK (pitchrender::fixAt (full, 0.1) == 0.0);
    CHECK (pitchrender::fixAt (full, 3.0) == 0.0);
    CHECK (pitchrender::fixAt (full, 1.0) == doctest::Approx (full[(size_t) (1.0 / frame)]));

    // It fades in and out over the shift's ramps, past the stretch's ends: no step anywhere.
    auto largestStep = [] (const std::vector<float>& f)
    {
        double step = 0.0;
        for (size_t i = 1; i < f.size(); ++i)
            step = std::max (step, (double) std::abs (f[i] - f[i - 1]));
        return step;
    };
    CHECK (full[(size_t) std::lround (0.19 / frame)] == 0.0f); // where the ramp in starts
    CHECK (full[(size_t) std::lround (1.81 / frame)] == 0.0f); // where the ramp out ends
    CHECK (full[(size_t) std::lround (1.805 / frame)] != 0.0f);
    CHECK (largestStep (full) <= 0.1); // a ramp's quarter of the fix a frame, at most

    // A stretch with nothing voiced has nothing to flatten.
    std::vector<float> silent (hz.size(), 0.0f);
    for (auto f : pitchrender::driftFix ({ { 0.2, 1.8, 0.0, 1.0 } }, silent))
        CHECK (f == 0.0f);

    // A tracker's octave slip isn't drift: left out of the average, it moves the fix by cents
    // (counted in, it would pull it by semitones), with no step; never past driftReach. (A slip
    // longer than this is cut into a note of its own by daw/AudioPitch.)
    for (const auto& [from, to, cents] : { std::tuple { 1.3, 1.33, 10.0 }, std::tuple { 1.2, 1.3, 25.0 } })
    {
        auto slipped = hz;
        for (auto i = (size_t) std::lround (from / frame); i < (size_t) std::lround (to / frame); ++i)
            slipped[i] *= 2.0f;
        const auto withSlip = pitchrender::driftFix ({ { 0.2, 1.8, 0.0, 1.0 } }, slipped);
        double moved = 0.0;
        for (size_t i = 0; i < full.size(); ++i)
            moved = std::max (moved, (double) std::abs (withSlip[i] - full[i]));
        INFO ("a slip from " << from << " to " << to << " s moved the fix by up to " << moved * 100.0 << " cents");
        CHECK (moved * 100.0 <= cents);
        CHECK (largestStep (withSlip) <= 0.15);
        for (auto f : withSlip)
            CHECK (std::abs (f) <= pitchrender::driftReach + 1.0e-6);
    }
}

TEST_CASE ("pitch drift: a drifting note renders steady on its centre, moved or not")
{
    using pitchrender::Shift;
    const auto in = sung ([] (double t) { return 57.0 + drift (t); }, 2.0);
    const auto hz = audiopitch::track (in.getReadPointer (0), in.getNumSamples(), rate);

    // The pitch from 0.5 to 1.5 s: its highest and lowest (MIDI).
    auto range = [] (const std::vector<double>& midi)
    {
        double lo = 200.0, hi = 0.0;
        for (auto i = (size_t) (0.5 / audiopitch::framePeriod); i < (size_t) (1.5 / audiopitch::framePeriod); ++i)
            lo = std::min (lo, midi[i]), hi = std::max (hi, midi[i]);
        return std::pair { lo, hi };
    };

    // As sung: 40 cents either way (the stretch's middle is symmetric, so its centre is A3).
    const auto [lo, hi] = range (pitchOf (in));
    CHECK (hi - lo >= 0.75);

    for (const auto semitones : { 0.0, 1.0 })
    {
        const std::vector<Shift> flat { { 0.2, 1.8, semitones, 1.0 } };
        const auto midi = pitchOf (pitchrender::render (in, rate, flat, {}, pitchrender::driftFix (flat, hz)));
        const auto [flo, fhi] = range (midi);
        INFO ("moved " << semitones << ": " << flo << " to " << fhi);
        CHECK (fhi - flo <= 0.15); // within 15 cents top to bottom, from 80
        checkPitch (midi, 0.5, 1.5, 57.0 + semitones, 12.0);
    }
}

TEST_CASE ("pitch drift: the same figures as the pitch view's for the same pitch")
{
    // tests/ui/pitchView.test.ts ("the view's flattening is the engine's") checks these figures
    // too: the view draws the curve the corrected audio has only while both sides agree.
    const auto frame = audiopitch::framePeriod;
    std::vector<float> hz;
    for (int i = 0; i < 400; ++i)
        hz.push_back ((float) (440.0 * std::pow (2.0, (57.0 + drift (i * frame) + vibrato (i * frame) - 69.0) / 12.0)));
    for (int i = 240; i < 244; ++i)
        hz[(size_t) i] = 0.0f;
    const auto fix = pitchrender::driftFix ({ { 0.2, 1.8, 0.0, 1.0 } }, hz);
    const std::vector<std::pair<int, double>> figures { { 39, -0.080636 }, { 40, -0.161272 }, { 41, -0.243447 }, { 100, -0.36634 },
                                                        { 200, 0.013643 }, { 241, 0.209683 }, { 300, 0.394256 }, { 359, 0.256793 },
                                                        { 361, 0.085598 } };
    for (const auto& [frameIndex, expected] : figures)
    {
        INFO ("frame " << frameIndex);
        CHECK (std::abs (fix[(size_t) frameIndex] - expected) <= 1.0e-4);
    }
}
