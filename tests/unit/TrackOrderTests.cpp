// Track order and colour (engine/daw/TrackOrder; arranging step 4): moving tracks, one undo step
// each, the song's own tracks staying first, colours, and both kept through save and open.
#include "TestHelpers.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/TrackOrder.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::String order (const te::Edit& edit)
    {
        juce::StringArray names;
        for (auto* t : te::getAudioTracks (edit))
            names.add (t->getName());
        return names.joinIntoString (" ");
    }

    te::AudioTrack& named (te::Edit& edit, const juce::String& name)
    {
        for (auto* t : te::getAudioTracks (edit))
            if (t->getName() == name)
                return *t;
        FAIL ("no track " << name);
        return *te::getAudioTracks (edit).getFirst();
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

TEST_CASE ("track order: moved before a track or to the end, one undo step each")
{
    auto song = songWith ({ "Drums", "Bass", "Keys", "Vox" });
    auto& edit = song->getEdit();
    auto& um = edit.getUndoManager();
    REQUIRE (order (edit) == "Drums Bass Keys Vox");

    um.beginNewTransaction();
    CHECK (trackorder::move (edit, named (edit, "Vox"), &named (edit, "Drums")).isEmpty());
    CHECK (order (edit) == "Vox Drums Bass Keys");

    um.beginNewTransaction();
    CHECK (trackorder::move (edit, named (edit, "Drums"), nullptr).isEmpty());
    CHECK (order (edit) == "Vox Bass Keys Drums");

    um.beginNewTransaction();
    CHECK (trackorder::move (edit, named (edit, "Vox"), &named (edit, "Keys")).isEmpty()); // down, past one
    CHECK (order (edit) == "Bass Vox Keys Drums");

    SUBCASE ("moves to where a track already is change nothing")
    {
        um.beginNewTransaction();
        CHECK (trackorder::move (edit, named (edit, "Vox"), &named (edit, "Vox")).isEmpty());
        CHECK (trackorder::move (edit, named (edit, "Vox"), &named (edit, "Keys")).isEmpty()); // already just before Keys
        CHECK (trackorder::move (edit, named (edit, "Drums"), nullptr).isEmpty());             // already last
        CHECK (order (edit) == "Bass Vox Keys Drums");
        CHECK (um.getNumActionsInCurrentTransaction() == 0);
    }

    SUBCASE ("undo puts each move back")
    {
        um.undo();
        CHECK (order (edit) == "Vox Bass Keys Drums");
        um.undo();
        CHECK (order (edit) == "Vox Drums Bass Keys");
        um.undo();
        CHECK (order (edit) == "Drums Bass Keys Vox");
        um.redo();
        CHECK (order (edit) == "Vox Drums Bass Keys");
    }

    SUBCASE ("the song's own tracks (tempo, markers, chords) stay ahead of the first track")
    {
        CHECK (trackorder::move (edit, named (edit, "Drums"), &named (edit, "Bass")).isEmpty());
        CHECK (order (edit) == "Drums Bass Vox Keys");
        const auto all = te::getAllTracks (edit);
        const auto firstAudio = all.indexOf (&named (edit, "Drums"));
        for (int i = 0; i < firstAudio; ++i)
            CHECK (dynamic_cast<te::AudioTrack*> (all[i]) == nullptr);
    }
}

TEST_CASE ("track colour: set from #rrggbb, refused otherwise, undoable")
{
    auto song = songWith ({ "Drums" });
    auto& edit = song->getEdit();
    auto& um = edit.getUndoManager();
    auto& drums = named (edit, "Drums");
    const auto original = trackorder::colourOf (drums);

    um.beginNewTransaction();
    CHECK (trackorder::setColour (drums, "#EF6B5B").isEmpty());
    CHECK (trackorder::colourOf (drums) == "#ef6b5b");
    CHECK (trackorder::setColour (drums, "3fc6d6").isEmpty()); // without the #
    CHECK (trackorder::colourOf (drums) == "#3fc6d6");

    CHECK (trackorder::setColour (drums, "red").isNotEmpty());
    CHECK (trackorder::setColour (drums, "#12345").isNotEmpty());
    CHECK (trackorder::setColour (drums, "#12345g").isNotEmpty());
    CHECK (trackorder::colourOf (drums) == "#3fc6d6");

    um.undo();
    CHECK (trackorder::colourOf (drums) == original);

    // The palette the header offers is what new tracks get.
    CHECK (trackorder::palette().size() == 8);
    for (const auto& c : trackorder::palette())
        CHECK ((c.length() == 7 && c.startsWith ("#")));
}

TEST_CASE ("track order and colours are kept through save and open")
{
    TempFolder temp;
    auto song = songWith ({ "Drums", "Bass", "Keys" });
    auto& edit = song->getEdit();
    CHECK (trackorder::move (edit, named (edit, "Keys"), &named (edit, "Drums")).isEmpty());
    CHECK (trackorder::setColour (named (edit, "Bass"), "#b07cf0").isEmpty());

    const auto reread = juce::JSON::parse (juce::JSON::toString (format::write (edit, temp.dir)));
    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (reread, reopened->getEdit(), temp.dir, warnings).wasOk());
    CHECK (order (reopened->getEdit()) == "Keys Drums Bass");
    CHECK (trackorder::colourOf (named (reopened->getEdit(), "Bass")) == "#b07cf0");
}
