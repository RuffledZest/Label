// Live loudness (mixing step 5, dsp/Loudness): the BS.1770 reference level, gating, true peak,
// reset, and agreement with Tracktion's offline analyser (what the export report uses).
#include "TestHelpers.h"
#include "dsp/Loudness.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    /** Within a fixed margin of a value (doctest's epsilon is relative to 1 + the larger value). */
    doctest::Approx near (double value, double margin)
    {
        return doctest::Approx (value).epsilon (margin / (1.0 + std::abs (value)));
    }

    /** Runs a buffer through the meter in device-sized blocks, reading it as the UI would. */
    struct Measured
    {
        std::optional<double> integrated, maxMomentary, maxShortTerm, truePeak;
    };

    Measured run (LoudnessMeter& meter, const juce::AudioBuffer<float>& audio, int blockSize = 480)
    {
        Measured m;
        for (int start = 0; start < audio.getNumSamples(); start += blockSize)
        {
            const auto n = juce::jmin (blockSize, audio.getNumSamples() - start);
            const float* channels[2] = { audio.getReadPointer (0, start), audio.getNumChannels() > 1 ? audio.getReadPointer (1, start) : nullptr };
            meter.process (channels, audio.getNumChannels(), n);

            if (auto v = meter.momentary(); v && (! m.maxMomentary || *v > *m.maxMomentary)) m.maxMomentary = v;
            if (auto v = meter.shortTerm(); v && (! m.maxShortTerm || *v > *m.maxShortTerm)) m.maxShortTerm = v;
        }
        m.integrated = meter.integrated();
        m.truePeak = meter.truePeak();
        return m;
    }

    juce::AudioBuffer<float> sine (int channels, double seconds, double hz, float amplitude)
    {
        juce::AudioBuffer<float> b (channels, (int) (seconds * rate));
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (ch, i, amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
        return b;
    }

    juce::File writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio)
    {
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (audio.getNumChannels())
                                                       .withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        return file;
    }
}

TEST_CASE ("loudness: a 997 Hz full-scale sine in one channel reads -3.01 LUFS (BS.1770)")
{
    LoudnessMeter meter;
    meter.prepare (rate);
    const auto m = run (meter, sine (1, 5.0, 997.0, 1.0f));
    REQUIRE (m.integrated.has_value());
    CHECK (*m.integrated == doctest::Approx (-3.01).epsilon (0.03));
    REQUIRE (m.maxMomentary.has_value());
    CHECK (*m.maxMomentary == doctest::Approx (-3.01).epsilon (0.03));
    // The same sine in both channels is 3 dB louder.
    LoudnessMeter stereo;
    stereo.prepare (rate);
    CHECK (*run (stereo, sine (2, 5.0, 997.0, 1.0f)).integrated == near (0.0, 0.1));
}

TEST_CASE ("loudness: silence reads nothing; quiet gaps don't pull integrated down; reset starts again")
{
    LoudnessMeter meter;
    meter.prepare (rate);
    juce::AudioBuffer<float> silence (2, (int) rate * 2);
    silence.clear(); // JUCE doesn't zero a new buffer
    const auto silent = run (meter, silence);
    CHECK_FALSE (silent.integrated.has_value());
    CHECK_FALSE (silent.maxMomentary.has_value());
    CHECK_FALSE (silent.truePeak.has_value());

    // 5 s at about -23 LUFS, then 10 s of near-silence (-80 dBFS: under the absolute gate).
    juce::AudioBuffer<float> song (2, (int) (15 * rate));
    song.clear();
    const auto loud = sine (2, 5.0, 997.0, 0.1f);
    for (int ch = 0; ch < 2; ++ch)
        song.copyFrom (ch, 0, loud, ch, 0, loud.getNumSamples());
    const auto quiet = sine (2, 10.0, 997.0, 0.0001f);
    for (int ch = 0; ch < 2; ++ch)
        song.copyFrom (ch, loud.getNumSamples(), quiet, ch, 0, quiet.getNumSamples());

    LoudnessMeter gated;
    gated.prepare (rate);
    const auto m = run (gated, song);
    REQUIRE (m.integrated.has_value());
    CHECK (*m.integrated == near (-20.0, 0.15)); // 0.1 full-scale both channels = -20 LUFS
    CHECK_FALSE (gated.momentary().has_value());                     // it ended quiet

    gated.reset();
    CHECK_FALSE (gated.integrated().has_value());
    CHECK_FALSE (gated.truePeak().has_value());

    // The audio thread applies the reset: what follows is measured on its own (-40 LUFS, not
    // a mix with the -20 LUFS before it), and the true peak is the new audio's.
    const auto after = run (gated, sine (2, 5.0, 997.0, 0.01f));
    REQUIRE (after.integrated.has_value());
    CHECK (*after.integrated == near (-40.0, 0.15));
    REQUIRE (after.truePeak.has_value());
    CHECK (*after.truePeak == near (-40.0, 0.2));
}

TEST_CASE ("loudness: true peak sees the peak between samples")
{
    // A sine at a quarter of the sample rate, phase-shifted 45 degrees: every sample lands at
    // 0.707 of the peak, which sits between them.
    juce::AudioBuffer<float> b (1, (int) rate);
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::halfPi * i + juce::MathConstants<double>::pi / 4));
    CHECK (b.getMagnitude (0, 0, b.getNumSamples()) == doctest::Approx (0.354f).epsilon (0.01));

    LoudnessMeter meter;
    meter.prepare (rate);
    const auto m = run (meter, b);
    REQUIRE (m.truePeak.has_value());
    CHECK (*m.truePeak == near (juce::Decibels::gainToDecibels (0.5), 0.5));
}

TEST_CASE ("loudness: the live meter agrees with Tracktion's file analyser (the export report)")
{
    TempFolder temp;
    // 20 s of music-like sound: two tones whose levels move, a noisy part, a quiet passage.
    juce::Random random (42);
    juce::AudioBuffer<float> audio (2, (int) (20 * rate));
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        const auto t = i / rate;
        const auto swell = 0.5 + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 0.1 * t);
        const auto quietPart = (t > 12.0 && t < 15.0) ? 0.05 : 1.0;
        const auto noise = (t > 6.0 && t < 9.0) ? (random.nextFloat() * 2.0f - 1.0f) * 0.2f : 0.0f;
        const auto a = (float) (quietPart * (0.3 * swell * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)));
        const auto b = (float) (quietPart * 0.2 * std::sin (juce::MathConstants<double>::twoPi * 3150.0 * t));
        audio.setSample (0, i, a + b + noise);
        audio.setSample (1, i, 0.8f * a - b + noise);
    }

    LoudnessMeter meter;
    meter.prepare (rate);
    const auto live = run (meter, audio, 512);

    te::AudioAnalysisOptions options;
    options.spectrum = options.envelope = options.stereo = options.spectrogram = false;
    const auto analysed = te::analyseAudioFile (engine(), writeWav (temp.dir.getChildFile ("mix.wav"), audio), options);
    REQUIRE (analysed.has_value());
    const auto levels = (*analysed)["levels"].isObject() ? (*analysed)["levels"] : *analysed;
    MESSAGE ("live: I " << live.integrated.value_or (-999) << " M " << live.maxMomentary.value_or (-999) << " S " << live.maxShortTerm.value_or (-999)
             << " TP " << live.truePeak.value_or (-999) << "; file: " << juce::JSON::toString (levels, true));

    REQUIRE (live.integrated.has_value());
    CHECK (*live.integrated == near ((double) levels["integratedLufs"], 0.2));
    if (levels.hasProperty ("maxMomentaryLufs"))
        CHECK (*live.maxMomentary == near ((double) levels["maxMomentaryLufs"], 0.3));
    CHECK (*live.maxShortTerm == near ((double) levels["maxShortTermLufs"], 0.3));
    CHECK (*live.truePeak == near ((double) levels["truePeakDb"], 0.3));
}
