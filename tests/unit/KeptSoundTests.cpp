// Kept sound (engine/daw/KeptSound): a track with third-party plugins is rendered from the saved song
// while Label is idle, and plays that render where one of the plugins is missing.
#include "TestHelpers.h"
#include "daw/Exporter.h"
#include "daw/Freeze.h"
#include "daw/Instruments.h"
#include "daw/KeptSound.h"
#include "daw/PitchEdits.h"
#include "daw/PluginLibrary.h"
#include "daw/Project.h"

#include <tracktion_engine/testing/tracktion_EnginePlayer.h>

using namespace label;
using namespace label::test;

namespace
{
    juce::String idOf (PluginLibrary& library, const char* name)
    {
        const auto all = library.describeAll();
        for (const auto& p : *all.getArray())
            if (p["name"].toString() == name)
                return p["id"].toString();
        return {};
    }

    PluginLibrary& scanned()
    {
        static PluginLibrary library (engine());
        static bool ready = false;
        if (! ready)
        {
            bool done = false;
            library.scan (juce::FileSearchPath (LABEL_TEST_PLUGIN_DIR), {}, [&] (int, const auto&) { done = true; });
            REQUIRE (waitFor ([&] { return done; }, 60000));
            ready = true;
        }
        return library;
    }

    juce::AudioBuffer<float> mixOf (te::Edit& edit, const juce::File& out)
    {
        Exporter exporter;
        Exporter::Settings settings;
        settings.bitDepth = 32;
        bool done = false;
        exporter.start (edit, settings, out, [] (float) {}, [&] (juce::Result r, juce::File)
        {
            CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
            done = true;
        });
        REQUIRE (waitFor ([&] { return done; }, 60000));
        return readAudio (out);
    }

    /** The song with its test synth gone from this computer: another id, and a file that isn't there. */
    juce::var withoutSynth (const juce::var& song)
    {
        auto copy = juce::JSON::parse (juce::JSON::toString (song));
        auto* p = copy["tracks"][0]["plugins"][0].getDynamicObject();
        auto state = juce::parseXML (p->getProperty ("state").toString());
        REQUIRE (state != nullptr);
        for (const auto* id : { "uid", "uniqueId" })
            if (const auto now = state->getStringAttribute (id).getHexValue32(); now != 0)
                state->setAttribute (id, juce::String::toHexString (now ^ 0x5a5a5a5a));
        p->setProperty ("state", state->toString (juce::XmlElement::TextFormat().singleLine()).replace (".vst3", "-gone.vst3").replace ("Label Test Synth", "Gone Synth"));
        p->setProperty ("name", "Gone Synth");
        return copy;
    }

    /** A saved song: the test synth playing a note from 0.5 s, its fader at -6 dB. */
    struct SynthSong
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        keptsound::Keeper keeper { engine() };

        SynthSong()
        {
            auto& edit = song->getEdit();
            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            track->setName ("Lead");
            instruments::setKind (*track, "instrument");
            juce::String error;
            auto synth = scanned().create (edit, idOf (scanned(), "Label Test Synth"), error);
            REQUIRE_MESSAGE (synth != nullptr, error);
            instruments::appendUserPlugin (*track, synth);
            auto clip = track->insertMIDIClip ({ tracktion::TimePosition::fromSeconds (0.5), tracktion::TimePosition::fromSeconds (1.5) }, nullptr);
            clip->getSequence().addNote (69, tracktion::BeatPosition(), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            track->getVolumePlugin()->setVolumeDb (-6.0f);
            REQUIRE (song->saveAs (temp.dir.getChildFile ("Song.label")).wasOk());
        }

        juce::var saved() const    { return juce::JSON::parse (song->getBundle().getChildFile ("project.json")); }

        void keep (const juce::var& json)
        {
            keeper.start (song->getBundle(), json, 48000.0);
            REQUIRE (waitFor ([&] { return ! keeper.isBusy(); }, 60000));
        }

        juce::Array<juce::File> files() const
        {
            return keptsound::folderIn (song->getBundle()).findChildFiles (juce::File::findFiles, false, "*.wav");
        }

        /** The song opened where its synth is missing. */
        std::unique_ptr<Project> openWithoutSynth (juce::StringArray& warnings, const juce::var& json)
        {
            const auto gone = withoutSynth (json);
            // The render was made under the real plugin's name: say it is this one's, as it would be
            // had the plugin gone after it.
            auto index = keptsound::folderIn (song->getBundle()).getChildFile ("kept.json");
            const auto before = keptsound::fingerprint (json, json["tracks"][0]), now = keptsound::fingerprint (gone, gone["tracks"][0]);
            index.replaceWithText (index.loadFileAsString().replace (before, now));
            juce::String error;
            auto opened = Project::open (engine(), song->getBundle(), error, warnings, &gone);
            REQUIRE_MESSAGE (opened != nullptr, error);
            return opened;
        }
    };
}

TEST_CASE ("kept sound: a track whose plugin is gone plays as it did")
{
    SynthSong s;
    const auto live = mixOf (s.song->getEdit(), s.temp.dir.getChildFile ("live.wav"));
    s.keep (s.saved());
    REQUIRE (s.files().size() == 1);

    juce::StringArray warnings;
    auto opened = s.openWithoutSynth (warnings, s.saved());
    auto* track = te::getAudioTracks (opened->getEdit())[0];
    CHECK (keptsound::isStandingIn (*track));
    CHECK (warnings.joinIntoString ("\n") == "Gone Synth isn't available, so Lead plays the sound kept from when it was.");

    const auto stood = mixOf (opened->getEdit(), s.temp.dir.getChildFile ("stood.wav"));
    REQUIRE (live.getMagnitude (0, live.getNumSamples()) > 0.05f);
    float largest = 0;
    for (int i = 0; i < std::max (live.getNumSamples(), stood.getNumSamples()); ++i)
        largest = std::max (largest, std::abs ((i < live.getNumSamples() ? live.getSample (0, i) : 0.0f) - (i < stood.getNumSamples() ? stood.getSample (0, i) : 0.0f)));
    MESSAGE ("largest difference " << largest);
    CHECK (largest < 0.0004f); // -68 dB, its fader still at -6 dB

    // Saved as the live track it stands in for, and nothing to save.
    CHECK (opened->toJson()["tracks"][0]["freeze"].isVoid());
    CHECK (freeze::lockedMessage (*track).contains ("a plugin is missing"));

    // Unfrozen, it is live again.
    freeze::unfreeze (*track, nullptr);
    CHECK_FALSE (keptsound::isStandingIn (*track));
    CHECK_FALSE (freeze::isFrozen (*track));
}

TEST_CASE ("kept sound: made once per change, and never without its plugin")
{
    SynthSong s;
    s.keep (s.saved());
    REQUIRE (s.files().size() == 1);
    const auto first = s.files()[0];

    // Nothing that shapes its sound changed: the same file stays.
    auto* track = te::getAudioTracks (s.song->getEdit())[0];
    track->getVolumePlugin()->setVolumeDb (-3.0f);
    track->setName ("Lead 2");
    REQUIRE (s.song->save().wasOk());
    s.keep (s.saved());
    REQUIRE (s.files().size() == 1);
    CHECK (s.files()[0] == first);

    // On a computer without the synth, a changed track isn't rendered: that would keep silence.
    auto changed = withoutSynth (s.saved());
    changed["tracks"][0].getDynamicObject()->setProperty ("trimDb", 3.0);
    s.keep (changed);
    REQUIRE (s.files().size() == 1);
    CHECK (s.files()[0] == first);

    // ... and it plays the last one, saying that it was changed since.
    juce::StringArray warnings;
    juce::String error;
    auto opened = Project::open (engine(), s.song->getBundle(), error, warnings, &changed);
    REQUIRE (opened != nullptr);
    CHECK (keptsound::isStandingIn (*te::getAudioTracks (opened->getEdit())[0]));
    CHECK (warnings.joinIntoString ("\n").contains ("The track was changed after that."));
    opened.reset();

    // Changed with the synth there: a new file takes its place.
    auto* clip = dynamic_cast<te::MidiClip*> (track->getClips()[0]);
    clip->getSequence().addNote (72, tracktion::BeatPosition::fromBeats (1.0), tracktion::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
    REQUIRE (s.song->save().wasOk());
    s.keep (s.saved());
    REQUIRE (s.files().size() == 1);
    CHECK (s.files()[0] != first);

    // The track deleted: its file goes.
    s.song->getEdit().deleteTrack (track);
    REQUIRE (s.song->save().wasOk());
    s.keep (s.saved());
    CHECK (s.files().isEmpty());
}

TEST_CASE ("kept sound: the open song goes on playing while it is made, and stopping leaves nothing half made")
{
    SynthSong s;
    auto& edit = s.song->getEdit();
    const auto before = juce::JSON::toString (s.song->toJson());
    auto& transport = edit.getTransport();
    transport.ensureContextAllocated();
    const auto* context = transport.getCurrentPlaybackContext();
    REQUIRE (context != nullptr);
    transport.play (false);
    REQUIRE (transport.isPlaying());

    s.keeper.start (s.song->getBundle(), s.saved(), 48000.0);
    REQUIRE (s.keeper.isBusy());
    bool played = true, same = true;
    REQUIRE (waitFor ([&]
    {
        played = played && transport.isPlaying();
        same = same && transport.getCurrentPlaybackContext() == context;
        return ! s.keeper.isBusy();
    }, 60000));
    CHECK (played);
    CHECK (same);
    CHECK (s.files().size() == 1);
    transport.stop (false, false);
    CHECK (juce::JSON::toString (s.song->toJson()) == before);

    REQUIRE (keptsound::folderIn (s.song->getBundle()).deleteRecursively());
    s.keeper.start (s.song->getBundle(), s.saved(), 48000.0);
    s.keeper.stop();
    CHECK_FALSE (s.keeper.isBusy());
    CHECK (s.files().isEmpty());
}

TEST_CASE ("kept sound: a recording with pitch edits is kept as corrected, not as recorded")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    juce::String error;
    auto effect = scanned().create (edit, idOf (scanned(), "Label Test Gain"), error);
    REQUIRE_MESSAGE (effect != nullptr, error);
    instruments::appendUserPlugin (*track, effect);
    REQUIRE (song->saveAs (temp.dir.getChildFile ("Song.label")).wasOk());
    const auto bundle = song->getBundle();
    auto clip = track->insertWaveClip ("Sung", writeSine (song->getAudioFolder().getChildFile ("sung.wav"), 2.0, 220.0, 0.3f),
                                       { { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (2.0) } }, false);
    REQUIRE (clip != nullptr);
    pitchedits::setEdits (*clip, { { 0.0, 2.0, 12.0 } }, nullptr); // an octave up
    REQUIRE (song->save().wasOk());

    keptsound::Keeper keeper { engine() };
    const auto kept = [&]
    {
        keeper.start (bundle, juce::JSON::parse (bundle.getChildFile ("project.json")), 48000.0);
        REQUIRE (waitFor ([&] { return ! keeper.isBusy(); }, 60000));
        return keptsound::folderIn (bundle).findChildFiles (juce::File::findFiles, false, "*.wav");
    };
    CHECK (kept().isEmpty()); // its corrected copy isn't made yet

    const auto needed = pitchedits::sync (*clip, bundle);
    REQUIRE (pitchedits::renderTo (pitchedits::originalOf (*clip), pitchedits::editsOf (*clip), needed, engine().getAudioFileFormatManager().readFormatManager));
    const auto files = kept();
    REQUIRE (files.size() == 1);

    // One second from its middle: 440 cycles, not the 220 that were recorded.
    const auto audio = readAudio (files[0]);
    REQUIRE (audio.getNumSamples() > 72000);
    int cycles = 0;
    for (int i = 24000; i < 72000; ++i)
        cycles += audio.getSample (0, i - 1) < 0.0f && audio.getSample (0, i) >= 0.0f ? 1 : 0;
    CHECK (std::abs (cycles - 440) <= 4);
}

TEST_CASE ("kept sound: goes with the song in Save As, and which tracks get one")
{
    SynthSong s;
    s.keep (s.saved());
    REQUIRE (s.song->saveAs (s.temp.dir.getChildFile ("Copy.label")).wasOk());
    CHECK (s.files().size() == 1);
    CHECK (keptsound::find (s.song->getBundle(), s.saved(), s.saved()["tracks"][0]).has_value());

    const auto track = [&] { return juce::JSON::parse (juce::JSON::toString (s.saved()["tracks"][0])); };
    CHECK (keptsound::isWanted (track()));

    auto keyed = track();
    keyed["plugins"][0].getDynamicObject()->setProperty ("key", 1);
    CHECK_FALSE (keptsound::isWanted (keyed));

    auto off = track();
    off["plugins"][0].getDynamicObject()->setProperty ("enabled", false);
    CHECK_FALSE (keptsound::isWanted (off));

    auto builtIn = track();
    builtIn["plugins"][0].getDynamicObject()->setProperty ("type", "4osc");
    CHECK_FALSE (keptsound::isWanted (builtIn));

    auto empty = track();
    empty.getDynamicObject()->setProperty ("clips", juce::Array<juce::var>());
    CHECK_FALSE (keptsound::isWanted (empty));

    // An index that names a file elsewhere is not followed.
    auto index = keptsound::folderIn (s.song->getBundle()).getChildFile ("kept.json");
    index.replaceWithText (index.loadFileAsString().replace (s.files()[0].getFileName(), "../project.json"));
    CHECK_FALSE (keptsound::find (s.song->getBundle(), s.saved(), s.saved()["tracks"][0]).has_value());
}

TEST_CASE ("kept sound: two renders are the same if they are as loud throughout")
{
    TempFolder temp;
    const auto write = [&] (const char* name, double seconds, auto sample)
    {
        const auto file = temp.dir.getChildFile (name);
        juce::AudioBuffer<float> audio (2, (int) (seconds * 48000.0));
        for (int i = 0; i < audio.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                audio.setSample (ch, i, (float) sample (i / 48000.0));
        juce::WavAudioFormat wav;
        auto stream = file.createOutputStream();
        REQUIRE (stream != nullptr);
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.release(), 48000.0, 2, 32, {}, 0));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
        writer.reset();
        return file;
    };
    const auto tone = [] (double level, double phase) { return [=] (double t) { return level * std::sin (t * 2764.6 + phase); }; };

    const std::atomic<bool> go { false }, cancelled { true };
    const auto a = write ("a.wav", 10.0, tone (0.3, 0.0));
    CHECK (keptsound::soundTheSame (a, write ("phase.wav", 10.0, tone (0.3, 1.9)), go)); // waves may start anywhere
    CHECK_FALSE (keptsound::soundTheSame (a, write ("louder.wav", 10.0, tone (0.36, 0.0)), go));
    CHECK_FALSE (keptsound::soundTheSame (a, write ("shorter.wav", 9.0, tone (0.3, 0.0)), go));
    // As loud on the whole, but not at the same moments.
    CHECK_FALSE (keptsound::soundTheSame (write ("first.wav", 12.0, [] (double t) { return t < 6.0 ? 0.3 * std::sin (t * 2764.6) : 0.0; }),
                                          write ("then.wav", 12.0, [] (double t) { return t < 6.0 ? 0.0 : 0.3 * std::sin (t * 2764.6); }), go));
    CHECK_FALSE (keptsound::soundTheSame (a, a, cancelled));
    CHECK_FALSE (keptsound::soundTheSame (a, temp.dir.getChildFile ("none.wav"), go));
}

TEST_CASE ("kept sound: a heavy track rests on it and wakes, saved as the live track throughout")
{
    SynthSong s;
    const auto live = mixOf (s.song->getEdit(), s.temp.dir.getChildFile ("live.wav"));
    const auto kept = [&] { return keptsound::find (s.song->getBundle(), s.saved(), s.saved()["tracks"][0]); };

    s.keep (s.saved());
    REQUIRE (kept().has_value());
    CHECK_FALSE (kept()->steady); // nobody has compared it

    s.keeper.start (s.song->getBundle(), s.saved(), 48000.0, { 0 });
    REQUIRE (waitFor ([&] { return ! s.keeper.isBusy(); }, 60000));
    REQUIRE (kept().has_value());
    CHECK (kept()->steady);
    CHECK (s.files().size() == 1); // the second render is gone

    // Known now: nothing more to render.
    s.keeper.start (s.song->getBundle(), s.saved(), 48000.0, { 0 });
    CHECK_FALSE (s.keeper.isBusy());

    auto* track = te::getAudioTracks (s.song->getEdit())[0];
    const auto before = juce::JSON::toString (s.song->toJson());
    const auto steps = s.song->getEdit().getUndoManager().getUndoDescriptions().size();
    keptsound::rest (*track, *kept());
    CHECK (s.song->getEdit().getUndoManager().getUndoDescriptions().size() == steps);
    CHECK (keptsound::isResting (*track));
    CHECK (juce::JSON::toString (s.song->toJson()) == before);
    CHECK_FALSE (s.song->hasUnsavedChanges());

    const auto rested = mixOf (s.song->getEdit(), s.temp.dir.getChildFile ("rested.wav"));
    REQUIRE (rested.getNumSamples() == live.getNumSamples());
    float largest = 0;
    for (int i = 0; i < live.getNumSamples(); ++i)
        largest = std::max (largest, std::abs (live.getSample (0, i) - rested.getSample (0, i)));
    CHECK (largest < 0.0004f);

    keptsound::wake (*track);
    CHECK_FALSE (keptsound::isResting (*track));
    CHECK_FALSE (freeze::isFrozen (*track));
    for (auto* plugin : track->pluginList)
        CHECK_FALSE (freeze::isFrozen (*plugin));
    CHECK (juce::JSON::toString (s.song->toJson()) == before);

    // One the user froze isn't woken by it.
    freeze::freeze (*track, kept()->file, kept()->start, nullptr);
    keptsound::wake (*track);
    CHECK (freeze::isFrozen (*track));
}

namespace
{
    juce::File writeTone (const juce::File& file, double seconds, double from, double to)
    {
        juce::AudioBuffer<float> audio (2, (int) (seconds * 44100.0));
        audio.clear();
        for (int i = (int) (from * 44100.0); i < (int) (to * 44100.0); ++i)
            for (int ch = 0; ch < 2; ++ch)
                audio.setSample (ch, i, 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 441.0 * i / 44100.0));

        juce::WavAudioFormat wav;
        auto stream = file.createOutputStream();
        REQUIRE (stream != nullptr);
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.release(), 44100.0, 2, 32, {}, 0));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
        return file;
    }
}

TEST_CASE ("kept sound: where it is silent, and where it isn't")
{
    TempFolder temp;
    const keptsound::Kept kept { writeTone (temp.dir.getChildFile ("kept.wav"), 4.0, 1.0, 2.0), 10.0 }; // sounds from 11 to 12 s
    CHECK (keptsound::isSilent (kept, 10.0, 10.9));
    CHECK_FALSE (keptsound::isSilent (kept, 10.5, 11.1));
    CHECK_FALSE (keptsound::isSilent (kept, 11.9, 12.5));
    CHECK (keptsound::isSilent (kept, 12.1, 13.0));
    CHECK (keptsound::isSilent (kept, 2.0, 3.0));       // before it starts
    CHECK (keptsound::isSilent (kept, 13.5, 20.0));     // and after it ends
    CHECK_FALSE (keptsound::isSilent ({ temp.dir.getChildFile ("none.wav"), 0.0 }, 0.0, 1.0));
}

TEST_CASE ("kept sound: a track going to rest and waking while the song plays doesn't move the others")
{
    TempFolder temp;
    te::test_utilities::EnginePlayer player (engine(), { .sampleRate = 44100.0, .blockSize = 512, .inputChannels = 0, .outputChannels = 2,
                                                         .inputNames = {}, .outputNames = {} });
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();

    // A steady tone, and a silent track whose plugin holds its sound back.
    auto tone = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (tone->insertWaveClip ("Tone", writeTone (temp.dir.getChildFile ("tone.wav"), 30.0, 0.0, 30.0),
                                   { { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (30.0) } }, false) != nullptr);
    auto heavy = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    juce::String error;
    auto plugin = scanned().create (edit, idOf (scanned(), "Label Test Delay"), error);
    REQUIRE_MESSAGE (plugin != nullptr, error);
    instruments::appendUserPlugin (*heavy, plugin);
    const auto silent = writeTone (temp.dir.getChildFile ("silent.wav"), 30.0, 0.0, 0.0);
    heavy->insertWaveClip ("Silent", silent, { { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (30.0) } }, false);

    auto& transport = edit.getTransport();
    transport.ensureContextAllocated();
    edit.dispatchPendingUpdatesSynchronously();

    std::vector<float> heard;
    const auto play = [&] (double seconds)
    {
        for (int i = 0; i < (int) (seconds * 44100.0 / 512.0); ++i)
        {
            const auto out = player.process (512);
            for (int n = 0; n < out.getNumSamples(); ++n)
                heard.push_back (out.getSample (0, n));
            juce::MessageManager::getInstance()->runDispatchLoopUntil (2);
        }
    };
    // A sine is known from its last two samples: how far it is from that where it breaks.
    const auto worstBreak = [&]
    {
        const auto k = 2.0 * std::cos (juce::MathConstants<double>::twoPi * 441.0 / 44100.0);
        double worst = 0;
        for (size_t i = 2; i < heard.size(); ++i)
            worst = std::max (worst, std::abs (heard[i] - (k * heard[i - 1] - heard[i - 2])));
        return worst;
    };

    // The device the player brought in can stop the song a moment after it starts: play it again.
    REQUIRE (waitFor ([&] { if (! transport.isPlaying()) transport.play (false); player.process (512); return transport.getCurrentPlaybackContext() != nullptr
                                                          && transport.getCurrentPlaybackContext()->getPosition().inSeconds() > 0.5; }, 30000));
    play (0.5);
    REQUIRE (*std::max_element (heard.begin(), heard.end()) > 0.1f);
    CHECK (worstBreak() < 0.001);
    REQUIRE (plugin->getLatencySeconds() > 0.0);

    keptsound::rest (*heavy, { silent, 0.0 });
    play (1.0);
    CHECK (keptsound::isResting (*heavy));
    CHECK (worstBreak() < 0.001);

    heard.clear();
    keptsound::wake (*heavy);
    play (1.0);
    CHECK (worstBreak() < 0.001);
    transport.stop (false, false);
}
