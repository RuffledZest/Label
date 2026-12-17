// Folder tracks (engine/daw/Folders, TrackOrder; arranging step 4b): making one, moving tracks in
// and out, the rules (one level, no buses), unpacking and deleting with undo, the folder's fader
// and mute on what its tracks play, and saving and opening (format 11).
#include "TestHelpers.h"
#include "daw/Automation.h"
#include "daw/Exporter.h"
#include "daw/Folders.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Sends.h"
#include "daw/TrackOrder.h"

using namespace label;
using namespace label::test;

namespace
{
    /** "Drums [Bass Keys] Vox": folders in brackets, in the arrange view's order. */
    juce::String layout (const te::Edit& edit)
    {
        juce::String out;
        te::FolderTrack* open = nullptr;

        for (auto* t : folders::tracksInOrder (edit))
        {
            auto* folder = folders::folderOf (*t);

            if (open != nullptr && folder != open)
            {
                out << "]";
                open = nullptr;
            }

            if (auto* f = dynamic_cast<te::FolderTrack*> (t))
            {
                out << (out.isEmpty() ? "" : " ") << folders::nameOf (*f) << "[";
                open = f;
                continue;
            }

            out << (out.isEmpty() || out.endsWith ("[") ? "" : " ") << t->getName();
        }

        if (open != nullptr)
            out << "]";

        return out;
    }

    te::Track& named (te::Edit& edit, const juce::String& name)
    {
        for (auto* t : folders::tracksInOrder (edit))
            if (auto* f = dynamic_cast<te::FolderTrack*> (t); (f != nullptr ? folders::nameOf (*f) : t->getName()) == name)
                return *t;
        FAIL ("no track " << name);
        return *te::getAudioTracks (edit).getFirst();
    }

    te::FolderTrack& folderNamed (te::Edit& edit, const juce::String& name)
    {
        return *dynamic_cast<te::FolderTrack*> (&named (edit, name));
    }

    std::unique_ptr<Project> songWith (juce::StringArray names)
    {
        auto song = Project::createUntitled (engine());
        auto& edit = song->getEdit();
        for (auto* t : te::getAudioTracks (edit))
            edit.deleteTrack (t);
        for (const auto& n : names)
            edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr)->setName (n);
        edit.getUndoManager().clearUndoHistory();
        return song;
    }
}

TEST_CASE ("folders: made, filled by moves, and the rules")
{
    auto song = songWith ({ "Drums", "Bass", "Keys", "Vox" });
    auto& edit = song->getEdit();

    auto* rhythm = folders::create (edit, "Rhythm", juce::Colours::orange, te::TrackInsertPoint (named (edit, "Bass"), true));
    REQUIRE (rhythm != nullptr);
    CHECK (rhythm->isSubmixFolder()); // it has its own volume and pan
    CHECK (folders::volumeOf (*rhythm) != nullptr);
    CHECK (layout (edit) == "Drums Rhythm[] Bass Keys Vox");

    // Into the end of the folder, then in front of a track already in it.
    CHECK (trackorder::move (edit, named (edit, "Keys"), nullptr, rhythm).isEmpty());
    CHECK (layout (edit) == "Drums Rhythm[Keys] Bass Vox");
    CHECK (trackorder::move (edit, named (edit, "Bass"), &named (edit, "Keys")).isEmpty());
    CHECK (layout (edit) == "Drums Rhythm[Bass Keys] Vox");
    CHECK (folders::folderOf (named (edit, "Bass")) == rhythm);
    CHECK (folders::tracksIn (*rhythm).size() == 2);

    // Out again: in front of a top-level track, or to the end of the song.
    CHECK (trackorder::move (edit, named (edit, "Bass"), &named (edit, "Drums")).isEmpty());
    CHECK (layout (edit) == "Bass Drums Rhythm[Keys] Vox");
    CHECK (trackorder::move (edit, named (edit, "Keys"), nullptr).isEmpty());
    CHECK (layout (edit) == "Bass Drums Rhythm[] Vox Keys");

    // A folder moves with what's in it.
    CHECK (trackorder::move (edit, named (edit, "Vox"), nullptr, rhythm).isEmpty());
    CHECK (trackorder::move (edit, *rhythm, &named (edit, "Bass")).isEmpty());
    CHECK (layout (edit) == "Rhythm[Vox] Bass Drums Keys");

    SUBCASE ("one level deep, and no buses")
    {
        auto* other = folders::create (edit, "Other", juce::Colours::blue, te::TrackInsertPoint::getEndOfTracks (edit));
        CHECK (trackorder::move (edit, *other, &named (edit, "Vox")).isNotEmpty());
        CHECK (trackorder::move (edit, *other, nullptr, rhythm).isNotEmpty());
        CHECK (trackorder::move (edit, *rhythm, &named (edit, "Vox")).isNotEmpty()); // into itself

        auto bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        sends::makeBus (*bus, 0);
        bus->setName ("Reverb");
        CHECK (trackorder::move (edit, *bus, nullptr, rhythm).isNotEmpty());
        CHECK (trackorder::move (edit, *bus, &named (edit, "Vox")).isNotEmpty());
        CHECK (layout (edit) == "Rhythm[Vox] Bass Drums Keys Other[] Reverb");
    }
}

TEST_CASE ("folders: unpacked or deleted, each one undo step")
{
    auto song = songWith ({ "Drums", "Bass", "Keys", "Vox" });
    auto& edit = song->getEdit();
    auto& um = edit.getUndoManager();
    auto* group = folders::create (edit, "Group", juce::Colours::orange, te::TrackInsertPoint (named (edit, "Bass"), true));
    trackorder::move (edit, named (edit, "Bass"), nullptr, group);
    trackorder::move (edit, named (edit, "Keys"), nullptr, group);
    REQUIRE (layout (edit) == "Drums Group[Bass Keys] Vox");
    um.beginNewTransaction();

    SUBCASE ("unpack: the tracks stay, in order, where the folder was")
    {
        folders::unpack (edit, *group);
        CHECK (layout (edit) == "Drums Bass Keys Vox");
        um.undo();
        CHECK (layout (edit) == "Drums Group[Bass Keys] Vox");
    }

    SUBCASE ("delete: the folder takes its tracks along")
    {
        edit.deleteTrack (group);
        CHECK (layout (edit) == "Drums Vox");
        um.undo();
        CHECK (layout (edit) == "Drums Group[Bass Keys] Vox");
    }
}

TEST_CASE ("folders: their fader and mute act on what their tracks play")
{
    auto render = [] (std::function<void (te::FolderTrack&)> setUp)
    {
        TempFolder temp;
        auto song = Project::createUntitled (engine());
        auto& edit = song->getEdit();
        juce::StringArray errors;
        REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Sine.wav"), 1.0, 220.0, 0.25f) }, nullptr, {}, errors).size() == 1);
        auto* track = te::getAudioTracks (edit)[0];
        auto* folder = folders::create (edit, "Folder", juce::Colours::orange, te::TrackInsertPoint (*track, true));
        REQUIRE (folder != nullptr);
        trackorder::move (edit, *track, nullptr, folder);
        setUp (*folder);

        // Through Label's exporter: Tracktion's one-call Renderer::renderToFile ignores mute.
        const auto out = temp.dir.getChildFile ("out.wav");
        Exporter exporter;
        Exporter::Settings settings;
        settings.bitDepth = 32;
        bool done = false;
        exporter.start (edit, settings, out, [] (float) {}, [&] (juce::Result r, juce::File)
        {
            CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
            done = true;
        });
        REQUIRE (waitFor ([&] { return done; }, 30000));
        const auto audio = readAudio (out);
        return audio.getMagnitude (0, audio.getNumSamples());
    };

    const auto plain = render ([] (te::FolderTrack&) {});
    const auto down = render ([] (te::FolderTrack& f) { folders::volumeOf (f)->setVolumeDb (-12.0f); });
    const auto muted = render ([] (te::FolderTrack& f) { f.setMute (true); });

    MESSAGE ("peaks: plain " << plain << ", folder at -12 dB " << down << ", folder muted " << muted);
    CHECK (plain > 0.1f);
    CHECK (juce::Decibels::gainToDecibels (down / plain) == doctest::Approx (-12.0).epsilon (0.05));
    CHECK (muted < 1.0e-4f);
}

TEST_CASE ("folders: stems of their tracks go through the folder's fader, like the mix")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Low.wav"), 1.0, 220.0, 0.25f),
                                  writeSine (temp.dir.getChildFile ("High.wav"), 1.0, 880.0, 0.25f),
                                  writeSine (temp.dir.getChildFile ("Out.wav"), 1.0, 440.0, 0.25f) },
                                nullptr, {}, errors).size() == 3);
    auto tracks = te::getAudioTracks (edit);
    auto* folder = folders::create (edit, "Folder", juce::Colours::orange, te::TrackInsertPoint (*tracks[0], true));
    trackorder::move (edit, *tracks[0], nullptr, folder);
    trackorder::move (edit, *tracks[1], nullptr, folder);
    folders::volumeOf (*folder)->setVolumeDb (-12.0f);

    Exporter exporter;
    Exporter::Settings settings;
    settings.stems = true;
    settings.bitDepth = 32;
    bool done = false;
    const auto dir = temp.dir.getChildFile ("Stems");
    exporter.start (edit, settings, dir, [] (float) {}, [&] (juce::Result r, juce::File)
    {
        CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
        done = true;
    });
    REQUIRE (waitFor ([&] { return done; }, 60000));
    REQUIRE (exporter.files().size() == 3);

    const auto expected = 0.25f * juce::Decibels::decibelsToGain (-12.0f);
    for (int i = 0; i < 2; ++i)
    {
        const auto audio = readAudio (exporter.files()[(size_t) i].file);
        CAPTURE (exporter.files()[(size_t) i].name);
        // Its own tone only (the folder's other track is muted for this stem), 12 dB down.
        CHECK (audio.getMagnitude (0, audio.getNumSamples()) == doctest::Approx (expected).epsilon (0.05));
    }
    const auto outside = readAudio (exporter.files()[2].file);
    CHECK (outside.getMagnitude (0, outside.getNumSamples()) == doctest::Approx (0.25f).epsilon (0.05));
    // And the user's mutes are as they were.
    for (auto* t : te::getAudioTracks (edit))
        CHECK_FALSE (t->isMuted (false));
}

TEST_CASE ("folders: saved and opened (format 11); collapsed kept; a bad folder index opens at the top level")
{
    TempFolder temp;
    auto song = songWith ({ "Drums", "Bass", "Keys", "Vox" });
    auto& edit = song->getEdit();
    auto* group = folders::create (edit, "Group", juce::Colour (0xffe8b931), te::TrackInsertPoint (named (edit, "Bass"), true));
    trackorder::move (edit, named (edit, "Bass"), nullptr, group);
    trackorder::move (edit, named (edit, "Keys"), nullptr, group);
    folders::volumeOf (*group)->setVolumeDb (-6.0f);
    folders::volumeOf (*group)->setPan (0.25f);
    group->setMute (true);
    folders::setCollapsed (*group, true);
    auto* empty = folders::create (edit, "Empty", juce::Colours::blue, te::TrackInsertPoint::getEndOfTracks (edit));
    REQUIRE (empty != nullptr);
    REQUIRE (layout (edit) == "Drums Group[Bass Keys] Vox Empty[]");

    const auto json = format::write (edit, temp.dir);
    CHECK ((int) json["version"] >= 11); // folders came with format 11
    REQUIRE (json["tracks"].size() == 6);
    CHECK (json["tracks"][1]["kind"].toString() == "folder");
    CHECK ((int) json["tracks"][2]["folder"] == 1);
    CHECK ((int) json["tracks"][3]["folder"] == 1);
    CHECK_FALSE (json["tracks"][4].hasProperty ("folder"));

    const auto reread = juce::JSON::parse (juce::JSON::toString (json));
    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (reread, reopened->getEdit(), temp.dir, warnings).wasOk());
    auto& again = reopened->getEdit();
    CHECK (layout (again) == "Drums Group[Bass Keys] Vox Empty[]");
    auto& groupAgain = folderNamed (again, "Group");
    CHECK (folders::isCollapsed (groupAgain));
    CHECK_FALSE (folders::isCollapsed (folderNamed (again, "Empty")));
    CHECK (groupAgain.isMuted (false));
    CHECK (folders::volumeOf (groupAgain)->getVolumeDb() == doctest::Approx (-6.0f).epsilon (0.01));
    CHECK (folders::volumeOf (groupAgain)->getPan() == doctest::Approx (0.25f));
    CHECK (trackorder::colourOf (groupAgain) == "#e8b931");

    // A track pointing at something that isn't a folder entry opens at the top level.
    auto broken = juce::JSON::parse (juce::JSON::toString (json));
    broken["tracks"][4].getDynamicObject()->setProperty ("folder", 0); // Vox -> "Drums"
    auto lenient = Project::createUntitled (engine());
    REQUIRE (format::read (broken, lenient->getEdit(), temp.dir, warnings).wasOk());
    CHECK (layout (lenient->getEdit()) == "Drums Group[Bass Keys] Vox Empty[]");
}

TEST_CASE ("folders: volume and pan lanes play through the folder, are found by key, saved and reopened")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Sine.wav"), 2.0, 220.0, 0.25f) }, nullptr, {}, errors).size() == 1);
    auto* track = te::getAudioTracks (edit)[0];
    auto* folder = folders::create (edit, "Folder", juce::Colours::orange, te::TrackInsertPoint (*track, true));
    REQUIRE (folder != nullptr);
    trackorder::move (edit, *track, nullptr, folder);

    auto* vp = folders::volumeOf (*folder);
    REQUIRE (vp != nullptr);
    vp->setVolumeDb (0.0f);

    // Its lanes: volume then pan, keys that find them, nothing else (a track's volume isn't one).
    const auto params = automation::folderParameters (*folder);
    REQUIRE (params.size() == 2);
    CHECK (params[0] == vp->volParam.get());
    CHECK (params[1] == vp->panParam.get());
    CHECK (automation::find (edit, automation::keyOf (*vp->volParam)) == vp->volParam.get());
    CHECK (automation::find (edit, automation::keyOf (*vp->panParam)) == vp->panParam.get());
    // A deleted folder's keys find nothing; undo brings them back.
    const auto volKey = automation::keyOf (*vp->volParam);
    edit.getUndoManager().beginNewTransaction();
    edit.deleteTrack (folder); // takes its track along
    CHECK (automation::find (edit, volKey) == nullptr);
    edit.getUndoManager().undo();
    folder = te::getTracksOfType<te::FolderTrack> (edit, true).getFirst();
    REQUIRE (folder != nullptr);
    vp = folders::volumeOf (*folder);
    REQUIRE (vp != nullptr);
    CHECK (automation::find (edit, volKey) == vp->volParam.get());
    REQUIRE (te::getAudioTracks (edit).size() == 1);
    CHECK (folders::folderOf (*te::getAudioTracks (edit)[0]) == folder);

    // Full for the first second, -12 dB from 1.05 s: the folder's fader stays at 0 dB.
    const auto unity = (double) te::decibelsToVolumeFaderPosition (0.0f);
    const auto down = (double) te::decibelsToVolumeFaderPosition (-12.0f);
    REQUIRE (automation::setPoints (*vp->volParam, juce::Array<juce::var> { 0.0, unity, 0.0, 1.0, unity, 0.0, 1.05, down, 0.0 }, nullptr));
    automation::setShown (*folder, automation::keyOf (*vp->volParam), true);

    const auto out = temp.dir.getChildFile ("out.wav");
    Exporter exporter;
    Exporter::Settings settings;
    settings.bitDepth = 32;
    settings.tailSeconds = 0.0;
    bool done = false;
    exporter.start (edit, settings, out, [] (float) {}, [&] (juce::Result r, juce::File)
    {
        CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
        done = true;
    });
    REQUIRE (waitFor ([&] { return done; }, 30000));
    double rate = 48000.0;
    const auto audio = readAudio (out, &rate);
    const auto peak = [&] (double from, double to)
    {
        const auto start = (int) (from * rate);
        return audio.getMagnitude (0, start, juce::jmin ((int) (to * rate), audio.getNumSamples()) - start);
    };
    const auto before = peak (0.2, 0.9), after = peak (1.2, 1.9);
    MESSAGE ("peaks: before the drop " << before << ", after " << after);
    CHECK (before > 0.1f);
    CHECK (juce::Decibels::gainToDecibels (after / before) == doctest::Approx (-12.0).epsilon (0.05));

    // Described like the master's: always "read", the open lane first.
    const auto described = automation::describeFolder (*folder);
    CHECK (described["mode"] == "read");
    CHECK (described["volume"] == automation::keyOf (*vp->volParam));
    REQUIRE (described["lanes"].size() == 1);
    CHECK ((bool) described["lanes"][0]["shown"]);
    CHECK (described["lanes"][0]["name"] == "Volume");

    // Playback moves the folder's volume; that isn't an edit (the song isn't marked unsaved), and
    // the song keeps the user's 0 dB and the curve.
    vp->volParam->updateToFollowCurve (tracktion::TimePosition::fromSeconds (1.5));
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    CHECK (automation::isPlaybackChange (edit, vp->state, te::IDs::volume));
    const auto json = format::write (edit, temp.dir);
    CHECK ((double) json["tracks"][0]["volumeDb"] == doctest::Approx (0.0).epsilon (0.001));
    REQUIRE (json["tracks"][0]["automation"]["lanes"].size() == 1);

    auto copy = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (juce::JSON::parse (juce::JSON::toString (json)), copy->getEdit(), temp.dir, warnings).wasOk());
    auto* copied = te::getTracksOfType<te::FolderTrack> (copy->getEdit(), true).getFirst();
    REQUIRE (copied != nullptr);
    auto* copiedVp = folders::volumeOf (*copied);
    CHECK (juce::JSON::toString (automation::pointsOf (*copiedVp->volParam)) == juce::JSON::toString (automation::pointsOf (*vp->volParam)));
    CHECK (automation::shownLanes (*copied) == juce::StringArray { automation::keyOf (*copiedVp->volParam) });
    CHECK (automation::pointsOf (*copiedVp->panParam).size() == 0);

    // A folder without curves writes no automation entry (older builds read it as before).
    automation::setPoints (*vp->volParam, juce::Array<juce::var>(), nullptr);
    automation::setShown (*folder, automation::keyOf (*vp->volParam), false);
    CHECK_FALSE (format::write (edit, temp.dir)["tracks"][0].hasProperty ("automation"));
}

TEST_CASE ("folders: a VCA folder moves its tracks' faders without summing them; switching keeps its level and lane, one undo step")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& um = edit.getUndoManager();
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Sine.wav"), 1.0, 220.0, 0.25f) }, nullptr, {}, errors).size() == 1);
    auto* track = te::getAudioTracks (edit)[0];
    auto* folder = folders::create (edit, "Folder", juce::Colours::orange, te::TrackInsertPoint (*track, true));
    REQUIRE (folder != nullptr);
    trackorder::move (edit, *track, nullptr, folder);
    folders::volumeOf (*folder)->setVolumeDb (-12.0f);
    automation::setShown (*folder, automation::keyOf (*folders::faderOf (*folder)), true);
    um.clearUndoHistory();

    const auto render = [&]
    {
        const auto out = temp.dir.getChildFile ("out.wav");
        Exporter exporter;
        Exporter::Settings settings;
        settings.bitDepth = 32;
        bool done = false;
        exporter.start (edit, settings, out, [] (float) {}, [&] (juce::Result r, juce::File)
        {
            CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
            done = true;
        });
        REQUIRE (waitFor ([&] { return done; }, 30000));
        const auto audio = readAudio (out);
        return audio.getMagnitude (0, audio.getNumSamples());
    };

    const auto summed = render();

    // To a VCA, one undo step: no summing (Tracktion's own test), the level and open lane kept.
    um.beginNewTransaction();
    folders::setVca (*folder, true, &um);
    REQUIRE (folders::isVca (*folder));
    CHECK_FALSE (folder->isSubmixFolder());
    CHECK (folders::volumeOf (*folder) == nullptr);
    CHECK (folders::volumeDbOf (*folder) == doctest::Approx (-12.0f).epsilon (0.01));
    const auto params = automation::folderParameters (*folder);
    REQUIRE (params.size() == 1);
    CHECK (params[0] == folders::faderOf (*folder));
    CHECK (automation::find (edit, automation::keyOf (*params[0])) == params[0]);
    const auto described = automation::describeFolder (*folder);
    CHECK (described["volume"] == automation::keyOf (*params[0]));
    REQUIRE (described["lanes"].size() == 1);
    CHECK ((bool) described["lanes"][0]["shown"]);
    CHECK (described["lanes"][0]["name"] == "Volume");
    CHECK (described["lanes"][0]["kind"] == "volume");

    // Undo goes back to summing at -12 dB with its lane open; redo to the VCA.
    um.undo();
    CHECK_FALSE (folders::isVca (*folder));
    REQUIRE (folders::volumeOf (*folder) != nullptr);
    CHECK (folders::volumeOf (*folder)->getVolumeDb() == doctest::Approx (-12.0f).epsilon (0.01));
    CHECK (automation::shownLanes (*folder).contains (automation::keyOf (*folders::volumeOf (*folder)->volParam)));
    um.redo();
    REQUIRE (folders::isVca (*folder));
    CHECK (folders::volumeDbOf (*folder) == doctest::Approx (-12.0f).epsilon (0.01));

    // Its tracks sound 12 dB down, as through the summing folder (the track's fader is at 0 dB, so
    // moving it 12 dB down is 12 dB of gain).
    const auto vca = render();
    MESSAGE ("peaks: summing folder at -12 dB " << summed << ", VCA at -12 dB " << vca);
    CHECK (summed > 0.01f);
    CHECK (juce::Decibels::gainToDecibels (vca / summed) == doctest::Approx (0.0).epsilon (0.05));

    // In dB from wherever a track's fader sits (patches/tracktion_engine/0003): a track at -10 dB
    // in the VCA at -12 dB plays at -22 dB, not silent as Tracktion's fader-position offset made it.
    track->getVolumePlugin()->setVolumeDb (-10.0f);
    const auto quieter = render();
    MESSAGE ("track at -10 dB in the VCA at -12 dB: " << juce::Decibels::gainToDecibels (quieter / vca) << " dB from the track at 0 dB");
    CHECK (juce::Decibels::gainToDecibels (quieter / vca) == doctest::Approx (-10.0).epsilon (0.02));
    track->getVolumePlugin()->setVolumeDb (0.0f);

    // Down to -inf: silent. Mute acts on its tracks as for a summing folder.
    folders::faderOf (*folder)->setParameter (0.0f, juce::sendNotification);
    CHECK (render() < 1.0e-4f);
    folders::faderOf (*folder)->setParameter (te::decibelsToVolumeFaderPosition (-12.0f), juce::sendNotification);
    folder->setMute (true);
    CHECK (render() < 1.0e-4f);
    folder->setMute (false);

    // Saved and opened: still a VCA at -12 dB, no pan, its lane's points kept.
    const auto down = (double) te::decibelsToVolumeFaderPosition (-12.0f);
    REQUIRE (automation::setPoints (*folders::faderOf (*folder), juce::Array<juce::var> { 0.0, down, 0.0, 0.5, 0.0, 0.0 }, nullptr));
    const auto json = format::write (edit, temp.dir);
    const auto& entry = json["tracks"][0];
    REQUIRE (entry["kind"].toString() == "folder");
    CHECK ((bool) entry["vca"]);
    CHECK_FALSE (entry.hasProperty ("pan"));
    CHECK ((double) entry["volumeDb"] == doctest::Approx (-12.0).epsilon (0.01));
    REQUIRE (entry["automation"]["lanes"].size() == 1);
    CHECK (entry["automation"]["lanes"][0]["target"].toString() == "volume");

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (juce::JSON::parse (juce::JSON::toString (json)), reopened->getEdit(), temp.dir, warnings).wasOk());
    auto* again = te::getTracksOfType<te::FolderTrack> (reopened->getEdit(), true).getFirst();
    REQUIRE (again != nullptr);
    CHECK (folders::isVca (*again));
    CHECK_FALSE (again->isSubmixFolder());
    CHECK (folders::volumeDbOf (*again) == doctest::Approx (-12.0f).epsilon (0.01));
    CHECK (folders::faderOf (*again)->getCurve().getNumPoints() == 2);
    CHECK (automation::shownLanes (*again).contains (automation::keyOf (*folders::faderOf (*again))));

    // Back to summing keeps the level and the curve; undo makes it a VCA again.
    um.beginNewTransaction();
    folders::setVca (*folder, false, &um);
    CHECK_FALSE (folders::isVca (*folder));
    REQUIRE (folders::volumeOf (*folder) != nullptr);
    CHECK (folder->isSubmixFolder());
    CHECK (folders::faderOf (*folder)->getCurve().getNumPoints() == 2);
    CHECK (folders::volumeOf (*folder)->getPan() == doctest::Approx (0.0f));
    um.undo();
    CHECK (folders::isVca (*folder));
    CHECK (folders::volumeOf (*folder) == nullptr);
}
