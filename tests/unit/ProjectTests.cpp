#include "TestHelpers.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/Templates.h"
#include "daw/Takes.h"
#include "daw/Automation.h"
#include "daw/Exporter.h"
#include "daw/ClipEdits.h"
#include "daw/ClipTempo.h"

#include <thread>

using namespace label;
using namespace label::test;

TEST_CASE ("a new song starts untitled in the app's data folder")
{
    auto song = Project::createUntitled (engine());
    CHECK (song->isUntitled());
    CHECK (song->getName() == "Untitled");
    CHECK (song->getBundle().isAChildOf (Project::untitledFolder()));
    CHECK (song->getAudioFolder().isDirectory());
    CHECK (song->getCacheFolder().isDirectory());
    CHECK (song->save().failed()); // untitled: needs Save As
}

TEST_CASE ("importing copies audio into the song and leaves the original alone")
{
    TempFolder temp;
    const auto original = writeSine (temp.dir.getChildFile ("Kick.wav"), 1.0);
    auto song = Project::createUntitled (engine());

    juce::StringArray errors;
    const auto clips = song->importAudio ({ original }, nullptr, tracktion::TimePosition::fromSeconds (2.0), errors);

    REQUIRE (clips.size() == 1);
    CHECK (errors.isEmpty());
    CHECK (original.existsAsFile());
    CHECK (song->getAudioFolder().getChildFile ("Kick.wav").existsAsFile());
    CHECK (clips[0]->getSourceFileReference().getFile() == song->getAudioFolder().getChildFile ("Kick.wav"));
    CHECK (clips[0]->getPosition().getStart().inSeconds() == doctest::Approx (2.0));
    CHECK (clips[0]->getPosition().getLength().inSeconds() == doctest::Approx (1.0));

    auto tracks = te::getAudioTracks (song->getEdit());
    REQUIRE (tracks.size() == 1);
    CHECK (tracks[0]->getName() == "Kick");

    SUBCASE ("importing the same name twice doesn't overwrite")
    {
        song->importAudio ({ original }, nullptr, {}, errors);
        CHECK (song->getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == 2);
    }
}

TEST_CASE ("files that aren't audio are rejected with a message")
{
    TempFolder temp;
    const auto notAudio = temp.dir.getChildFile ("notes.wav");
    notAudio.replaceWithText ("definitely not a wave file");

    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    const auto clips = song->importAudio ({ notAudio }, nullptr, {}, errors);

    CHECK (clips.isEmpty());
    REQUIRE (errors.size() == 1);
    CHECK (errors[0].contains ("notes.wav"));
    CHECK (te::getAudioTracks (song->getEdit()).isEmpty());
}

TEST_CASE ("Save As moves an untitled song to the chosen folder")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    const auto untitledBundle = song->getBundle();
    juce::StringArray errors;
    song->importAudio ({ writeSine (temp.dir.getChildFile ("Pad.wav"), 1.0) }, nullptr, {}, errors);

    const auto target = temp.dir.getChildFile ("My Song");
    REQUIRE (song->saveAs (target).wasOk());

    const auto bundle = temp.dir.getChildFile ("My Song.label");
    CHECK (song->getBundle() == bundle);
    CHECK_FALSE (song->isUntitled());
    CHECK (song->getName() == "My Song");
    CHECK (bundle.getChildFile ("project.json").existsAsFile());
    CHECK (bundle.getChildFile ("audio/Pad.wav").existsAsFile());
    CHECK_FALSE (untitledBundle.exists()); // nothing left behind
    CHECK_FALSE (song->hasUnsavedChanges());

    SUBCASE ("clips now point into the new bundle")
    {
        auto* clip = te::getAudioTracks (song->getEdit())[0]->getClips()[0];
        auto* wave = dynamic_cast<te::WaveAudioClip*> (clip);
        REQUIRE (wave != nullptr);
        CHECK (wave->getSourceFileReference().getFile() == bundle.getChildFile ("audio/Pad.wav"));
    }

    SUBCASE ("edits mark it unsaved; Save clears that")
    {
        song->getEdit().tempoSequence.getTempo (0)->setBpm (140.0);
        CHECK (song->hasUnsavedChanges());
        CHECK (song->save().wasOk());
        CHECK_FALSE (song->hasUnsavedChanges());
    }

    SUBCASE ("reopening gives the same song")
    {
        juce::String error;
        juce::StringArray warnings;
        auto reopened = Project::open (engine(), bundle, error, warnings);
        REQUIRE (reopened != nullptr);
        CHECK (juce::JSON::toString (reopened->toJson()) == juce::JSON::toString (song->toJson()));
        CHECK_FALSE (reopened->hasUnsavedChanges());
    }

    SUBCASE ("undo brings back a clip from before Save As with its audio, and redo works")
    {
        auto second = Project::createUntitled (engine());
        second->importAudio ({ temp.dir.getChildFile ("Pad.wav") }, nullptr, {}, errors);
        auto& edit = second->getEdit();
        auto& um = edit.getUndoManager();
        um.beginNewTransaction();
        te::getAudioTracks (edit)[0]->getClips()[0]->removeFromParent();
        REQUIRE (second->saveAs (temp.dir.getChildFile ("Second")).wasOk());

        REQUIRE (um.undo());
        second->followSaveAs();
        const auto clips = te::getAudioTracks (edit)[0]->getClips();
        REQUIRE (clips.size() == 1);
        CHECK (dynamic_cast<te::WaveAudioClip*> (clips[0])->getSourceFileReference().getFile() == temp.dir.getChildFile ("Second.label/audio/Pad.wav"));
        CHECK (um.redo());
        CHECK (te::getAudioTracks (edit)[0]->getClips().isEmpty());
    }

    SUBCASE ("Save As won't overwrite an existing song")
    {
        auto other = Project::createUntitled (engine());
        CHECK (other->saveAs (target).failed());
    }
}

TEST_CASE ("opening something that isn't a song fails clearly")
{
    TempFolder temp;
    juce::String error;
    juce::StringArray warnings;

    CHECK (Project::open (engine(), temp.dir, error, warnings) == nullptr);
    CHECK (error.contains ("project.json"));

    temp.dir.getChildFile ("project.json").replaceWithText ("{ not json");
    CHECK (Project::open (engine(), temp.dir, error, warnings) == nullptr);
    CHECK (error.contains ("damaged"));
}

TEST_CASE ("audio from another song is copied in when adopted (paste across songs)")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto track = song->getEdit().insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (song->getEdit()), nullptr);
    const auto outside = writeSine (temp.dir.getChildFile ("Elsewhere.wav"), 0.5);
    auto clip = track->insertWaveClip ("Elsewhere", outside, { { {}, tracktion::TimePosition::fromSeconds (0.5) }, {} }, false);
    REQUIRE (clip != nullptr);

    song->adoptClipAudio (*clip);

    CHECK (clip->getSourceFileReference().getFile() == song->getAudioFolder().getChildFile ("Elsewhere.wav"));
    CHECK (song->getAudioFolder().getChildFile ("Elsewhere.wav").existsAsFile());
}

TEST_CASE ("importing copies on a worker thread and places the clips afterwards")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    const auto tone = writeSine (temp.dir.getChildFile ("Long tone.wav"), 3.0);
    const auto text = temp.dir.getChildFile ("notes.wav");
    text.replaceWithText ("not audio");

    // The slow half off the message thread, as Session does it.
    std::vector<Project::PreparedImport> prepared;
    auto& formats = engine().getAudioFileFormatManager().readFormatManager;
    std::thread worker ([&] { prepared = Project::prepareImport ({ tone, text }, song->getAudioFolder(), song->getBundle(), formats); });
    worker.join();

    REQUIRE (prepared.size() == 2);
    CHECK (prepared[0].error.isEmpty());
    CHECK (prepared[0].source.isAChildOf (song->getAudioFolder()));
    CHECK (prepared[0].source.getSize() == tone.getSize());
    CHECK (prepared[0].seconds == doctest::Approx (3.0).epsilon (0.001));
    CHECK (prepared[1].error.contains ("notes.wav"));
    CHECK_FALSE (song->getAudioFolder().getChildFile ("notes.wav").exists()); // not copied

    // Nothing is in the song until it's placed.
    CHECK (te::getAudioTracks (song->getEdit()).isEmpty());

    juce::StringArray errors;
    const auto clips = song->placeImport (prepared, nullptr, tracktion::TimePosition::fromSeconds (1.0), errors);
    REQUIRE (clips.size() == 1);
    CHECK (errors.size() == 1);
    CHECK (clips[0]->getPosition().getStart().inSeconds() == doctest::Approx (1.0));
    CHECK (clips[0]->getPosition().getLength().inSeconds() == doctest::Approx (3.0).epsilon (0.001));
    CHECK (clips[0]->getTrack()->getName() == "Long tone");
}

TEST_CASE ("loops: a tempo only in the name plays as recorded, ACID loop data follows the tempo, and neither is silent")
{
    // Tracktion treats such files as loops to stretch to the song's tempo, and asked for a
    // stretcher Label didn't ship: they played nothing (the owner's "Kick 120bpm.wav" and
    // loop-library WAVs). A file whose loop data says its tempo now follows the song's tempo
    // (daw/ClipTempo); a tempo only in the name plays as recorded.
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    song->getEdit().tempoSequence.getTempo (0)->setBpm (100.0); // a stretch would change the length

    const auto named = writeSine (temp.dir.getChildFile ("Kick 120bpm.wav"), 4.0);

    // A WAV with an ACID chunk: an 8-beat loop at 120 BPM.
    const auto acid = temp.dir.getChildFile ("drum_loop.wav");
    {
        juce::AudioBuffer<float> buffer (2, 4 * 48000);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                buffer.setSample (ch, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / 48000.0));

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (acid.createOutputStream().release());
        const std::unordered_map<juce::String, juce::String> loop { { juce::WavAudioFormat::acidBeats, "8" }, { juce::WavAudioFormat::acidTempo, "120" },
                                                                     { juce::WavAudioFormat::acidNumerator, "4" }, { juce::WavAudioFormat::acidDenominator, "4" },
                                                                     { juce::WavAudioFormat::acidOneShot, "0" }, { juce::WavAudioFormat::acidStretch, "1" } };
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (16)
                                                       .withMetadataValues (loop));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }

    juce::StringArray errors;
    const auto clips = song->importAudio ({ named, acid }, nullptr, tracktion::TimePosition(), errors);
    REQUIRE (clips.size() == 2);

    for (auto* clip : clips)
    {
        auto* wave = dynamic_cast<te::WaveAudioClip*> (clip);
        REQUIRE (wave != nullptr);
        INFO (wave->getName());
        const auto loop = wave->getName() == "drum_loop";
        CHECK (wave->getAutoTempo() == loop);
        // The loop: 8 beats at 120 BPM, played at the song's 100.
        CHECK (wave->getPosition().getLength().inSeconds() == doctest::Approx (loop ? 4.8 : 4.0));
        if (loop)
            CHECK (cliptempo::bpmOf (*wave) == doctest::Approx (120.0));
    }

    // Saved and opened again (the load path inserts the clips anew): the same.
    const auto saved = song->toJson();
    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &saved);
    REQUIRE (reopened != nullptr);

    for (auto* track : te::getAudioTracks (reopened->getEdit()))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                CHECK (wave->getAutoTempo() == (wave->getName() == "drum_loop"));

    // And they sound: each exported on its own (the other muted) plays at the tone's level (the
    // loop once its stretched copy is made).
    REQUIRE (waitFor ([&] { return clipedits::playbackCopiesReady (reopened->getEdit()); }, 30000));
    const auto tracks = te::getAudioTracks (reopened->getEdit());
    REQUIRE (tracks.size() == 2);

    for (int playing = 0; playing < 2; ++playing)
    {
        for (int t = 0; t < 2; ++t)
            tracks[t]->setMute (t != playing);

        INFO (tracks[playing]->getName());
        Exporter exporter;
        Exporter::Settings s;
        s.bitDepth = 32;
        s.range = juce::Range<double> (0.5, 3.5);
        bool done = false;
        juce::File written;
        exporter.start (reopened->getEdit(), s, temp.dir.getChildFile ("loop " + juce::String (playing) + ".wav"), [] (float) {},
                        [&] (juce::Result r, juce::File f) { CHECK_MESSAGE (r.wasOk(), r.getErrorMessage()); written = f; done = true; });
        REQUIRE (waitFor ([&] { return done; }, 30000));
        const auto audio = readAudio (written);
        CHECK (audio.getMagnitude (0, audio.getNumSamples()) == doctest::Approx (0.5).epsilon (0.1));
    }
}

TEST_CASE ("a song saved as a template starts new untitled songs, audio included, and is never written to")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    song->importAudio ({ writeSine (temp.dir.getChildFile ("Pad.wav"), 1.0) }, nullptr, {}, errors);
    te::getAudioTracks (song->getEdit())[0]->setName ("Pad track");
    const auto songBundle = song->getBundle();

    // Saving as a template leaves the song where it was.
    const auto templateBundle = temp.dir.getChildFile ("Templates").getChildFile ("My Start");
    REQUIRE (templateBundle.getParentDirectory().createDirectory());
    REQUIRE (song->saveAsTemplate (templateBundle).wasOk());
    const auto written = templateBundle.withFileExtension ("label");
    CHECK (written.getChildFile ("project.json").existsAsFile());
    CHECK (written.getChildFile ("audio/Pad.wav").existsAsFile());
    CHECK (song->getBundle() == songBundle);
    CHECK (song->isUntitled());
    CHECK (song->saveAsTemplate (templateBundle).failed()); // the name is taken

    // A song from it: untitled, its own copy of the audio, the template's tracks.
    juce::String error;
    juce::StringArray warnings;
    auto fresh = Project::createFromTemplate (engine(), written, error, warnings);
    REQUIRE_MESSAGE (fresh != nullptr, error);
    CHECK (warnings.isEmpty());
    CHECK (fresh->isUntitled());
    CHECK (fresh->getBundle() != written);
    CHECK (fresh->getBundle().getChildFile ("audio/Pad.wav").existsAsFile());
    auto tracks = te::getAudioTracks (fresh->getEdit());
    REQUIRE (tracks.size() == 1);
    CHECK (tracks[0]->getName() == "Pad track");
    auto* wave = dynamic_cast<te::WaveAudioClip*> (tracks[0]->getClips()[0]);
    REQUIRE (wave != nullptr);
    CHECK (wave->getSourceFileReference().getFile().isAChildOf (fresh->getBundle()));

    // Saving the new song doesn't touch the template.
    const auto templateJson = written.getChildFile ("project.json").loadFileAsString();
    fresh->getEdit().tempoSequence.getTempo (0)->setBpm (90.0);
    REQUIRE (fresh->saveAs (temp.dir.getChildFile ("From template")).wasOk());
    CHECK (written.getChildFile ("project.json").loadFileAsString() == templateJson);

    // A missing template is an error, not a crash.
    CHECK (Project::createFromTemplate (engine(), temp.dir.getChildFile ("Nope.label"), error, warnings) == nullptr);
    CHECK (error.isNotEmpty());
    fresh.reset();
}

TEST_CASE ("replacing a template writes the new one aside first: a failed save keeps the old one")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    const auto target = temp.dir.getChildFile ("Templates").getChildFile ("Mine.label");
    REQUIRE (target.getParentDirectory().createDirectory());
    const auto save = [&] (const juce::File& f) { return song->saveAsTemplate (f); };
    const auto jsonOf = [&] { return target.getChildFile ("project.json").loadFileAsString(); };

    REQUIRE (templates::replaceBundle (target, save).wasOk());
    const auto first = jsonOf();
    CHECK (first.isNotEmpty());

    // A save that fails partway (a full disk): the old template is still there, unchanged.
    const auto failing = [] (const juce::File& f) {
        f.getChildFile ("half").create();
        return juce::Result::fail ("disk full");
    };
    CHECK (templates::replaceBundle (target, failing).getErrorMessage() == "disk full");
    CHECK (jsonOf() == first);
    CHECK (! target.getChildFile ("half").exists());

    // A save that works replaces it, and leaves nothing staged behind.
    song->getEdit().tempoSequence.getTempo (0)->setBpm (91.0);
    REQUIRE (templates::replaceBundle (target, save).wasOk());
    CHECK (jsonOf() != first);
    CHECK (jsonOf().contains ("91"));
    CHECK (! target.getParentDirectory().getChildFile (".saving").exists());
    CHECK (target.getParentDirectory().findChildFiles (juce::File::findFilesAndDirectories, false).size() == 1);

    // Label cut off mid-swap (the old one moved aside, the new one not yet in): the next save puts
    // the old one back before anything else, so a failing save then still leaves it.
    const auto kept = jsonOf();
    const auto aside = target.getParentDirectory().getChildFile (".saving").getChildFile ("Mine.label.old");
    REQUIRE (aside.getParentDirectory().createDirectory());
    REQUIRE (target.moveFileTo (aside));
    CHECK (templates::replaceBundle (target, failing).failed());
    CHECK (jsonOf() == kept);
}

TEST_CASE ("a song just opened has nothing to undo, even once Tracktion and its plugins have settled")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    track->setName ("Keys"); // as Label names every track (Tracktion fills in a blank name later)
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "keys"));
    REQUIRE (song->saveAs (temp.dir.getChildFile ("Settled")).wasOk());

    juce::String error;
    juce::StringArray warnings;
    auto opened = Project::open (engine(), temp.dir.getChildFile ("Settled.label"), error, warnings);
    REQUIRE_MESSAGE (opened != nullptr, error);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300); // Tracktion's own async tidy-ups
    (void) opened->toJson();                                          // and a save or autosave
    CHECK_FALSE (opened->getEdit().getUndoManager().canUndo());
    CHECK_FALSE (opened->hasUnsavedChanges());
}

TEST_CASE ("a track template keeps the track's sound and mix, not its clips or automation, and adds as a new track")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    track->setName ("Warm Keys");
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "keys"));
    auto* vp = track->getVolumePlugin();
    REQUIRE (vp != nullptr);
    vp->setVolumeDb (-7.0f);
    auto clip = track->insertMIDIClip ({ tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (2.0) }, nullptr);
    REQUIRE (clip != nullptr);
    clip->getSequence().addNote (60, {}, tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    vp->volParam->getCurve().addPoint (tracktion::TimePosition::fromSeconds (1.0), 0.05f, 0.0f, nullptr);
    vp->volParam->updateToFollowCurve (tracktion::TimePosition::fromSeconds (1.0)); // playback left it near silence

    // How it was being played (soloed, muted, writing automation), and a take folder of this
    // song's recordings: none of it belongs in the template.
    track->setSolo (true);
    track->setMute (true);
    automation::setMode (*track, te::AutomationMode::write);
    takes::Folder folder;
    folder.id = "f1";
    folder.start = 4.0;
    folder.end = 6.0;
    takes::addTakes (folder, { { 0, "", writeSine (temp.dir.getChildFile ("Take.wav"), 2.0), 4.0, 6.0 } });
    takes::store (*track, folder, nullptr);
    REQUIRE (takes::foldersOf (*track).size() == 1);
    const auto clipsBefore = track->getClips().size();

    REQUIRE (templates::saveTrack (*track, "Warm Keys", false).wasOk());
    CHECK (templates::trackTemplates().contains ("Warm Keys"));
    CHECK (templates::saveTrack (*track, "Warm Keys", false).getErrorMessage().startsWith ("exists:"));
    CHECK (templates::saveTrack (*track, "Warm Keys", true).wasOk());

    juce::String error;
    auto* added = templates::addTrack (edit, "Warm Keys", error);
    REQUIRE_MESSAGE (added != nullptr, error);
    CHECK (added != track.get());
    CHECK (added->itemID != track->itemID);
    CHECK (added->getName() == "Warm Keys");
    CHECK (instruments::kindOf (*added) == "instrument");
    CHECK (instruments::userPlugins (*added).size() == 1);
    CHECK (instruments::userPlugins (*added)[0]->itemID != instruments::userPlugins (*track)[0]->itemID);
    REQUIRE (added->getVolumePlugin() != nullptr);
    CHECK (added->getVolumePlugin()->getVolumeDb() == doctest::Approx (-7.0f).epsilon (0.01)); // the user's, not the curve's
    CHECK (added->getClips().isEmpty());                                       // not its clips
    CHECK (added->getVolumePlugin()->volParam->getCurve().getNumPoints() == 0); // nor its automation
    CHECK (takes::foldersOf (*added).empty());                                  // nor its take folders
    CHECK_FALSE (added->isSolo (false));
    CHECK_FALSE (added->isMuted (false));
    CHECK ((automation::modeOf (*added) != te::AutomationMode::write));
    CHECK (track->getClips().size() == clipsBefore);                            // the original is untouched
    CHECK (track->isSolo (false));

    CHECK (templates::addTrack (edit, "Nope", error) == nullptr);
    CHECK (templates::deleteTrack ("Warm Keys"));
    CHECK_FALSE (templates::trackTemplates().contains ("Warm Keys"));
}

TEST_CASE ("a new version goes beside the song under the next free number")
{
    TempFolder temp;
    const auto next = [&] (const char* name) { return Project::nextVersionOf (temp.dir.getChildFile (name)).getFileName(); };

    CHECK (next ("Song.label") == "Song 2.label");
    CHECK (next ("Song 2.label") == "Song 3.label");
    CHECK (next ("Mix v1.5.label") == "Mix v1.5 2.label"); // the dot isn't an extension
    CHECK (next ("Summer 2026.label") == "Summer 2026 2.label");
    CHECK (next ("B52.label") == "B52 2.label");
    CHECK (next ("7.label") == "7 2.label");

    REQUIRE (temp.dir.getChildFile ("Song 2.label").createDirectory());
    REQUIRE (temp.dir.getChildFile ("Song 3.label").createDirectory());
    CHECK (next ("Song.label") == "Song 4.label");
}
