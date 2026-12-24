// Label's Delay and Filter (dsp/Delay, dsp/Filter): echoes land where the tempo says, and the
// filter does to each frequency what its kind and slope promise.
#include "TestHelpers.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "dsp/Delay.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    /** A track playing `audio` through one effect. */
    struct Through
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::Plugin::Ptr effect;

        Through (const char* type, const juce::AudioBuffer<float>& audio)
        {
            auto& edit = song->getEdit();
            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            const auto file = temp.dir.getChildFile ("input.wav");
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
                auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (audio.getNumChannels())
                                                               .withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
                REQUIRE (writer != nullptr);
                writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
            }
            REQUIRE (track->insertWaveClip ("Input", file, { { {}, tracktion::TimePosition::fromSeconds (audio.getNumSamples() / rate) }, {} }, false) != nullptr);
            effect = effects::create (edit, type);
            REQUIRE (effect != nullptr);
            instruments::appendUserPlugin (*track, effect);
        }

        Through& set (const char* param, float value)
        {
            REQUIRE (effects::setParameter (*effect, param, value));
            return *this;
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

    /** A short click at 0.1 s, then quiet. */
    juce::AudioBuffer<float> click (double seconds)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * rate));
        b.clear();
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 48; ++i)
                b.setSample (ch, 4800 + i, 0.5f * std::sin (juce::MathConstants<float>::pi * (float) i / 48.0f));
        return b;
    }

    /** Where a channel is loudest between two times, in seconds after the click, and how loud. */
    std::pair<double, float> loudest (const juce::AudioBuffer<float>& a, int channel, double from, double to)
    {
        int best = 0;
        float level = 0.0f;
        for (int i = (int) ((from + 0.1) * rate); i < juce::jmin (a.getNumSamples(), (int) ((to + 0.1) * rate)); ++i)
            if (const auto v = std::abs (a.getSample (channel, i)); v > level)
            {
                level = v;
                best = i;
            }
        return { (best - 4800 - 24) / rate, level };
    }

    juce::AudioBuffer<float> sine (double frequency, double seconds, float level = 0.1f)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * rate));
        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                b.setSample (ch, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * i / rate));
        return b;
    }

    /** What the filter does to a steady tone, in dB. */
    double toneDb (double frequency, float kind, float slope, float resonance = 0.0f)
    {
        Through t ("filter", sine (frequency, 1.0, 0.05f));
        t.set ("cutoff", 1000.0f).set ("kind", kind).set ("slope", slope).set ("resonance", resonance);
        const auto out = t.render();
        return juce::Decibels::gainToDecibels (out.getRMSLevel (0, 24000, 19200) / (0.05 / std::sqrt (2.0)), -200.0);
    }
}

TEST_CASE ("a delay's echoes land on its note length at the song's tempo, each quieter than the last")
{
    Through t ("delay", click (2.0));
    t.set ("mix", 0.5f).set ("feedback", 0.5f).set ("lowCut", 20.0f).set ("highCut", 20000.0f).set ("note", 7.0f); // 1/8 dotted

    auto out = t.render(); // 120 BPM: 375 ms
    const auto first = loudest (out, 0, 0.2, 0.5), second = loudest (out, 0, 0.6, 0.9);
    CHECK (first.first == doctest::Approx (0.375).epsilon (0.002));
    CHECK (first.second == doctest::Approx (0.5).epsilon (0.02));
    CHECK (second.first == doctest::Approx (0.75).epsilon (0.002));
    CHECK (second.second == doctest::Approx (0.25).epsilon (0.02));
    CHECK (out.getMagnitude (0, 0, 4790) < 1.0e-6f);

    t.song->getEdit().tempoSequence.getTempos()[0]->setBpm (90.0);
    CHECK (loudest (t.render(), 0, 0.2, 0.8).first == doctest::Approx (0.5).epsilon (0.002));

    t.set ("sync", 0.0f).set ("time", 100.0f);
    CHECK (loudest (t.render(), 0, 0.05, 0.15).first == doctest::Approx (0.1).epsilon (0.005));

    // Mix at 0 leaves the sound exactly as it was.
    t.set ("mix", 0.0f);
    out = t.render();
    CHECK (loudest (out, 0, 0.02, 1.8).second < 1.0e-6f);
    CHECK (loudest (out, 0, -0.05, 0.05).second == doctest::Approx (0.5).epsilon (0.001));
}

TEST_CASE ("a ping-pong delay goes left, then right; its cuts make each echo duller")
{
    Through t ("delay", click (2.0));
    t.set ("mix", 0.5f).set ("feedback", 0.8f).set ("pingPong", 1.0f).set ("note", 5.0f).set ("lowCut", 20.0f).set ("highCut", 20000.0f);
    const auto out = t.render(); // 1/8 at 120: 250 ms
    CHECK (loudest (out, 0, 0.2, 0.3).second > 0.4f);
    CHECK (loudest (out, 1, 0.2, 0.3).second < 1.0e-4f);
    CHECK (loudest (out, 1, 0.45, 0.55).second > 0.3f);
    CHECK (loudest (out, 0, 0.45, 0.55).second < 1.0e-4f);

    t.set ("pingPong", 0.0f).set ("feedback", 0.95f).set ("highCut", 500.0f);
    const auto dull = t.render();
    // Without the cut each echo is 0.95 of the last.
    CHECK (loudest (dull, 0, 0.45, 0.55).second < 0.8f * loudest (dull, 0, 0.2, 0.3).second);
}

TEST_CASE ("a tempo change doesn't click in a delay, and no note is longer than it can hold")
{
    Through t ("delay", sine (220.0, 3.0, 0.25f));
    t.set ("mix", 0.5f).set ("feedback", 0.3f);
    t.song->getEdit().tempoSequence.insertTempo (tracktion::BeatPosition::fromBeats (3.0), 77.0, 1.0f);
    const auto out = t.render();
    float jump = 0.0f;
    for (int i = 1; i < out.getNumSamples() - 1; ++i)
        jump = juce::jmax (jump, std::abs (out.getSample (0, i) - out.getSample (0, i - 1)));
    CHECK (jump < 0.03f); // the tone alone moves 0.0072 a sample, and its echoes add at most 0.0103

    for (int n = 0; n < (int) DelayEffect::notes().size(); ++n)
        for (const auto bpm : { 20.0, 60.0, 300.0 })
            CHECK (DelayEffect::noteSeconds (n, bpm) <= DelayEffect::longest);
    CHECK (DelayEffect::noteSeconds (12, 60.0) == doctest::Approx (4.0));
    CHECK (DelayEffect::noteSeconds (12, 30.0) == doctest::Approx (4.0)); // eight seconds, halved
}

TEST_CASE ("the filter's kinds and slopes, and its resonance")
{
    enum { low, high, band, notch };
    CHECK (toneDb (1000, low, 0) == doctest::Approx (-3.0).epsilon (0.03));
    CHECK (toneDb (1000, low, 1) == doctest::Approx (-3.0).epsilon (0.03));
    CHECK (toneDb (100, low, 1) == doctest::Approx (0.0).epsilon (0.05));
    CHECK (toneDb (4000, low, 0) < -23.0);
    CHECK (toneDb (4000, low, 1) < -46.0);
    CHECK (toneDb (250, high, 0) == doctest::Approx (-24.1).epsilon (0.02));
    CHECK (toneDb (250, high, 1) == doctest::Approx (-48.2).epsilon (0.02));
    CHECK (toneDb (8000, high, 1) == doctest::Approx (0.0).epsilon (0.05));
    CHECK (toneDb (1000, band, 1, 1.0f) == doctest::Approx (0.0).epsilon (0.1));
    CHECK (toneDb (1000, notch, 0) < -40.0);
    CHECK (toneDb (1000, low, 0, 1.0f) == doctest::Approx (21.0).epsilon (0.03));
}

TEST_CASE ("the filter's parameters move without clicks, and a song's older delay and filter still open")
{
    Through t ("filter", sine (100.0, 2.0, 0.25f));
    auto automate = [&] (const char* id, float to)
    {
        auto& curve = t.effect->getAutomatableParameterByID (id)->getCurve();
        curve.addPoint (tracktion::TimePosition(), 0.0f, 1.0f, nullptr);
        curve.addPoint (tracktion::TimePosition::fromSeconds (1.0), 0.0f, 1.0f, nullptr);
        curve.addPoint (tracktion::TimePosition::fromSeconds (1.0), to, 1.0f, nullptr);
    };
    automate ("kind", 1.0f);
    automate ("slope", 1.0f);
    const auto out = t.render();
    float jump = 0.0f;
    for (int i = 1; i < out.getNumSamples() - 1; ++i)
        jump = juce::jmax (jump, std::abs (out.getSample (0, i) - out.getSample (0, i - 1)));
    CHECK (jump < 0.01f); // the tone alone moves 0.0033 a sample

    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    for (const auto* type : { te::DelayPlugin::xmlTypeName, te::LowPassPlugin::xmlTypeName })
        instruments::appendUserPlugin (*track, edit.getPluginCache().createNewPlugin (type, {}));
    const auto json = song->toJson();
    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    const auto plugins = instruments::userPlugins (*te::getAudioTracks (reopened->getEdit())[0]);
    REQUIRE (plugins.size() == 2);
    CHECK (dynamic_cast<te::DelayPlugin*> (plugins[0]) != nullptr);
    CHECK (dynamic_cast<te::LowPassPlugin*> (plugins[1]) != nullptr);
}
