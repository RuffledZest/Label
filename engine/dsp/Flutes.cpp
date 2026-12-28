#include "dsp/Flutes.h"

#include <algorithm>

namespace label
{

using namespace model;

namespace
{
    struct Design
    {
        std::array<double, 6> partials;
        double air, puff;       // the breath while a note holds, and as it starts
        double scoop;           // semitones below, where a new breath starts
        double vibrato;         // cents
        double glide, attack;   // seconds
        double peak;            // of its tone, so both are as loud
    };

    const Design& designOf (int instrument)
    {
        static const std::array<Design, Flute::numInstruments> designs { {
            { { 1.0, 0.36, 0.20, 0.07, 0.045, 0.02 }, 0.045, 0.22, 0.90, 17.0, 0.024, 0.026, 1.35 },
            { { 1.0, 0.42, 0.09, 0.06, 0.02, 0.0 }, 0.018, 0.10, 0.25, 11.0, 0.012, 0.014, 1.30 },
        } };
        return designs[(size_t) juce::jlimit (0, Flute::numInstruments - 1, instrument)];
    }

    /** A band of white noise's level (RMS): what comes through a band-pass this wide. */
    double levelOfBand (double width, double sampleRate) { return std::sqrt (juce::MathConstants<double>::pi * width / sampleRate); }
}

void Flute::prepare (double sampleRate)
{
    rate = sampleRate;
    wander.set (2.2, rate);
    flutter.set (7.0, rate);
    for (auto& s : shimmer)
        s.set (5.0, rate);
    wind.set (std::sqrt (1400.0 * 6500.0), std::sqrt (1400.0 * 6500.0) / 5100.0, rate);
    clear();
}

void Flute::clear()
{
    numKeys = 0;
    blowing = pedal = sounding = stopping = false;
    phase = vibratoPhase = depth = puff = tap = scoop = 0.0;
    sinceNote = 0.0;
    sinceStop = cut = loudness = 1.0;
    level.fill (0.0);
    tunedFor = -1;
    slow.seed (11);
    air.seed (12);
    wander.clear();
    flutter.clear();
    for (auto& s : shimmer)
        s.clear();
    for (auto& p : pipe)
        p.clear();
    wind.clear();
}

void Flute::play (const Key& key, bool joined)
{
    if (stopping || ! sounding)
    {
        level.fill (0.0);
        stopping = false;
        cut = 1.0;
        joined = false;
    }
    // The same note again in one breath: a finger taps the hole.
    tap = joined && key.note == (int) note ? 1.0 : 0.0;
    puff = joined ? 0.22 : 1.0;
    scoop = joined ? 0.0 : 1.0;
    if (! joined)
        pitch.fill ((double) key.note);
    note = key.note;
    velocity = key.velocity;
    sinceNote = 0.0;
    blowing = sounding = true;
}

void Flute::stop()
{
    blowing = false;
    sinceStop = 0.0;
}

void Flute::noteOn (int newNote, float newVelocity)
{
    const auto joined = blowing || sinceStop < 0.06;
    const auto end = std::remove_if (keys.begin(), keys.begin() + numKeys, [newNote] (const Key& k) { return k.note == newNote; });
    numKeys = (int) (end - keys.begin());
    if (numKeys == mostKeys)
    {
        std::rotate (keys.begin(), keys.begin() + 1, keys.end());
        --numKeys;
    }
    keys[(size_t) numKeys++] = { newNote, newVelocity };
    play (keys[(size_t) numKeys - 1], joined);
}

void Flute::noteOff (int offNote)
{
    if (numKeys == 0)
        return;
    const auto wasPlaying = keys[(size_t) numKeys - 1].note == offNote;
    const auto end = std::remove_if (keys.begin(), keys.begin() + numKeys, [offNote] (const Key& k) { return k.note == offNote; });
    numKeys = (int) (end - keys.begin());
    if (! wasPlaying)
        return;
    if (numKeys > 0)
        play (keys[(size_t) numKeys - 1], true);
    else if (! pedal)
        stop();
}

void Flute::setPedal (bool down)
{
    pedal = down;
    if (! down && numKeys == 0 && blowing)
        stop();
}

void Flute::releaseAll()
{
    numKeys = 0;
    pedal = false;
    if (blowing)
        stop();
}

void Flute::fadeAll()
{
    releaseAll();
    stopping = true;
}

void Flute::render (const Settings& s, float* out, int count)
{
    if (! sounding)
        return;

    const auto& d = designOf (s.instrument);
    const auto dt = 1.0 / rate;
    // Two in a row make the smooth start the ear expects of a breath.
    const auto glide = 1.0 - std::exp (-dt / (0.46 * d.glide)), attack = 1.0 - std::exp (-dt / (0.46 * d.attack)), release = 1.0 - std::exp (-dt / 0.035);
    const auto deepen = 1.0 - std::exp (-dt / 0.03), express = 1.0 - std::exp (-dt / 0.01), cutting = std::exp (-dt / 0.004);
    const auto breath = juce::square (2.0 * juce::jlimit (0.0, 1.0, s.breath));
    const auto vibrato = 2.0 * juce::jlimit (0.0, 2.0, s.vibrato);

    double power = 0;
    for (const auto a : d.partials)
        power += a * a / 2.0;
    const auto toneLevel = 0.9 * std::sqrt (power);
    const auto windGain = 0.3 / levelOfBand (5100.0, rate);

    for (int i = 0; i < count; ++i)
    {
        // The player: how hard they blow, and at which pitch.
        double target = 0;
        if (blowing)
            target = velocity * (0.88 + 0.12 * (1.0 - std::exp (-sinceNote / 0.3))) * (1.0 - 0.55 * tap * std::exp (-juce::square ((sinceNote - 0.012) / 0.022)));
        const auto speed = blowing ? attack : release;
        level[0] += speed * (target - level[0]);
        level[1] += speed * (level[0] - level[1]);
        loudness += express * (s.expression - loudness);
        pitch[0] += glide * (note - d.scoop * scoop * std::exp (-sinceNote / 0.07) - pitch[0]);
        pitch[1] += glide * (pitch[0] - pitch[1]);

        const auto wanders = wander.next (slow);
        depth += deepen * ((blowing ? juce::jlimit (0.0, 1.0, (sinceNote - 0.3) / 0.7) : 0.0) - depth);
        vibratoPhase += (4.5 + 0.35 * wanders) * dt;
        vibratoPhase -= std::floor (vibratoPhase);
        const auto wave = std::sin (twoPi * vibratoPhase) * depth * vibrato;
        const auto hz = hzOf (pitch[1] + s.bend + (d.vibrato * wave + 2.5 * wanders) / 100.0);
        const auto blow = juce::jmax (0.0, level[1] * loudness * (1.0 + 0.13 * juce::jlimit (-2.0, 2.0, wave) + 0.025 * flutter.next (slow)));

        // The tone: the higher partials come in as it is blown harder.
        phase += hz * dt;
        phase -= std::floor (phase);
        double tone = 0, share = blow;
        for (int k = 1; k <= mostPartials; ++k)
        {
            const auto moves = 1.0 + 0.05 * shimmer[(size_t) k - 1].next (slow);
            const auto a = d.partials[(size_t) k - 1];
            if (k > 1)
                share = std::pow (blow, 1.0 + 0.5 * std::pow (k - 1.0, 0.8));
            if (a > 0.0 && k * hz < juce::jmin (17000.0, rate * 0.45))
                tone += a * moves * share * std::sin (twoPi * k * phase + 0.3 * k);
        }

        // The breath: the pipe rings with it above the note (not beside it, where it warbles), in puffs
        // with the sound wave.
        if (--untilTuned <= 0 || tunedFor != (int) note)
        {
            untilTuned = 32;
            tunedFor = (int) note;
            double all = 0;
            for (int k = 2; k <= 6; ++k)
            {
                const auto centre = juce::jmin (k * hz, 14000.0, rate * 0.4);
                pipe[(size_t) k - 2].set (centre, 1.0 / 0.28, rate);
                all += juce::MathConstants<double>::pi * 0.28 * centre / rate / k;
            }
            pipeGain = 0.6 / std::sqrt (all);
        }
        if (breath > 0.0)
        {
            const auto n = air.next();
            double ringing = 0;
            for (int k = 2; k <= 6; ++k)
            {
                auto& p = pipe[(size_t) k - 2];
                p.run (n);
                ringing += p.band / std::sqrt ((double) k);
            }
            wind.run (n);
            tone += breath * toneLevel * (pipeGain * ringing + windGain * wind.band)
                    * (d.air * blow * (0.55 + 0.45 * std::sin (twoPi * phase)) + d.puff * puff * std::exp (-sinceNote / 0.045) * level[1] * loudness);
        }

        if (stopping)
            cut *= cutting;
        out[i] += (float) (tone * cut / d.peak);
        sinceNote += dt;
        sinceStop += dt;

        if ((! blowing && level[1] < 1.0e-5) || cut < 1.0e-5)
        {
            sounding = stopping = false;
            level.fill (0.0);
            cut = 1.0;
            return;
        }
    }
}

} // namespace label
