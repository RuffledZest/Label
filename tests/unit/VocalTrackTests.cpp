// Vocal tracks in a song: the VocalPlugin, the render cache, saving and opening.
#include "TestHelpers.h"
#include "TestVoice.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Vocals.h"

using namespace label;
using namespace label::test;

namespace
{
    struct VocalSong
    {
        std::unique_ptr<Project> song;
        te::AudioTrack* track = nullptr;
        te::MidiClip* clip = nullptr;
        VocalPlugin* vocal = nullptr;
    };

    /** A vocal track singing さ く ら (A4 B4 C5, half a beat... one beat each at 120 bpm) from 1 s. */
    VocalSong makeVocalSong()
    {
        VocalSong s;
        s.song = Project::createUntitled (engine());
        auto& edit = s.song->getEdit();
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        REQUIRE (track != nullptr);
        s.track = track.get();
        s.track->setName ("Vocal 1");
        instruments::setKind (*s.track, "vocal");

        auto plugin = vocals::create (edit);
        REQUIRE (plugin != nullptr);
        s.track->pluginList.insertPlugin (plugin, 0, nullptr);
        s.vocal = vocals::pluginOf (*s.track);
        REQUIRE (s.vocal != nullptr);
        s.vocal->setVoiceFolder (sharedTestVoicebank(), nullptr);

        auto clip = s.track->insertMIDIClip ("Verse", { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);
        REQUIRE (clip != nullptr);
        s.clip = clip.get();

        const char* lyrics[] { "さ", "く", "ら" };
        int pitch[] { 69, 71, 72 };

        for (int i = 0; i < 3; ++i)
        {
            auto* note = s.clip->getSequence().addNote (pitch[i], tracktion::BeatPosition::fromBeats (i), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            REQUIRE (note != nullptr);
            vocals::setLyric (*note, juce::String::fromUTF8 (lyrics[i]), nullptr);
        }

        return s;
    }

    float peakBetween (const juce::AudioBuffer<float>& audio, double rate, double from, double to)
    {
        const auto first = juce::jlimit (0, audio.getNumSamples(), (int) (from * rate));
        const auto last = juce::jlimit (first, audio.getNumSamples(), (int) (to * rate));
        return last > first ? audio.getMagnitude (0, first, last - first) : 0.0f;
    }
}

TEST_CASE ("a vocal track's notes reach the renderer in seconds, with lyrics")
{
    auto s = makeVocalSong();
    const auto notes = vocals::notesOf (*s.track);

    REQUIRE (notes.size() == 3);
    CHECK (notes[0].start == doctest::Approx (1.0));
    CHECK (notes[0].end == doctest::Approx (1.5)); // one beat at 120 bpm
    CHECK (notes[2].pitch == 72);
    CHECK (notes[1].lyric == juce::String::fromUTF8 ("く"));
    CHECK (notes[0].velocity == doctest::Approx (1.0));

    // The voice plugin is the track's own, not a user effect.
    CHECK (instruments::userPlugins (*s.track).isEmpty());
}

TEST_CASE ("a vocal track sings where its notes are, after rendering")
{
    TempFolder temp;
    auto s = makeVocalSong();
    CHECK (vocals::updateRenderer (*s.track).isEmpty());

    auto& renderer = s.vocal->getRenderer();
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    CHECK (renderer.getStatus().phrases == 1);
    CHECK (renderer.getStatus().missing.isEmpty());

    const auto out = temp.dir.getChildFile ("vocal.wav");
    REQUIRE (te::Renderer::renderToFile (s.song->getEdit(), out, false));

    double rate = 0;
    const auto audio = readAudio (out, &rate);
    CHECK (peakBetween (audio, rate, 0.0, 0.8) < 1.0e-4f);  // silent before the phrase
    CHECK (peakBetween (audio, rate, 1.1, 2.4) > 0.05f);    // singing
    CHECK (peakBetween (audio, rate, 1.1, 2.4) < 1.0f);     // and not clipping
    CHECK (peakBetween (audio, rate, 2.8, 3.5) < 1.0e-3f);  // quiet after the last note
}

TEST_CASE ("the render cache reuses phrases: moving one renders nothing new")
{
    auto s = makeVocalSong();
    vocals::updateRenderer (*s.track);
    auto& renderer = s.vocal->getRenderer();
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));

    // Same notes, moved two seconds later: ready at once (no render needed).
    s.clip->setStart (tracktion::TimePosition::fromSeconds (3.0), false, true);
    vocals::updateRenderer (*s.track);
    CHECK (renderer.getStatus().isReady());

    // Change a lyric: that phrase renders again.
    vocals::setLyric (*s.clip->getSequence().getNotes()[1], juce::String::fromUTF8 ("ま"), nullptr);
    vocals::updateRenderer (*s.track);
    CHECK_FALSE (renderer.getStatus().isReady());
    CHECK (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
}

TEST_CASE ("vocal tracks, their voicebank and lyrics survive save and reopen")
{
    auto s = makeVocalSong();
    const auto json = s.song->toJson();
    CHECK ((int) json["version"] == 4);

    const auto& t = json["tracks"][0];
    CHECK (t["kind"].toString() == "vocal");
    CHECK (t["voice"].toString() == sharedTestVoicebank().getFullPathName());
    CHECK (t["plugins"].size() == 0);
    CHECK (t["clips"][0]["notes"][2]["lyric"].toString() == juce::String::fromUTF8 ("ら"));

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), s.song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());
    CHECK (juce::JSON::toString (reopened->toJson()) == juce::JSON::toString (json));

    auto* track = te::getAudioTracks (reopened->getEdit())[0];
    REQUIRE (vocals::pluginOf (*track) != nullptr);
    CHECK (vocals::pluginOf (*track)->getVoiceFolder() == sharedTestVoicebank());
}

TEST_CASE ("a song whose voicebank moved opens with a warning")
{
    auto s = makeVocalSong();
    auto json = s.song->toJson();
    json["tracks"][0].getDynamicObject()->setProperty ("voice", "C:/nowhere/at/all/voicebank");

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), s.song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    REQUIRE (warnings.size() == 1);
    CHECK (warnings[0].contains ("voicebank"));

    // It renders nothing (and says why) instead of failing.
    auto* track = te::getAudioTracks (reopened->getEdit())[0];
    CHECK (vocals::updateRenderer (*track).isNotEmpty());
}

TEST_CASE ("version 3 projects migrate to version 4 unchanged")
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("format", format::formatName);
    o->setProperty ("version", 3);
    o->setProperty ("tracks", juce::Array<juce::var>());
    juce::var json (o);

    REQUIRE (format::migrate (json).wasOk());
    CHECK ((int) json["version"] == 4);
    CHECK (json["tracks"].size() == 0);
}
