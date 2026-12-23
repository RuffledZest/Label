// Duplicate Track (engine/daw/TrackCopy): the copy sounds like the original, has its clips, takes,
// mix, keys, sends and automation under ids of its own, sits right below it, and undoes in one step.
#include "TestHelpers.h"
#include "daw/Automation.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Folders.h"
#include "daw/Freeze.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Sends.h"
#include "daw/Sidechain.h"
#include "daw/Takes.h"
#include "daw/TrackCopy.h"
#include "daw/TrackOrder.h"

#include <set>

using namespace label;
using namespace label::test;

namespace
{
    te::AudioTrack* addTrack (te::Edit& edit, const char* name)
    {
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        REQUIRE (track != nullptr);
        track->setName (name);
        return track.get();
    }

    te::AudioTrack* copyOf (te::AudioTrack& track)
    {
        juce::String error;
        track.edit.getUndoManager().beginNewTransaction ("Duplicate Track");
        auto* copy = trackcopy::duplicate (track, error);
        REQUIRE_MESSAGE (copy != nullptr, error);
        return copy;
    }

    juce::AudioBuffer<float> mixOf (te::Edit& edit, const juce::File& out)
    {
        Exporter::Settings settings;
        settings.bitDepth = 32; // no dither
        Exporter exporter;
        bool done = false;
        juce::File written;
        exporter.start (edit, settings, out, [] (float) {}, [&] (juce::Result r, juce::File f)
        {
            CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
            written = f;
            done = true;
        });
        REQUIRE (waitFor ([&] { return done; }, 60000));
        return readAudio (written);
    }

    std::set<juce::String> idsIn (const juce::ValueTree& tree)
    {
        std::set<juce::String> ids;
        if (tree.hasProperty (te::IDs::id) && ! takes::isFolderState (tree))
            ids.insert (tree[te::IDs::id].toString());
        for (const auto& child : tree)
            ids.merge (idsIn (child));
        return ids;
    }
}

TEST_CASE ("duplicate track: the copy plays what the original plays, and one undo takes it away")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto* track = addTrack (edit, "Beat"); // the kit plays the same every time; a synth starts its waves anywhere
    auto* last = addTrack (edit, "Last");
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "drums"));
    auto clip = track->insertMIDIClip ("Riff", { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (2.0) }, nullptr);
    REQUIRE (clip != nullptr);
    clip->getSequence().addNote (46, {}, tracktion::BeatDuration::fromBeats (3.0), 100, 0, nullptr);

    // A fade out on the volume, and the fader where the user set it.
    auto* vp = track->getVolumePlugin();
    vp->setVolumeDb (-6.0f);
    REQUIRE (automation::setPoints (*vp->volParam, juce::Array<juce::var> { 0.0, 0.7, 0.0, 2.0, 0.2, 0.0 }, nullptr));
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    edit.getUndoManager().clearUndoHistory();

    const auto before = mixOf (edit, temp.dir.getChildFile ("before.wav"));
    copyOf (*track);
    CHECK (te::getAudioTracks (edit).size() == 3);
    edit.getUndoManager().undo();
    CHECK (te::getAudioTracks (edit) == juce::Array<te::AudioTrack*> { track, last });
    edit.getUndoManager().redo();
    REQUIRE (te::getAudioTracks (edit).size() == 3);
    auto* copy = te::getAudioTracks (edit)[1];
    CHECK (copy->getName() == "Beat 2");
    CHECK (te::getAudioTracks (edit) == juce::Array<te::AudioTrack*> { track, copy, last }); // right below it
    REQUIRE (copy->getClips().size() == 1);
    CHECK (copy->getClips()[0]->getName() == "Riff");
    CHECK (copy->getVolumePlugin()->volParam->getCurve().getNumPoints() == 2);
    CHECK (instruments::userPlugins (*copy).size() == 1);

    // Nothing in it shares an id with the original.
    const auto theirs = idsIn (track->state);
    for (const auto& id : idsIn (copy->state))
        CHECK (theirs.count (id) == 0);

    // The copy on its own sounds the same.
    const auto differenceFrom = [&] (const juce::AudioBuffer<float>& other)
    {
        REQUIRE (before.getNumSamples() == other.getNumSamples());
        auto most = 0.0f;
        for (int i = 0; i < before.getNumSamples(); ++i)
            most = juce::jmax (most, std::abs (before.getSample (0, i) - other.getSample (0, i)));
        return most;
    };
    CHECK (before.getMagnitude (0, before.getNumSamples()) > 0.01f);
    track->setMute (true);
    const auto alone = mixOf (edit, temp.dir.getChildFile ("alone.wav"));
    track->setMute (false);
    CHECK (differenceFrom (alone) < 1.0e-4f);

    // Changing the copy leaves the original alone.
    copy->getClips()[0]->setName ("Other riff");
    CHECK (clip->getName() == "Riff");
}

TEST_CASE ("duplicate track: take folders get ids of their own")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto* track = addTrack (edit, "Vox");
    takes::Folder folder;
    folder.id = takes::newId (edit);
    folder.name = "Verse";
    folder.start = 1.0;
    folder.end = 3.0;
    takes::addTakes (folder, { { 0, "", writeSine (temp.dir.getChildFile ("A.wav"), 2.0), 1.0, 3.0 },
                               { 0, "", writeSine (temp.dir.getChildFile ("B.wav"), 2.0), 1.0, 3.0 } });
    takes::swipe (folder, folder.takes[0].id, 1.0, 2.0);
    takes::store (*track, folder, nullptr);
    const auto clips = track->getClips().size();
    REQUIRE (clips == 2);

    auto* copy = copyOf (*track);
    const auto copied = takes::foldersOf (*copy);
    REQUIRE (copied.size() == 1);
    CHECK (copied[0].id != folder.id);
    CHECK (copied[0].name == "Verse");
    CHECK (copied[0].comp == takes::foldersOf (*track)[0].comp);
    CHECK (copy->getClips().size() == clips);
    for (auto* c : copy->getClips())
        CHECK (takes::folderIdOf (*c) == copied[0].id);

    // Comping one leaves the other alone.
    auto changed = copied[0];
    takes::swipe (changed, changed.takes[1].id, 1.0, 3.0);
    takes::store (*copy, changed, nullptr);
    CHECK (takes::foldersOf (*track)[0].comp.size() == 2);
    CHECK (takes::foldersOf (*copy)[0].comp.size() == 1);
}

TEST_CASE ("duplicate track: sends and sidechain keys come along, the freeze and write mode don't")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto* bass = addTrack (edit, "Bass");
    auto* kick = addTrack (edit, "Kick");
    auto* bus = addTrack (edit, "Reverb");
    sends::makeBus (*bus, sends::nextFreeBus (edit));
    sends::addSend (*bass, sends::busNumberOf (*bus), -9.0f);
    auto compressor = effects::create (edit, "compressor");
    instruments::appendUserPlugin (*bass, compressor);
    REQUIRE (sidechain::setKey (*compressor, kick));
    automation::setMode (*bass, te::AutomationMode::write);

    auto* copy = copyOf (*bass);
    CHECK ((automation::modeOf (*copy) != te::AutomationMode::write));
    CHECK_FALSE (freeze::isFrozen (*copy));
    REQUIRE (sends::sendsOf (*copy).size() == 1);
    CHECK (sends::sendsOf (*copy)[0]->getBusNumber() == sends::busNumberOf (*bus));
    const auto plugins = instruments::userPlugins (*copy);
    REQUIRE (plugins.size() == 1);
    CHECK (plugins[0] != compressor.get());
    CHECK (sidechain::keyOf (*plugins[0]) == kick);
    CHECK (sidechain::keyOf (*compressor) == kick);

    // A bus can't: two buses can't have one number.
    juce::String error;
    CHECK (trackcopy::duplicate (*bus, error) == nullptr);
    CHECK (error.isNotEmpty());

    // Saved and opened again, the copy is all there.
    const auto json = format::write (edit, temp.dir);
    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), temp.dir, warnings).wasOk());
    CHECK (warnings.isEmpty());
    const auto tracks = te::getAudioTracks (reopened->getEdit());
    REQUIRE (tracks.size() == 4);
    CHECK (tracks[1]->getName() == "Bass 2");
    CHECK (sends::sendsOf (*tracks[1]).size() == 1);
}

TEST_CASE ("duplicate track: names count on, and a track in a folder stays in it")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    addTrack (edit, "Bass");
    CHECK (trackcopy::nextName (edit, "Bass") == "Bass 2");
    CHECK (trackcopy::nextName (edit, "Bass 2") == "Bass 3");
    CHECK (trackcopy::nextName (edit, "808") == "808 2");
    CHECK (trackcopy::nextName (edit, "Take 9") == "Take 10");
    addTrack (edit, "Bass 2");
    CHECK (trackcopy::nextName (edit, "Bass") == "Bass 3");

    auto* inside = addTrack (edit, "Inside");
    auto* folder = folders::create (edit, "Group", juce::Colours::orange, te::TrackInsertPoint (*inside, true));
    REQUIRE (folder != nullptr);
    REQUIRE (trackorder::move (edit, *inside, nullptr, folder).isEmpty());
    auto* copy = copyOf (*inside);
    CHECK (folders::folderOf (*copy) == folders::folderOf (*inside));
    CHECK (folders::folderOf (*copy) != nullptr);
}
