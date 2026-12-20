// Finding the hits in audio (time and pitch step 5: docs/plan-time.md, daw/Transients).
#include "TestHelpers.h"
#include "daw/Transients.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 44100.0;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    std::vector<float> silence (double seconds, double sampleRate = rate)
    {
        return std::vector<float> ((size_t) (seconds * sampleRate), 0.0f);
    }

    /** A single-sample click of `level` at each time. */
    void addClicks (std::vector<float>& s, const std::vector<double>& times, float level = 0.8f, double sampleRate = rate)
    {
        for (auto t : times)
            s[(size_t) std::llround (t * sampleRate)] += level;
    }

    /** A kick drum: a falling sine that dies away over ~0.25 s. */
    void addKick (std::vector<float>& s, double at, float level = 0.9f)
    {
        const auto start = (size_t) std::llround (at * rate);
        for (size_t i = 0; i < (size_t) (0.3 * rate) && start + i < s.size(); ++i)
        {
            const auto t = (double) i / rate;
            s[start + i] += (float) (level * std::exp (-t * 18.0) * std::sin (twoPi * (50.0 * t + 2.0 * (1.0 - std::exp (-t * 40.0)))));
        }
    }

    /** A hi-hat: a burst of noise that dies away in ~50 ms. */
    void addHat (std::vector<float>& s, double at, juce::Random& random, float level = 0.3f)
    {
        const auto start = (size_t) std::llround (at * rate);
        for (size_t i = 0; i < (size_t) (0.06 * rate) && start + i < s.size(); ++i)
            s[start + i] += (float) (level * std::exp (-(double) i / rate * 90.0)) * (random.nextFloat() * 2.0f - 1.0f);
    }

    /** A plucked note: harmonics of `hz` with a 5 ms attack, dying away over ~a second. */
    void addPluck (std::vector<float>& s, double at, double hz, double seconds, float level = 0.5f)
    {
        const auto start = (size_t) std::llround (at * rate);
        for (size_t i = 0; i < (size_t) (seconds * rate) && start + i < s.size(); ++i)
        {
            const auto t = (double) i / rate;
            const auto envelope = std::min (1.0, t / 0.005) * std::exp (-t * 3.0);
            double v = 0.0;
            for (int h = 1; h <= 6; ++h)
                v += std::sin (twoPi * hz * h * t) / h;
            s[start + i] += (float) (level * 0.5 * envelope * v);
        }
    }

    void addNoise (std::vector<float>& s, float level, juce::Random& random)
    {
        for (auto& v : s)
            v += level * (random.nextFloat() * 2.0f - 1.0f);
    }

    std::vector<double> detect (const std::vector<float>& s, double sampleRate = rate)
    {
        return transients::detect (s.data(), (juce::int64) s.size(), sampleRate);
    }

    /** Each expected time has a found one within `tolerance` seconds, and nothing else was found. */
    void checkFound (const std::vector<double>& found, const std::vector<double>& expected, double tolerance)
    {
        juce::String list;
        for (auto t : found)
            list << juce::String (t, 4) << " ";
        INFO ("found: " << list);
        CHECK (found.size() == expected.size());
        for (auto t : expected)
        {
            const auto nearest = std::min_element (found.begin(), found.end(), [t] (double a, double b) { return std::abs (a - t) < std::abs (b - t); });
            INFO ("expected " << t);
            REQUIRE (nearest != found.end());
            CHECK (std::abs (*nearest - t) <= tolerance);
        }
    }
}

TEST_CASE ("transients: clicks are found to the sample, unevenly spaced, at the very start and end too")
{
    auto s = silence (4.0);
    const std::vector<double> times { 0.0, 0.31, 0.5, 0.57, 1.234, 2.0, 2.9, 3.95 };
    addClicks (s, times);
    checkFound (detect (s), times, 1.0 / rate);
}

TEST_CASE ("transients: a drum beat over a noise floor gives every kick and hi-hat, within 2 ms")
{
    juce::Random random (7);
    auto s = silence (4.0);
    std::vector<double> expected;
    for (int eighth = 0; eighth < 16; ++eighth)
    {
        const auto at = 0.1 + eighth * 0.24; // 125 BPM eighths
        if (eighth % 2 == 0) addKick (s, at);
        else addHat (s, at, random);
        expected.push_back (at);
    }
    addNoise (s, 0.003f, random); // about -50 dB
    checkFound (detect (s), expected, 0.002);
}

TEST_CASE ("transients: a hit on top of a note that's still ringing is found")
{
    // The sound never falls back to silence between the note and the hits.
    juce::Random random (3);
    auto s = silence (3.0);
    addPluck (s, 0.2, 110.0, 2.8, 0.8f);
    addHat (s, 0.9, random, 0.25f);
    addHat (s, 1.6, random, 0.25f);
    checkFound (detect (s), { 0.2, 0.9, 1.6 }, 0.003);
}

TEST_CASE ("transients: a quiet file's hits are found as a loud one's")
{
    juce::Random random (11);
    for (float level : { 0.9f, 0.05f, 0.01f }) // about -1, -26 and -40 dB
    {
        INFO ("level " << level);
        auto s = silence (2.0);
        addKick (s, 0.25, level);
        addHat (s, 0.75, random, level / 3.0f);
        addKick (s, 1.25, level);
        checkFound (detect (s), { 0.25, 0.75, 1.25 }, 0.002);
    }
}

TEST_CASE ("transients: plucked notes one after another, each where it starts")
{
    auto s = silence (3.0);
    const std::vector<double> times { 0.1, 0.6, 1.0, 1.7, 2.2 };
    const double notes[] { 220.0, 247.0, 196.0, 330.0, 262.0 };
    for (size_t i = 0; i < times.size(); ++i)
        addPluck (s, times[i], notes[i], 3.0 - times[i]);
    checkFound (detect (s), times, 0.006);
}

TEST_CASE ("transients: silence, steady noise and a steady tone have none")
{
    CHECK (detect (silence (2.0)).empty());

    juce::Random random (5);
    auto noise = silence (3.0);
    addNoise (noise, 0.2f, random);
    // The noise starting at 0 is a hit (from silence before the file); nothing after it.
    const auto inNoise = detect (noise);
    CHECK (inNoise.size() <= 1);
    for (auto t : inNoise)
        CHECK (t < 0.01);

    auto tone = silence (3.0);
    for (size_t i = 0; i < tone.size(); ++i)
        tone[i] = (float) (0.5 * std::sin (twoPi * 440.0 * (double) i / rate));
    const auto inTone = detect (tone);
    CHECK (inTone.size() <= 1);
    for (auto t : inTone)
        CHECK (t < 0.01);

    // More than 60 dB below the file's loudest is silence: a faint click isn't a hit.
    auto faint = silence (1.0);
    addClicks (faint, { 0.2 }, 0.8f);
    addClicks (faint, { 0.5 }, 0.0005f);
    checkFound (detect (faint), { 0.2 }, 1.0 / rate);
}

TEST_CASE ("transients: hits closer than 50 ms are one, the stronger")
{
    auto s = silence (1.0);
    addClicks (s, { 0.30 }, 0.1f);
    addClicks (s, { 0.33 }, 0.8f);
    addClicks (s, { 0.70 }, 0.8f);
    checkFound (detect (s), { 0.33, 0.70 }, 1.0 / rate);
}

TEST_CASE ("transients: a weak hit just past the 50 ms gap after a strong one keeps its own place")
{
    juce::Random random (13);
    auto s = silence (2.0);
    addKick (s, 0.5, 0.9f);
    addHat (s, 0.56, random, 0.15f);
    addHat (s, 1.0, random, 0.3f);
    addKick (s, 1.06, 0.2f);
    checkFound (detect (s), { 0.5, 0.56, 1.0, 1.06 }, 0.002);
}

TEST_CASE ("transients: other sample rates")
{
    for (double sampleRate : { 22050.0, 48000.0, 96000.0 })
    {
        INFO ("rate " << sampleRate);
        auto s = silence (2.0, sampleRate);
        addClicks (s, { 0.25, 0.8, 1.5 }, 0.8f, sampleRate);
        checkFound (detect (s, sampleRate), { 0.25, 0.8, 1.5 }, 1.0 / sampleRate);
    }
}

TEST_CASE ("transients: a file is read in parts; a stop ends it; an unreadable file gives nothing")
{
    TempFolder temp;
    juce::Random random (9);
    constexpr double fileRate = 48000.0;
    juce::AudioBuffer<float> b (2, (int) (3.0 * fileRate));
    b.clear();
    const std::vector<double> times { 0.5, 1.25, 2.5 };
    for (auto t : times)
    {
        b.setSample (0, (int) std::llround (t * fileRate), 0.8f); // left only: still found in the mix
        b.setSample (1, (int) std::llround (t * fileRate) + 1, 0.0f);
    }

    const auto file = temp.dir.getChildFile ("clicks.wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (fileRate).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    auto& formats = engine().getAudioFileFormatManager().readFormatManager;
    const auto result = transients::listen (file, formats);
    CHECK (result.read);
    checkFound (result.times, times, 1.0 / fileRate);

    const auto stopped = transients::listen (file, formats, [] { return true; });
    CHECK_FALSE (stopped.read);
    CHECK (stopped.times.empty());

    const auto junk = temp.dir.getChildFile ("junk.wav");
    junk.replaceWithText ("not audio");
    CHECK_FALSE (transients::listen (junk, formats).read);
    CHECK_FALSE (transients::listen (temp.dir.getChildFile ("missing.wav"), formats).read);
}

TEST_CASE ("transients: no hits in long steady noise, or in a tone that wavers in pitch")
{
    for (int seed : { 1, 2, 3, 4 })
    {
        INFO ("seed " << seed);
        juce::Random random (seed);
        auto noise = silence (20.0);
        addNoise (noise, 0.3f, random);
        const auto found = detect (noise);
        CHECK (std::count_if (found.begin(), found.end(), [] (double t) { return t > 0.01; }) == 0);
    }

    // A sung vowel's vibrato: 220 Hz with harmonics, 6 times a second, half a semitone either way.
    auto vibrato = silence (4.0);
    double phase = 0.0;
    for (size_t i = 0; i < vibrato.size(); ++i)
    {
        const auto t = (double) i / rate;
        phase += twoPi * 220.0 * std::pow (2.0, 0.5 / 12.0 * std::sin (twoPi * 6.0 * t)) / rate;
        vibrato[i] = (float) (0.3 * (std::sin (phase) + 0.5 * std::sin (2.0 * phase) + 0.25 * std::sin (3.0 * phase)));
    }
    const auto found = detect (vibrato);
    CHECK (std::count_if (found.begin(), found.end(), [] (double t) { return t > 0.01; }) == 0);
}
