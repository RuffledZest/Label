#include "TestHelpers.h"
#include "daw/Effects.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "dsp/DrumSampler.h"
#include "dsp/JapaneseInstruments.h"
#include "dsp/Sampler.h"

#include <tracktion_engine/testing/tracktion_EnginePlayer.h>

using namespace label;
using namespace label::test;

namespace
{
    /** An instrument track playing a C major chord for one beat, from 1 s. */
    std::unique_ptr<Project> makeInstrumentSong (const juce::String& preset = "keys")
    {
        auto song = Project::createUntitled (engine());
        auto& edit = song->getEdit();
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        REQUIRE (track != nullptr);
        track->setName ("Keys");
        instruments::setKind (*track, "instrument");
        instruments::appendUserPlugin (*track, instruments::create (edit, preset));

        auto clip = track->insertMIDIClip ("Chord", { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);
        REQUIRE (clip != nullptr);
        for (int pitch : { 60, 64, 67 })
            clip->getSequence().addNote (pitch, tracktion::BeatPosition::fromBeats (0.0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);

        return song;
    }
}

TEST_CASE ("every built-in preset creates its instrument: 4OSC, the drum sampler, the sampler or a modelled one")
{
    auto song = Project::createUntitled (engine());

    for (const auto& preset : instruments::presets())
    {
        auto plugin = instruments::create (song->getEdit(), preset.id);
        REQUIRE (plugin != nullptr);
        CHECK (plugin->isSynth());

        if (juce::String (preset.id) == "drums" || juce::String (preset.id).startsWith ("kit-"))
            CHECK (dynamic_cast<DrumSampler*> (plugin.get()) != nullptr);
        else if (juce::String (preset.id) == "sampler")
            CHECK (dynamic_cast<Sampler*> (plugin.get()) != nullptr);
        else if (juce::String (preset.group) == "Japanese instruments" && juce::String (preset.id) != "kit-taiko")
        {
            CHECK (dynamic_cast<ModelledInstrument*> (plugin.get()) != nullptr);
            CHECK (effects::nameOf (*plugin) == preset.name);
        }
        else
        {
            CHECK (dynamic_cast<te::FourOscPlugin*> (plugin.get()) != nullptr);
            CHECK (effects::nameOf (*plugin) == "Synth");
        }
    }
}

TEST_CASE ("user plugins exclude the track's own volume/pan and meter, and sit before them")
{
    auto song = makeInstrumentSong();
    auto* track = te::getAudioTracks (song->getEdit())[0];

    const auto plugins = instruments::userPlugins (*track);
    REQUIRE (plugins.size() == 1);
    CHECK (track->pluginList[0] == plugins[0]); // instrument first, volume/pan after
    CHECK (instruments::kindOf (*track) == "instrument");
}

TEST_CASE ("instrument tracks, MIDI notes and synth settings survive save and reopen")
{
    auto song = makeInstrumentSong ("bass");
    const auto json = song->toJson();

    const auto& t = json["tracks"][0];
    CHECK (t["kind"].toString() == "instrument");
    REQUIRE (t["plugins"].size() == 1);
    CHECK (t["plugins"][0]["type"].toString() == "4osc");
    CHECK (t["plugins"][0]["state"].toString().contains ("waveShape1=\"3\"")); // the bass preset's saw

    const auto& clip = t["clips"][0];
    CHECK (clip["kind"].toString() == "midi");
    REQUIRE (clip["notes"].size() == 3);
    CHECK ((int) clip["notes"][1]["pitch"] == 64);
    CHECK ((double) clip["notes"][1]["length"] == doctest::Approx (1.0));

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());
    CHECK (juce::JSON::toString (reopened->toJson()) == juce::JSON::toString (json));
}

TEST_CASE ("a version 1 project is migrated and opens")
{
    TempFolder temp;
    const auto audio = writeSine (temp.dir.getChildFile ("Old Song.label/audio/Drums.wav"), 1.0);
    const auto bundle = temp.dir.getChildFile ("Old Song.label");

    // Exactly what Label 0.0.1 wrote (format version 1).
    bundle.getChildFile ("project.json").replaceWithText (R"({
      "format": "label-project", "version": 1, "savedWith": "Label 0.0.1",
      "tempo": { "bpm": 128.0, "timeSignature": [4, 4] }, "master": { "volumeDb": 0.0 },
      "tracks": [ { "type": "audio", "name": "Drums", "colour": "#5B8DEF", "mute": false, "solo": false,
                    "volumeDb": -2.0, "pan": 0.0,
                    "clips": [ { "name": "Drums", "source": "audio/Drums.wav", "start": 0.5, "length": 1.0, "offset": 0.0, "gainDb": 0.0 } ] } ]
    })");

    juce::var v1;
    REQUIRE (juce::JSON::parse (bundle.getChildFile ("project.json").loadFileAsString(), v1).wasOk());
    REQUIRE (format::migrate (v1).wasOk());
    CHECK ((int) v1["version"] == format::currentVersion);
    CHECK (v1["tracks"][0]["kind"].toString() == "audio");
    CHECK (v1["tracks"][0]["type"].isVoid());
    CHECK (v1["tracks"][0]["clips"][0]["kind"].toString() == "audio");

    juce::String error;
    juce::StringArray warnings;
    auto song = Project::open (engine(), bundle, error, warnings);
    REQUIRE (song != nullptr);
    CHECK (warnings.isEmpty());

    auto tracks = te::getAudioTracks (song->getEdit());
    REQUIRE (tracks.size() == 1);
    CHECK (tracks[0]->getName() == "Drums");
    CHECK (tracks[0]->getClips().size() == 1);
    CHECK (song->getEdit().tempoSequence.getTempo (0)->getBpm() == doctest::Approx (128.0));

    SUBCASE ("and saves back as the current version")
    {
        REQUIRE (song->save().wasOk());
        juce::var saved;
        REQUIRE (juce::JSON::parse (bundle.getChildFile ("project.json").loadFileAsString(), saved).wasOk());
        CHECK ((int) saved["version"] == format::currentVersion);
        CHECK (saved["tracks"][0]["kind"].toString() == "audio");
    }
}

TEST_CASE ("a song saved at every earlier format version opens, and saves back as the current one")
{
    for (int version = 2; version <= format::currentVersion; ++version)
    {
        INFO ("version " << version);
        TempFolder temp;
        const auto bundle = temp.dir.getChildFile ("Old Song.label");
        writeSine (bundle.getChildFile ("audio/Drums.wav"), 1.0);

        // The fields every version since 2 has had; later versions only add optional ones, except
        // the tempo: one "bpm" until 7, a list of changes from 8.
        const juce::String tempo = version >= 8 ? R"("changes": [ { "beat": 0, "bpm": 96.0 } ])" : R"("bpm": 96.0)";
        bundle.getChildFile ("project.json").replaceWithText (R"({
          "format": "label-project", "version": )" + juce::String (version) + R"(, "savedWith": "Label 0.0.1",
          "tempo": { )" + tempo + R"(, "timeSignature": [4, 4] }, "master": { "volumeDb": -1.0 },
          "tracks": [ { "kind": "audio", "name": "Drums", "colour": "#5B8DEF", "mute": false, "solo": false,
                        "volumeDb": -2.0, "pan": 0.25, "plugins": [], "sends": [],
                        "clips": [ { "kind": "audio", "name": "Drums", "source": "audio/Drums.wav", "start": 0.5, "length": 1.0, "offset": 0.0, "gainDb": 0.0 } ] } ]
        })");

        juce::String error;
        juce::StringArray warnings;
        auto song = Project::open (engine(), bundle, error, warnings);
        REQUIRE_MESSAGE (song != nullptr, error);
        CHECK (warnings.isEmpty());

        auto tracks = te::getAudioTracks (song->getEdit());
        REQUIRE (tracks.size() == 1);
        CHECK (tracks[0]->getClips().size() == 1);
        CHECK (tracks[0]->getVolumePlugin()->getVolumeDb() == doctest::Approx (-2.0f));
        CHECK (song->getEdit().tempoSequence.getTempo (0)->getBpm() == doctest::Approx (96.0));

        REQUIRE (song->save().wasOk());
        juce::var saved;
        REQUIRE (juce::JSON::parse (bundle.getChildFile ("project.json").loadFileAsString(), saved).wasOk());
        CHECK ((int) saved["version"] == format::currentVersion);
    }

    // A song from a newer Label is refused rather than opened with parts missing.
    auto* o = new juce::DynamicObject();
    o->setProperty ("format", format::formatName);
    o->setProperty ("version", format::currentVersion + 1);
    juce::var newer (o);
    CHECK (format::migrate (newer).failed());
}

TEST_CASE ("every preset plays a chord at a healthy level (audible, with headroom)")
{
    for (const auto& preset : instruments::presets())
    {
        if (juce::String (preset.id) == "drums" || juce::String (preset.id).startsWith ("kit-"))
            continue; // no pads on a chord's notes (DrumSamplerTests)
        if (juce::String (preset.id) == "sampler")
            continue; // silent until it has a file (SamplerTests)

        TempFolder temp;
        auto song = makeInstrumentSong (preset.id);
        const auto out = temp.dir.getChildFile ("preset.wav");
        REQUIRE (te::Renderer::renderToFile (song->getEdit(), out, false));

        const auto audio = readAudio (out);
        const auto peakDb = juce::Decibels::gainToDecibels (audio.getMagnitude (0, audio.getNumSamples()));
        MESSAGE (juce::String (preset.id).toStdString() << " peak " << peakDb << " dBFS");
        CHECK (peakDb > -24.0f);
        CHECK (peakDb < -3.0f);
    }
}

TEST_CASE ("every preset sounds the same each time a song is rendered")
{
    for (const auto& preset : instruments::presets())
    {
        if (juce::String (preset.id) == "sampler")
            continue; // silent until it has a file

        TempFolder temp;
        auto song = makeInstrumentSong (preset.id);
        const auto first = temp.dir.getChildFile ("first.wav"), second = temp.dir.getChildFile ("second.wav");
        REQUIRE (te::Renderer::renderToFile (song->getEdit(), first, false));
        REQUIRE (te::Renderer::renderToFile (song->getEdit(), second, false));

        const auto a = readAudio (first), b = readAudio (second);
        REQUIRE (a.getNumSamples() > 0);
        REQUIRE (a.getNumSamples() == b.getNumSamples());
        float difference = 0;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
                difference = std::max (difference, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));

        CHECK_MESSAGE (difference < 1.0e-4f, juce::String (preset.id).toStdString() << " differs by " << difference);
    }
}

TEST_CASE ("an instrument track makes sound where its notes are")
{
    TempFolder temp;
    auto song = makeInstrumentSong();
    const auto out = temp.dir.getChildFile ("synth.wav");
    REQUIRE (te::Renderer::renderToFile (song->getEdit(), out, false));

    double rate = 0;
    const auto audio = readAudio (out, &rate);
    REQUIRE (audio.getNumSamples() > (int) (1.2 * rate));

    const auto beforeNotes = audio.getMagnitude (0, (int) (0.9 * rate));
    const auto duringNotes = audio.getMagnitude ((int) (1.05 * rate), (int) (0.4 * rate));

    CHECK (beforeNotes < 1.0e-4f); // silence until the clip starts at 1 s
    CHECK (duringNotes > 0.05f);   // the chord is clearly audible
    CHECK (duringNotes < 1.0f);    // and not clipping
}

TEST_CASE ("saving a song with instruments adds nothing to the undo history")
{
    // Regression: each save/autosave left a nameless undo step (4OSC rewrote its modulation
    // matrix through the undo manager), so Ctrl+Z after an autosave did nothing visible.
    auto song = makeInstrumentSong();
    auto& um = song->getEdit().getUndoManager();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (500); // let Tracktion settle
    um.clearUndoHistory();

    for (int i = 0; i < 3; ++i)
    {
        juce::ignoreUnused (song->toJson());
        juce::MessageManager::getInstance()->runDispatchLoopUntil (400); // past Tracktion's 350 ms transaction timer
    }

    CHECK_FALSE (um.canUndo());
}

TEST_CASE ("a note removed while it sounds stops: MIDI clips stop notes an edit takes away during playback")
{
    te::test_utilities::EnginePlayer player (engine(), { .sampleRate = 44100.0, .blockSize = 512, .inputChannels = 0, .outputChannels = 2,
                                                         .inputNames = {}, .outputNames = {} });
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "keys"));

    // One long held note (as a take's last beat, still sounding when another take is chosen).
    auto clip = track->insertMIDIClip ("Held", { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (8.0) }, nullptr);
    REQUIRE (clip != nullptr);
    CHECK_FALSE (clip->canUseProxy()); // Label's setting for new MIDI clips
    clip->getSequence().addNote (60, {}, tracktion::BeatDuration::fromBeats (14.0), 110, 0, nullptr);

    auto& transport = edit.getTransport();
    transport.ensureContextAllocated();
    edit.dispatchPendingUpdatesSynchronously();

    const auto loudest = [&] (double seconds)
    {
        float peak = 0.0f;
        for (int i = 0; i < (int) (seconds * 20); ++i)
        {
            const auto out = player.process (2205);
            peak = juce::jmax (peak, out.getMagnitude (0, out.getNumSamples()));
            juce::MessageManager::getInstance()->runDispatchLoopUntil (2);
        }
        return peak;
    };

    transport.play (false);
    REQUIRE (waitFor ([&] { player.process (441); return transport.getCurrentPlaybackContext() != nullptr
                                                          && transport.getCurrentPlaybackContext()->getPosition().inSeconds() > 0.2; }));
    CHECK (loudest (0.5) > 0.01f); // it sounds

    // The note goes while it sounds (a deleted note, or another take chosen).
    clip->getSequence().removeAllNotes (nullptr);
    loudest (2.0);                  // the graph catches up, the release dies away
    CHECK (loudest (0.5) < 1.0e-4f); // silence: the note was stopped, not left droning
    transport.stop (false, false);
}

TEST_CASE ("a sustain pedal still down where a clip ends comes up there")
{
    // The note is let go inside the clip, so at its end only the pedal holds the sound.
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit(); // 120 BPM: two beats a second
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "organ"));

    const auto clipAt = [&] (double start, double end)
    {
        auto clip = track->insertMIDIClip ("Pedal", { tracktion::TimePosition::fromSeconds (start), tracktion::TimePosition::fromSeconds (end) }, nullptr);
        REQUIRE (clip != nullptr);
        clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (0.5), tracktion::BeatDuration::fromBeats (0.5), 110, 0, nullptr);
        return clip;
    };

    constexpr int sustain = 64;
    clipAt (0.0, 2.0)->getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (0.0), sustain, 127 << 7, nullptr);
    clipAt (6.0, 8.0); // no pedal of its own

    const auto out = temp.dir.getChildFile ("pedal.wav");
    REQUIRE (te::Renderer::renderToFile (edit, out, false));
    double rate = 0;
    const auto audio = readAudio (out, &rate);
    REQUIRE (audio.getNumSamples() >= (int) (7.9 * rate));
    const auto level = [&] (double from, double to) { return audio.getMagnitude ((int) (from * rate), (int) ((to - from) * rate)); };

    CHECK (level (1.0, 1.9) > 0.01f);    // the pedal holds it inside the clip
    CHECK (level (4.0, 5.9) < 1.0e-3f);  // and not after it
    CHECK (level (6.3, 6.45) > 0.01f);
    CHECK (level (7.5, 7.9) < 1.0e-3f);  // nor in the next clip
}

TEST_CASE ("stopping the song lifts a sustain pedal that is down")
{
    te::test_utilities::EnginePlayer player (engine(), { .sampleRate = 44100.0, .blockSize = 512, .inputChannels = 0, .outputChannels = 2,
                                                         .inputNames = {}, .outputNames = {} });
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "organ"));

    auto clip = track->insertMIDIClip ("Pedal", { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (30.0) }, nullptr);
    REQUIRE (clip != nullptr);
    clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (0.25), tracktion::BeatDuration::fromBeats (0.25), 110, 0, nullptr);
    clip->getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (0.0), 64, 127 << 7, nullptr);

    auto& transport = edit.getTransport();
    transport.ensureContextAllocated();
    edit.dispatchPendingUpdatesSynchronously();

    const auto loudest = [&] (double seconds)
    {
        float peak = 0.0f;
        for (int i = 0; i < (int) (seconds * 20); ++i)
        {
            const auto out = player.process (2205);
            peak = juce::jmax (peak, out.getMagnitude (0, out.getNumSamples()));
            juce::MessageManager::getInstance()->runDispatchLoopUntil (2);
        }
        return peak;
    };

    // The device the player brought in can stop the song a moment after it starts: play it again.
    REQUIRE (waitFor ([&] { if (! transport.isPlaying()) transport.play (false); player.process (4410); return transport.getCurrentPlaybackContext() != nullptr
                                                          && transport.getCurrentPlaybackContext()->getPosition().inSeconds() > 1.0; }, 30000));
    CHECK (loudest (0.5) > 0.01f); // the note was let go at a quarter of a second: the pedal holds it

    transport.stop (false, false);
    loudest (2.0);
    CHECK (loudest (0.5) < 1.0e-3f);
}

TEST_CASE ("another sound for a track: in the old one's place, with its clips and effects, undone in one step")
{
    auto song = makeInstrumentSong ("bass");
    auto& edit = song->getEdit();
    auto* track = te::getAudioTracks (edit)[0];
    track->setName ("Bass");
    auto effect = edit.getPluginCache().createNewPlugin (te::ReverbPlugin::xmlTypeName, {});
    instruments::appendUserPlugin (*track, effect);
    const auto before = instruments::userPlugins (*track)[0]->itemID;

    edit.getUndoManager().beginNewTransaction();
    instruments::replace (*track, instruments::create (edit, "drums"), "Drums");
    auto plugins = instruments::userPlugins (*track);
    REQUIRE (plugins.size() == 2);
    CHECK (dynamic_cast<DrumSampler*> (plugins[0]) != nullptr);
    CHECK (track->pluginList[0] == plugins[0]);
    CHECK (plugins[1] == effect.get());
    CHECK (track->getName() == "Drums");
    CHECK (track->getClips().size() == 1);

    edit.getUndoManager().undo();
    plugins = instruments::userPlugins (*track);
    REQUIRE (plugins.size() == 2);
    CHECK (plugins[0]->itemID == before);
    CHECK (track->getName() == "Bass");

    // The user's own name stays; a track left without an instrument gets one, before its effects.
    track->setName ("My Riff");
    instruments::userPlugins (*track)[0]->deleteFromParent();
    instruments::replace (*track, instruments::create (edit, "organ"), "Organ");
    CHECK (instruments::userPlugins (*track)[0]->isSynth());
    CHECK (instruments::userPlugins (*track)[1] == effect.get());
    CHECK (track->getName() == "My Riff");
}

TEST_CASE ("the sound library: every setting exists, and no two sounds are the same")
{
    auto song = Project::createUntitled (engine());
    juce::StringArray ids, states;
    for (const auto& preset : instruments::presets())
    {
        CHECK_FALSE (ids.contains (preset.id));
        ids.add (preset.id);
        auto plugin = instruments::create (song->getEdit(), preset.id);
        auto* synth = dynamic_cast<te::FourOscPlugin*> (plugin.get());
        if (synth == nullptr)
            continue;

        // A misspelt setting would sit in the state, doing nothing.
        static const juce::StringArray stateOnly { "enabled", "remapOnTempoChange", "chosusSpeed", "waveShape1", "waveShape2", "waveShape3", "waveShape4", "voices1", "voices2", "voices3", "voices4",
                                                   "filterType", "filterSlope", "voiceMode", "distortionOn", "reverbOn", "delayOn", "chorusOn", "delay" };
        auto state = synth->state.createCopy();
        state.removeProperty (te::IDs::id, nullptr);
        for (int i = 0; i < state.getNumProperties(); ++i)
        {
            const auto key = state.getPropertyName (i).toString();
            CHECK_MESSAGE ((key == "type" || stateOnly.contains (key) || synth->getAutomatableParameterByID (key) != nullptr), (juce::String (preset.id) + ": " + key).toStdString());
        }
        const auto xml = state.toXmlString();
        CHECK_FALSE (states.contains (xml));
        states.add (xml);
    }
}
