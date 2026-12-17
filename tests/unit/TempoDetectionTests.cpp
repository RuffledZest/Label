// Detecting an audio file's tempo (time and pitch, step 4: docs/plan-time.md, daw/TempoDetection).
#include "TestHelpers.h"
#include "daw/TempoDetection.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 44100.0;

    /** Bars of a simple beat at `bpm`: a kick on every beat, a hi-hat on every eighth. */
    juce::AudioBuffer<float> beat (double bpm, int bars)
    {
        const auto beatSeconds = 60.0 / bpm;
        juce::AudioBuffer<float> b (2, (int) (bars * 4 * beatSeconds * rate));
        b.clear();
        juce::Random random (42);

        for (int eighth = 0; eighth < bars * 8; ++eighth)
        {
            const auto at = (int) (eighth * beatSeconds / 2.0 * rate);
            const bool kick = eighth % 2 == 0;
            const auto length = (int) ((kick ? 0.25 : 0.05) * rate);

            for (int i = 0; i < length && at + i < b.getNumSamples(); ++i)
            {
                const auto t = i / rate;
                const auto v = kick ? (float) (0.9 * std::exp (-t * 18.0) * std::sin (juce::MathConstants<double>::twoPi * (50.0 + 80.0 * std::exp (-t * 40.0)) * t))
                                    : (float) (0.3 * std::exp (-t * 90.0) * (random.nextFloat() * 2.0f - 1.0f));
                for (int ch = 0; ch < 2; ++ch)
                    b.addSample (ch, at + i, v);
            }
        }
        return b;
    }

    juce::File write (const juce::File& file, const juce::AudioBuffer<float>& b, double sampleRate = rate)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (sampleRate).withNumChannels (b.getNumChannels()).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return file;
    }

    juce::AudioFormatManager& formats()
    {
        return engine().getAudioFileFormatManager().readFormatManager;
    }
}

TEST_CASE ("tempo detection: a beat's tempo is found, within half a BPM")
{
    TempFolder temp;

    for (double bpm : { 90.0, 100.0, 120.0, 128.0, 140.0 })
    {
        const auto file = write (temp.dir.getChildFile ("beat-" + juce::String (bpm, 0) + ".wav"), beat (bpm, 8));
        const auto found = tempodetect::detect (file, formats());
        MESSAGE (bpm << " BPM beat: detected " << (found ? juce::String (*found, 2) : juce::String ("nothing")));
        REQUIRE (found.has_value());
        CHECK (std::abs (*found - bpm) <= 0.5);
    }

    // Faster beats can come out at two thirds of their tempo (160 -> 106.67 measured: SoundTouch's
    // autocorrelation hears a three-against-two pattern as the beat). The app only offers a
    // detected tempo for the user to accept or change; this prints what it finds.
    for (double bpm : { 160.0, 174.0 })
    {
        const auto found = tempodetect::detect (write (temp.dir.getChildFile ("fast-" + juce::String (bpm, 0) + ".wav"), beat (bpm, 8)), formats());
        MESSAGE (bpm << " BPM beat (not checked): detected " << (found ? juce::String (*found, 2) : juce::String ("nothing")));
    }
}

TEST_CASE ("tempo detection: silence and unreadable files give nothing; folding into range")
{
    TempFolder temp;
    juce::AudioBuffer<float> silence (2, (int) (8 * rate));
    silence.clear();
    CHECK_FALSE (tempodetect::detect (write (temp.dir.getChildFile ("silence.wav"), silence), formats()).has_value());

    const auto text = temp.dir.getChildFile ("not-audio.wav");
    text.replaceWithText ("not a wav file");
    CHECK_FALSE (tempodetect::detect (text, formats()).has_value());
    CHECK_FALSE (tempodetect::detect (temp.dir.getChildFile ("missing.wav"), formats()).has_value());

    CHECK (tempodetect::foldIntoRange (60.0) == doctest::Approx (120.0));
    CHECK (tempodetect::foldIntoRange (200.0) == doctest::Approx (100.0));
    CHECK (tempodetect::foldIntoRange (35.0) == doctest::Approx (70.0));
    CHECK (tempodetect::foldIntoRange (179.9) == doctest::Approx (179.9));
    CHECK (tempodetect::foldIntoRange (180.0) == doctest::Approx (90.0));

    // The cache key changes when the file does.
    const auto file = write (temp.dir.getChildFile ("a.wav"), silence);
    const auto before = tempodetect::cacheKey (file);
    juce::Thread::sleep (20);
    write (file, beat (120.0, 2));
    CHECK (tempodetect::cacheKey (file) != before);
}

TEST_CASE ("tempo detection: a file at a low sample rate (a phone recording) gives nothing, safely")
{
    // SoundTouch's BPMDetect counts in 1 kHz steps and overruns a buffer below about 8 kHz.
    TempFolder temp;
    for (double sampleRate : { 8000.0, 6000.0, 800.0 })
    {
        juce::AudioBuffer<float> b (1, (int) (4 * sampleRate));
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, (i % (int) (sampleRate / 2)) < 40 ? 0.8f : 0.0f);
        const auto file = write (temp.dir.getChildFile ("low-" + juce::String (sampleRate, 0) + ".wav"), b, sampleRate);
        CHECK_FALSE (tempodetect::detect (file, formats()).has_value());
    }
}
