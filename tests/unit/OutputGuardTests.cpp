// The guard on what goes to the audio device (dsp/OutputGuard): a runaway sound is turned off,
// music isn't touched, and it comes back when asked.
#include "TestHelpers.h"
#include "dsp/OutputGuard.h"

#include <limits>

using namespace label;

namespace
{
    constexpr double rate = 48000.0;

    juce::AudioBuffer<float> sine (double seconds, float amplitude, double hz = 440.0)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * rate));
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (ch, i, amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
        return b;
    }

    /** Runs it through in device-sized blocks. */
    void run (OutputGuard& guard, juce::AudioBuffer<float>& audio, int blockSize = 480)
    {
        for (int start = 0; start < audio.getNumSamples(); start += blockSize)
        {
            float* channels[] = { audio.getWritePointer (0, start), audio.getWritePointer (1, start) };
            guard.process (channels, 2, juce::jmin (blockSize, audio.getNumSamples() - start));
        }
    }

    OutputGuard& prepared (OutputGuard& guard)
    {
        guard.prepare (rate);
        return guard;
    }

    bool same (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
                if (! juce::exactlyEqual (a.getSample (ch, i), b.getSample (ch, i)))
                    return false;
        return true;
    }
}

TEST_CASE ("output guard: a runaway sound is off within 20 ms, and stays off")
{
    OutputGuard guard;
    auto audio = sine (1.0, juce::Decibels::decibelsToGain (26.0f));
    run (prepared (guard), audio);

    CHECK (guard.isOff());
    const auto from = (int) (0.02 * rate);
    CHECK (juce::exactlyEqual (audio.getMagnitude (from, audio.getNumSamples() - from), 0.0f));

    // Quiet again, but nobody turned it on: still silent.
    auto quiet = sine (0.5, 0.25f);
    run (guard, quiet);
    CHECK (juce::exactlyEqual (quiet.getMagnitude (0, quiet.getNumSamples()), 0.0f));
}

TEST_CASE ("output guard: one side alone is enough")
{
    OutputGuard guard;
    auto audio = sine (0.2, 100.0f);
    audio.clear (0, 0, audio.getNumSamples());
    run (prepared (guard), audio);
    CHECK (guard.isOff());
}

TEST_CASE ("output guard: music, even mixed far too hot, passes bit for bit")
{
    OutputGuard guard;
    prepared (guard);

    for (const auto db : { -12.0f, 0.0f, 12.0f, 17.5f })
    {
        auto audio = sine (1.0, juce::Decibels::decibelsToGain (db));
        const auto before = audio;
        run (guard, audio);
        CHECK_MESSAGE (! guard.isOff(), db);
        CHECK_MESSAGE (same (audio, before), db);
    }

    // Spikes: 20 samples far over the limit, ten times a second.
    auto audio = sine (3.0, 0.5f);
    for (int at = 0; at + 20 < audio.getNumSamples(); at += (int) (rate / 10))
        for (int i = 0; i < 20; ++i)
            audio.setSample (0, at + i, 50.0f);

    const auto before = audio;
    run (guard, audio);
    CHECK_FALSE (guard.isOff());
    CHECK (same (audio, before));
}

TEST_CASE ("output guard: turned on again, it fades in; a sound still too loud goes off again")
{
    OutputGuard guard;
    auto loud = sine (0.2, 100.0f);
    run (prepared (guard), loud);
    REQUIRE (guard.isOff());

    guard.turnOn();
    juce::AudioBuffer<float> level (2, 960);
    for (int ch = 0; ch < 2; ++ch)
        juce::FloatVectorOperations::fill (level.getWritePointer (ch), 0.5f, 960);
    run (guard, level);

    CHECK_FALSE (guard.isOff());
    CHECK (level.getSample (0, 0) < 0.05f);
    for (int i = 1; i < 960; ++i)
        CHECK_MESSAGE (std::abs (level.getSample (0, i) - level.getSample (0, i - 1)) < 0.02f, i); // no click
    CHECK (juce::exactlyEqual (level.getSample (0, 959), 0.5f));

    auto again = sine (0.2, 100.0f);
    run (guard, again);
    CHECK (guard.isOff());
}

TEST_CASE ("output guard: sound that isn't numbers counts as too loud")
{
    OutputGuard guard;
    auto audio = sine (0.1, 0.5f);
    for (int i = 0; i < audio.getNumSamples(); ++i)
        audio.setSample (1, i, i % 2 ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN());
    run (prepared (guard), audio);

    CHECK (guard.isOff());
    const auto from = (int) (0.02 * rate);
    for (int i = from; i < audio.getNumSamples(); ++i)
        REQUIRE (juce::exactlyEqual (audio.getSample (1, i), 0.0f));
}

TEST_CASE ("output guard: switched off in Settings, it leaves everything alone")
{
    OutputGuard guard;
    auto loud = sine (0.2, 100.0f);
    run (prepared (guard), loud);
    REQUIRE (guard.isOff());

    guard.setEnabled (false);       // switching it off brings the sound back
    CHECK_FALSE (guard.isOff());
    auto fadeIn = sine (0.1, 0.5f);
    run (guard, fadeIn);

    auto audio = sine (0.5, 100.0f);
    const auto before = audio;
    run (guard, audio);
    CHECK_FALSE (guard.isOff());
    CHECK (same (audio, before));
}
