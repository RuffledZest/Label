// Label's Chorus and Phaser (mixing step 6, dsp/Modulation): they change the sound, Mix 0 leaves
// it as it was, a render is the same every time, and golden audio pins what they sound like.
#include "TestHelpers.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Project.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    /** A track playing 2 s of a 220 Hz sine through one effect (or none). */
    struct EffectSong
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::AudioTrack* track = nullptr;
        te::Plugin::Ptr effect;

        explicit EffectSong (const char* type)
        {
            auto& edit = song->getEdit();
            track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            const auto file = writeSine (temp.dir.getChildFile ("sine.wav"), 2.0, 220.0, 0.5f);
            REQUIRE (track->insertWaveClip ("Sine", file, { { {}, tracktion::TimePosition::fromSeconds (2.0) }, {} }, false) != nullptr);

            if (type != nullptr)
            {
                effect = effects::create (edit, type);
                REQUIRE (effect != nullptr);
                instruments::appendUserPlugin (*track, effect);
            }
        }

        void set (const char* param, float value)
        {
            effect->getAutomatableParameterByID (param)->setParameter (value, juce::sendNotificationSync);
        }

        juce::AudioBuffer<float> render()
        {
            const auto out = temp.dir.getChildFile ("out.wav");
            out.deleteFile();
            Exporter exporter;
            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.sampleRate = rate;
            settings.tailSeconds = 0.0;
            bool done = false;
            juce::File written;
            exporter.start (song->getEdit(), settings, out, [] (float) {}, [&] (juce::Result r, juce::File f) { CHECK_MESSAGE (r.wasOk(), r.getErrorMessage()); written = f; done = true; });
            REQUIRE (waitFor ([&] { return done; }, 30000));
            return readAudio (written);
        }
    };

    /** How different b is from a, in dB below a (large = nearly the same). */
    double sameness (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        const auto n = juce::jmin (a.getNumSamples(), b.getNumSamples());
        double signal = 0, difference = 0;
        for (int ch = 0; ch < juce::jmin (a.getNumChannels(), b.getNumChannels()); ++ch)
            for (int i = 0; i < n; ++i)
            {
                const auto d = (double) a.getSample (ch, i) - b.getSample (ch, i);
                signal += (double) a.getSample (ch, i) * a.getSample (ch, i);
                difference += d * d;
            }
        return 10.0 * std::log10 (signal / std::max (difference, 1e-30));
    }

    /** Compares a render with tests/golden/<name>.wav (written on the first run: listen to it,
        then commit it; LABEL_UPDATE_GOLDEN=1 after an intended change). */
    void checkGolden (const juce::AudioBuffer<float>& audio, const char* name)
    {
        const auto golden = juce::File (LABEL_GOLDEN_DIR).getChildFile (juce::String (name) + ".wav");

        if (juce::SystemStats::getEnvironmentVariable ("LABEL_UPDATE_GOLDEN", {}).isNotEmpty() || ! golden.existsAsFile())
        {
            golden.getParentDirectory().createDirectory();
            golden.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream (golden.createOutputStream().release());
            auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (audio.getNumChannels())
                                                           .withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
            // Float: an effect's peaks can pass full scale (a phaser's resonance), which 24-bit clips.
            REQUIRE (writer != nullptr);
            writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
            writer.reset();
            FAIL_CHECK ("Wrote a new golden file (" << golden.getFullPathName() << "): listen to it, then commit it.");
            return;
        }

        const auto reference = readAudio (golden);
        REQUIRE (reference.getNumSamples() == audio.getNumSamples());
        CHECK (sameness (reference, audio) > 50.0);
    }
}

TEST_CASE ("chorus and phaser: they change the sound, Mix 0 leaves it, renders repeat, golden audio")
{
    for (const auto* type : { "chorus", "phaser" })
    {
        CAPTURE (type);
        EffectSong dry (nullptr);
        const auto plain = dry.render();

        EffectSong s (type);
        s.set ("mix", 0.0f);
        CHECK (sameness (plain, s.render()) > 60.0); // as it was

        s.set ("mix", 1.0f);
        s.set ("depth", 1.0f);
        s.set ("feedback", 0.5f);
        const auto wet = s.render();
        const auto change = sameness (plain, wet);
        MESSAGE (juce::String (type) << ": wet vs dry " << change << " dB");
        CHECK (change < 10.0); // clearly different

        CHECK (sameness (wet, s.render()) > 90.0); // the same every time (the sweep starts over)
        checkGolden (wet, type);
    }
}

namespace
{
    /** The largest jump between two samples of channel 0. */
    float biggestStep (const juce::AudioBuffer<float>& audio)
    {
        float biggest = 0.0f;
        for (int i = 1; i < audio.getNumSamples(); ++i)
            biggest = juce::jmax (biggest, std::abs (audio.getSample (0, i) - audio.getSample (0, i - 1)));
        return biggest;
    }
}

TEST_CASE ("an export lines an effect's latency up from the first sample")
{
    // Tracktion drops the graph's latency from the first block it writes, and wrote that block's
    // start in place of its end: the first ~10 ms played late, then jumped (patch 0004).
    EffectSong dry (nullptr);
    const auto plain = dry.render();

    // A look-ahead limiter that never reaches its ceiling is a pure delay: once lined up, the
    // sound as it was.
    EffectSong limiter ("limiter");
    REQUIRE (limiter.effect->getLatencySeconds() > 0.0);
    const auto limited = limiter.render();
    CHECK (sameness (plain, limited) > 60.0);
    CHECK (biggestStep (limited) < 0.05f); // a 220 Hz tone at 0.5 never jumps more than ~0.015
}
