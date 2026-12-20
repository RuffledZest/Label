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
