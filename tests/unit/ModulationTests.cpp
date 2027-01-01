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

        /** Plays `audio` (written to a file) through the effect. */
        EffectSong (const char* type, const juce::AudioBuffer<float>& audio)
        {
            auto& edit = song->getEdit();
            track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            const auto file = temp.dir.getChildFile ("input.wav");
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
                auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (audio.getNumChannels())
                                                               .withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
                REQUIRE (writer != nullptr);
                writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
            }
            const auto length = tracktion::TimePosition::fromSeconds (audio.getNumSamples() / rate);
            REQUIRE (track->insertWaveClip ("Input", file, { { {}, length }, {} }, false) != nullptr);
            effect = effects::create (edit, type);
            REQUIRE (effect != nullptr);
            instruments::appendUserPlugin (*track, effect);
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
        if (juce::String (type) == "chorus")
            s.set ("width", 0.0f); // as it sounded before it had one: the golden file is from then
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
    /** Stereo: each part a sine of (start s, end s, hz, amplitude), summed. */
    juce::AudioBuffer<float> tones (double seconds, std::initializer_list<std::tuple<double, double, double, float>> parts)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * rate));
        b.clear();
        for (const auto& [from, to, hz, amplitude] : parts)
            for (int i = (int) (from * rate); i < juce::jmin (b.getNumSamples(), (int) (to * rate)); ++i)
                for (int ch = 0; ch < 2; ++ch)
                    b.addSample (ch, i, amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
        return b;
    }

    /** RMS of channel 0 between two times, in dB. */
    double rmsDb (const juce::AudioBuffer<float>& a, double from, double to)
    {
        const auto s = (int) (from * rate), e = juce::jmin (a.getNumSamples(), (int) (to * rate));
        return juce::Decibels::gainToDecibels (a.getRMSLevel (0, s, e - s), -150.0f);
    }

    /** The level of one frequency (Goertzel) in channel 0 between two times, in dB. */
    double toneDb (const juce::AudioBuffer<float>& audio, double hz, double from, double to)
    {
        const auto a = (int) (from * rate), b = juce::jmin (audio.getNumSamples(), (int) (to * rate));
        const auto coefficient = 2.0 * std::cos (juce::MathConstants<double>::twoPi * hz / rate);
        double s1 = 0, s2 = 0;
        for (int i = a; i < b; ++i)
        {
            const auto s0 = audio.getSample (0, i) + coefficient * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        return juce::Decibels::gainToDecibels (std::sqrt (s1 * s1 + s2 * s2 - coefficient * s1 * s2) / juce::jmax (1, b - a), -150.0);
    }
}

TEST_CASE ("chorus: Width makes a mono sound wide, and 0 leaves both sides the same")
{
    // The sides' difference, in dB under their sum.
    const auto apart = [] (const juce::AudioBuffer<float>& a)
    {
        double sum = 0, difference = 0;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const auto l = (double) a.getSample (0, i), r = (double) a.getSample (1, i);
            sum += (l + r) * (l + r);
            difference += (l - r) * (l - r);
        }
        return 10.0 * std::log10 (std::max (difference, 1e-30) / sum);
    };

    EffectSong s ("chorus");
    CHECK (s.effect->getAutomatableParameterByID ("width")->getCurrentValue() == doctest::Approx (0.5f)); // a new one
    const auto half = apart (s.render());
    s.set ("width", 1.0f);
    const auto full = apart (s.render());
    s.set ("width", 0.0f);
    const auto none = apart (s.render());

    MESSAGE ("sides' difference: Width 0 " << none << " dB, 50% " << half << " dB, 100% " << full << " dB");
    CHECK (none < -100.0);
    CHECK (half > -20.0);
    CHECK (full > half);
}

TEST_CASE ("chorus: one from a song made before Width keeps its sides together")
{
    auto song = Project::createUntitled (engine());
    auto plugin = effects::create (song->getEdit(), "chorus");
    REQUIRE (plugin != nullptr);
    auto old = plugin->state.createCopy();
    old.removeProperty ("width", nullptr);
    plugin->restorePluginStateFromValueTree (old);
    CHECK (plugin->getAutomatableParameterByID ("width")->getCurrentValue() == 0.0f);
}

TEST_CASE ("gate: lets loud passages through, shuts the quiet one between them")
{
    // Loud (-6 dB), very quiet (-60 dB, like hiss), loud again.
    const auto input = tones (2.0, { { 0.0, 0.5, 220.0, 0.5f }, { 0.5, 1.5, 220.0, 0.001f }, { 1.5, 2.0, 220.0, 0.5f } });
    EffectSong s ("gate", input);
    s.set ("threshold", -40.0f);
    s.set ("range", -80.0f);
    const auto out = s.render();

    MESSAGE ("gate: loud " << rmsDb (out, 0.1, 0.45) << " dB (in " << rmsDb (input, 0.1, 0.45) << "), quiet " << rmsDb (out, 1.1, 1.45)
             << " dB (in " << rmsDb (input, 1.1, 1.45) << "), loud again " << rmsDb (out, 1.6, 1.95));
    CHECK (rmsDb (out, 0.1, 0.45) == doctest::Approx (rmsDb (input, 0.1, 0.45)).epsilon (0.02)); // open: as it was
    CHECK (rmsDb (out, 1.1, 1.45) < rmsDb (input, 1.1, 1.45) - 40.0);                          // shut after hold + release
    CHECK (rmsDb (out, 1.6, 1.95) == doctest::Approx (rmsDb (input, 1.6, 1.95)).epsilon (0.02)); // open again
    CHECK (sameness (out, s.render()) > 90.0);
    checkGolden (out, "gate");
}

TEST_CASE ("de-esser: turns down the sound above its frequency when it's loud, leaves the rest")
{
    // A 200 Hz "voice" with a loud 8 kHz "s", and a little at 3 kHz (below the band).
    const auto input = tones (1.0, { { 0.0, 1.0, 200.0, 0.3f }, { 0.0, 1.0, 8000.0, 0.3f }, { 0.0, 1.0, 3000.0, 0.02f } });

    EffectSong off ("deesser", input);
    off.set ("threshold", 0.0f); // nothing that loud: the split adds back up exactly
    CHECK (sameness (input, off.render()) > 50.0);

    EffectSong s ("deesser", input);
    s.set ("frequency", 8000.0f);
    s.set ("threshold", -30.0f);
    s.set ("range", -12.0f);
    const auto out = s.render();
    const auto ess = toneDb (out, 8000.0, 0.2, 0.9) - toneDb (input, 8000.0, 0.2, 0.9);
    const auto voice = toneDb (out, 200.0, 0.2, 0.9) - toneDb (input, 200.0, 0.2, 0.9);
    const auto below = toneDb (out, 3000.0, 0.2, 0.9) - toneDb (input, 3000.0, 0.2, 0.9);
    MESSAGE ("de-esser: 8 kHz " << ess << " dB, 3 kHz " << below << " dB, 200 Hz " << voice << " dB");
    CHECK (ess < -9.0);                         // turned down, close to the range
    CHECK (ess > -12.5);                        // never past the range
    CHECK (std::abs (voice) < 0.5);             // the voice as it was
    CHECK (below < 0.05);                       // never boosted (a high-pass split boosted here)
    CHECK (sameness (out, s.render()) > 90.0);
    checkGolden (out, "deesser");
}

TEST_CASE ("saturation: adds harmonics, rounds peaks off, keeps quiet sound at its level, reports its latency")
{
    const auto input = tones (1.0, { { 0.0, 1.0, 220.0, 0.5f } });
    EffectSong s ("saturation", input);
    s.set ("drive", 12.0f);
    s.set ("output", 0.0f);
    CHECK (s.effect->getLatencySeconds() > 0.0); // the oversampling's delay, for the engine to line up
    const auto out = s.render();

    const auto third = toneDb (out, 660.0, 0.2, 0.9) - toneDb (out, 220.0, 0.2, 0.9);
    MESSAGE ("saturation: 3rd harmonic " << third << " dB below the fundamental (input: " << toneDb (input, 660.0, 0.2, 0.9) - toneDb (input, 220.0, 0.2, 0.9) << ")");
    CHECK (third > -30.0);                                        // a real harmonic now
    CHECK (toneDb (input, 660.0, 0.2, 0.9) - toneDb (input, 220.0, 0.2, 0.9) < -80.0); // none before
    CHECK (out.getMagnitude (0, out.getNumSamples()) < 0.5f);     // the peaks rounded off, never louder

    // Quiet sound (-40 dB) keeps its level, whatever the Drive.
    const auto quiet = tones (1.0, { { 0.0, 1.0, 220.0, 0.01f } });
    EffectSong q ("saturation", quiet);
    q.set ("drive", 24.0f);
    const auto quietOut = q.render();
    CHECK (std::abs (rmsDb (quietOut, 0.2, 0.9) - rmsDb (quiet, 0.2, 0.9)) < 0.5);
    CHECK (sameness (out, s.render()) > 90.0);
    checkGolden (out, "saturation");
}

TEST_CASE ("saturation: bright sound driven hard gets harmonics, not false tones")
{
    // 7 kHz's harmonics above 24 kHz fold back in between the real ones if the curve makes them at too low a
    // rate: its 5th (35 kHz) to 13 kHz, its 7th (49 kHz) to 1 kHz.
    EffectSong s ("saturation", tones (1.0, { { 0.0, 1.0, 7000.0, 0.9f } }));
    s.set ("drive", 24.0f);
    s.set ("output", 0.0f);
    const auto out = s.render();
    const auto real = toneDb (out, 7000.0, 0.2, 0.9);

    // Harmonics 3 to 41 (tanh makes odd ones), where each lands at 48 kHz.
    double worst = -200.0;
    for (int h = 3; h <= 41; h += 2)
    {
        const auto at = std::abs (std::remainder (7000.0 * h, 48000.0));
        if (at > 20.0 && at < 20000.0 && std::fmod (at, 7000.0) > 1.0)
            worst = std::max (worst, toneDb (out, at, 0.2, 0.9) - real);
    }
    MESSAGE ("saturation: the loudest false tone is " << worst << " dB against the real one");
    CHECK (worst < -50.0);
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

    // Saturation at Drive 0 dB is tanh of the sound (the oversampling's filters pass it).
    EffectSong saturation ("saturation");
    saturation.set ("drive", 0.0f);
    saturation.set ("output", 0.0f);
    auto expected = plain;
    for (int ch = 0; ch < expected.getNumChannels(); ++ch)
        for (int i = 0; i < expected.getNumSamples(); ++i)
            expected.setSample (ch, i, std::tanh (expected.getSample (ch, i)));
    const auto saturated = saturation.render();
    CHECK (sameness (expected, saturated) > 40.0);
    CHECK (biggestStep (saturated) < 0.05f);
}

TEST_CASE ("pitch shift: an octave up moves a tone to twice its frequency, 0 leaves it")
{
    // A 220 Hz sine through Pitch Shift (Tracktion's, on the time-stretcher Label builds in).
    EffectSong up ("pitch");
    up.set ("semitones up", 12.0f);
    const auto shifted = up.render();
    const auto at220 = toneDb (shifted, 220.0, 0.5, 1.5);
    const auto at440 = toneDb (shifted, 440.0, 0.5, 1.5);
    MESSAGE ("pitch +12: 220 Hz " << at220 << " dB, 440 Hz " << at440 << " dB");
    CHECK (at440 > at220 + 20.0);
    CHECK (rmsDb (shifted, 0.5, 1.5) > -20.0); // still about as loud (the sine is -9 dB RMS)

    EffectSong level ("pitch");
    const auto same = level.render();
    CHECK (toneDb (same, 220.0, 0.5, 1.5) > toneDb (same, 440.0, 0.5, 1.5) + 20.0);

    // A song saved with Pitch Shift before the stretcher was built in plays with it now: the
    // plugin keeps no stretch mode of its own unless one was chosen.
    CHECK_FALSE (up.effect->state.hasProperty (te::IDs::mode));
}
