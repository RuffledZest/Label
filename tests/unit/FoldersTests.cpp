// Folder tracks (engine/daw/Folders, TrackOrder; arranging step 4b): making one, moving tracks in
// and out, the rules (one level, no buses), unpacking and deleting with undo, the folder's fader
// and mute on what its tracks play, and saving and opening (format 11).
#include "TestHelpers.h"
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
    CHECK ((int) json["version"] == 11);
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
