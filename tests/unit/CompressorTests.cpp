// Label's Compressor (dsp/Compressor): what it takes off steady tones, its knee, mix and low cut, and
// the reduction shown for it and for the limiter, gate and de-esser. Its key: SidechainTests.
#include "TestHelpers.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/Sidechain.h"
#include "dsp/Compressor.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    /** A track playing 2 s of a sine through one effect. */
    struct Tone
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::Plugin::Ptr effect;

        Tone (const char* type, double frequency, float level)
        {
            auto& edit = song->getEdit();
            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            const auto file = writeSine (temp.dir.getChildFile ("sine.wav"), 2.0, frequency, level);
            REQUIRE (track->insertWaveClip ("Sine", file, { { {}, tracktion::TimePosition::fromSeconds (2.0) }, {} }, false) != nullptr);
            effect = effects::create (edit, type);
            REQUIRE (effect != nullptr);
            instruments::appendUserPlugin (*track, effect);
        }

        Tone& set (const char* param, float value)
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

        /** The tone's peak level once it has settled, in dB. */
        double settled() { return juce::Decibels::gainToDecibels (render().getMagnitude (0, 60000, 24000)); }
    };
}

TEST_CASE ("the compressor's curve: nothing under the knee, the ratio above it, half way in between")
{
    const auto off = [] (float level, float ratio, float knee) { return CompressorEffect::reductionDb (level, -20.0f, ratio, knee); };
    CHECK (off (-30, 4, 0) == 0.0f);
    CHECK (off (0, 4, 0) == doctest::Approx (-15.0));
    CHECK (off (0, 20, 0) == doctest::Approx (-19.0));
    CHECK (off (0, 1, 12) == 0.0f);
    CHECK (off (-20, 4, 12) == doctest::Approx (-1.125));
    CHECK (off (-26, 4, 12) == 0.0f);
    CHECK (off (-14, 4, 12) == doctest::Approx (-4.5)); // the knee ends on the line
}

TEST_CASE ("a steady tone comes out as loud as the ratio says, whatever its pitch")
{
    const auto in = juce::Decibels::gainToDecibels (0.5); // -6.02 dB peak
    for (const auto hz : { 60.0, 220.0, 3000.0 })
    {
        CAPTURE (hz);
        Tone t ("compressor", hz, 0.5f);
        t.set ("threshold", -18.0f).set ("ratio", 4.0f).set ("knee", 0.0f);
        CHECK (t.settled() == doctest::Approx (-18.0 + (in + 18.0) / 4.0).epsilon (0.03));
    }

    Tone t ("compressor", 220.0, 0.5f);
    t.set ("threshold", 0.0f).set ("knee", 0.0f);
    CHECK (t.settled() == doctest::Approx (in).epsilon (0.002)); // under the threshold: untouched
    t.set ("threshold", -30.0f).set ("output", 12.0f).set ("mix", 0.0f);
    CHECK (t.settled() == doctest::Approx (in).epsilon (0.002)); // all of the untouched sound
}

TEST_CASE ("the compressor's low cut keeps bass from setting it off")
{
    Tone t ("compressor", 60.0, 0.5f);
    t.set ("threshold", -18.0f).set ("ratio", 10.0f).set ("knee", 0.0f);
    const auto all = t.settled();
    t.set ("lowCut", 500.0f);
    CHECK (all < -15.0);
    CHECK (t.settled() == doctest::Approx (juce::Decibels::gainToDecibels (0.5)).epsilon (0.01));
}

TEST_CASE ("attack: the first moments of a sound come through before it is turned down")
{
    Tone t ("compressor", 1000.0, 0.5f);
    t.set ("threshold", -30.0f).set ("ratio", 20.0f).set ("knee", 0.0f).set ("attack", 50.0f);
    const auto out = t.render();
    CHECK (out.getMagnitude (0, 0, 240) > 0.4f);                                    // 5 ms
    CHECK (out.getMagnitude (0, 2352, 96) < 0.2f);                                  // 50 ms: most of the way
    CHECK (out.getMagnitude (0, 24000, 4800) < 0.05f);
}

TEST_CASE ("effects that turn the sound down say how far, once")
{
    const auto shown = [] (Tone& t)
    {
        const auto all = effects::reductions (t.song->getEdit());
        return (double) all.getProperty (t.effect->itemID.toString(), 0.0);
    };

    Tone compressor ("compressor", 220.0, 0.5f);
    compressor.set ("threshold", -18.0f).set ("ratio", 4.0f).set ("knee", 0.0f).render();
    CHECK (shown (compressor) == doctest::Approx (-9.0).epsilon (0.03));
    CHECK (effects::reductions (compressor.song->getEdit()).isVoid()); // taken

    Tone limiter ("limiter", 220.0, 0.5f);
    limiter.set ("ceiling", -12.0f).render();
    CHECK (shown (limiter) == doctest::Approx (-6.0).epsilon (0.03));

    Tone quiet ("limiter", 220.0, 0.1f);
    quiet.render();
    CHECK (shown (quiet) == 0.0);

    Tone deesser ("deesser", 6000.0, 0.5f);
    deesser.render();
    CHECK (shown (deesser) == doctest::Approx (-12.0).epsilon (0.05));
}

TEST_CASE ("a song's older compressor still opens, with its key input")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    auto kick = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    auto older = edit.getPluginCache().createNewPlugin (te::CompressorPlugin::xmlTypeName, {});
    instruments::appendUserPlugin (*track, older);
    REQUIRE (sidechain::setKey (*older, kick.get()));
    const auto json = song->toJson();
    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    const auto tracks = te::getAudioTracks (reopened->getEdit());
    REQUIRE (tracks.size() == 2);
    auto* again = instruments::userPlugins (*tracks[0]).getFirst();
    REQUIRE (dynamic_cast<te::CompressorPlugin*> (again) != nullptr);
    CHECK (sidechain::keyOf (*again) == tracks[1]);
}
