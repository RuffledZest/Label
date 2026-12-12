// Song markers (engine/daw/Markers; arranging step 3): editing, undo, staying on their beats when the
// tempo changes, saving and opening. A MIDI export's marker events: MidiExportTests.
#include "TestHelpers.h"
#include "daw/Markers.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Tempo.h"

using namespace label;
using namespace label::test;

namespace
{
    std::vector<std::pair<double, juce::String>> beatsAndNames (const te::Edit& edit)
    {
        std::vector<std::pair<double, juce::String>> out;
        for (const auto& m : markers::listOf (edit))
            out.emplace_back (m.beat, m.name);
        return out;
    }

    juce::String idAt (const te::Edit& edit, double beat)
    {
        for (const auto& m : markers::listOf (edit))
            if (std::abs (m.beat - beat) < 1.0e-9)
                return m.id;
        return {};
    }
}

TEST_CASE ("markers: added, renamed, recoloured, moved and removed, sorted by beat, one undo step each")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& um = edit.getUndoManager();
    CHECK (markers::listOf (edit).empty());

    juce::String chorus;
    CHECK (markers::add (edit, 32.0, "Chorus", "red", &chorus).isEmpty());
    CHECK (chorus.isNotEmpty());
    CHECK (markers::add (edit, 0.0, "Intro", {}).isEmpty());
    CHECK (markers::add (edit, 16.0, {}, {}).isEmpty());   // no name: "Marker 1"
    CHECK (markers::add (edit, 48.0, "   ", {}).isEmpty()); // blank: "Marker 2"
    CHECK (beatsAndNames (edit) == std::vector<std::pair<double, juce::String>> { { 0.0, "Intro" }, { 16.0, "Marker 1" }, { 32.0, "Chorus" }, { 48.0, "Marker 2" } });

    // Refused: on top of another, outside the song, an unknown colour. Nothing changes.
    CHECK (markers::add (edit, 32.0, "Again", {}).isNotEmpty());
    CHECK (markers::add (edit, 32.0 + markers::minGapBeats / 2, "Again", {}).isNotEmpty());
    CHECK (markers::add (edit, -1.0, "Before", {}).isNotEmpty());
    CHECK (markers::add (edit, std::numeric_limits<double>::quiet_NaN(), "Nowhere", {}).isNotEmpty());
    CHECK (markers::add (edit, 64.0, "Bridge", "chartreuse").isNotEmpty());
    CHECK (markers::listOf (edit).size() == 4);

    // Names are one trimmed line, cut to the limit.
    const auto verse = idAt (edit, 16.0);
    CHECK (markers::rename (edit, verse, "  Verse\n1 ").isEmpty());
    CHECK (markers::listOf (edit)[1].name == "Verse 1");
    CHECK (markers::rename (edit, verse, juce::String::repeatedString ("a", 100)).isEmpty());
    CHECK (markers::listOf (edit)[1].name.length() == markers::maxNameLength);
    CHECK (markers::rename (edit, verse, " ").isNotEmpty());
    CHECK (markers::rename (edit, "m999", "Gone").isNotEmpty());

    CHECK (markers::recolour (edit, chorus, "blue").isEmpty());
    CHECK (markers::listOf (edit)[2].colour == "blue");
    CHECK (markers::recolour (edit, chorus, "").isEmpty());
    CHECK (markers::listOf (edit)[2].colour.isEmpty());
    CHECK (markers::recolour (edit, chorus, "beige").isNotEmpty());

    // Moving keeps the list sorted; it can't land on another marker.
    CHECK (markers::move (edit, chorus, 8.0).isEmpty());
    CHECK (markers::listOf (edit)[1].id == chorus);
    CHECK (markers::move (edit, chorus, 0.0).isNotEmpty());
    CHECK (markers::move (edit, chorus, -4.0).isNotEmpty());

    CHECK (markers::remove (edit, chorus).isEmpty());
    CHECK (markers::remove (edit, chorus).isNotEmpty());
    CHECK (markers::listOf (edit).size() == 3);

    // Each edit is one undo step; ids are never reused after a delete.
    um.beginNewTransaction();
    juce::String outro;
    CHECK (markers::add (edit, 64.0, "Outro", "green", &outro).isEmpty());
    CHECK (outro != chorus);
    um.beginNewTransaction();
    CHECK (markers::rename (edit, outro, "End").isEmpty());
    um.undo();
    CHECK (markers::listOf (edit).back().name == "Outro");
    um.undo();
    CHECK (markers::listOf (edit).size() == 3);
    um.redo();
    CHECK (markers::listOf (edit).back().name == "Outro");
}

TEST_CASE ("markers: keep their beats (and bars) when the tempo changes")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    CHECK (tempo::setBpm (edit, 0, 120.0).isEmpty());
    CHECK (markers::add (edit, 16.0, "Verse", {}).isEmpty());   // bar 5
    CHECK (markers::timeOf (edit, markers::listOf (edit)[0]) == doctest::Approx (8.0));

    CHECK (tempo::setBpm (edit, 0, 60.0).isEmpty());
    CHECK (markers::listOf (edit)[0].beat == doctest::Approx (16.0));
    CHECK (markers::timeOf (edit, markers::listOf (edit)[0]) == doctest::Approx (16.0));

    const auto described = markers::describe (edit);
    REQUIRE (described.size() == 1);
    CHECK ((double) described[0]["time"] == doctest::Approx (16.0));
    CHECK (described[0]["name"].toString() == "Verse");
    CHECK (described[0]["colour"].toString().isEmpty());
}

TEST_CASE ("markers: saved and opened; bad entries dropped; older songs have none")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    CHECK (markers::add (edit, 0.0, "Intro", "teal").isEmpty());
    CHECK (markers::add (edit, 32.0, juce::String::fromUTF8 ("Sabi \xe3\x82\xb5\xe3\x83\x93"), "pink").isEmpty());

    const auto json = format::write (edit, temp.dir);
    REQUIRE (json["markers"].size() == 2);
    CHECK (json["markers"][1]["name"].toString() == juce::String::fromUTF8 ("Sabi \xe3\x82\xb5\xe3\x83\x93"));
    CHECK (json["markers"][1]["colour"].toString() == "pink");

    // Through text, as a song file goes.
    const auto reread = juce::JSON::parse (juce::JSON::toString (json));
    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (reread, reopened->getEdit(), temp.dir, warnings).wasOk());
    CHECK (markers::listOf (reopened->getEdit()) == markers::listOf (edit));

    // Bad entries: no beat, before the start, on top of another, an unknown colour (made the
    // default), a repeated id (given a new one), no name (given one).
    auto bad = reread;
    bad.getDynamicObject()->setProperty ("markers", juce::JSON::parse (R"([
        { "id": "m1", "beat": 8, "name": "A", "colour": "red" },
        { "id": "m1", "beat": 16, "name": "B", "colour": "nope" },
        { "id": "m7", "beat": 16, "name": "On B" },
        { "id": "m2", "name": "No beat" },
        { "id": "m3", "beat": -2, "name": "Before" },
        { "id": "x", "beat": 24 } ])"));
    auto lenient = Project::createUntitled (engine());
    REQUIRE (format::read (bad, lenient->getEdit(), temp.dir, warnings).wasOk());
    const auto kept = markers::listOf (lenient->getEdit());
    REQUIRE (kept.size() == 3);
    CHECK (kept[0].name == "A");
    CHECK (kept[0].colour == "red");
    CHECK (kept[1].name == "B");
    CHECK (kept[1].colour.isEmpty());
    CHECK (kept[1].id != "m1");
    CHECK (kept[2].name == "Marker 1");
    CHECK (kept[2].beat == doctest::Approx (24.0));
    juce::StringArray ids;
    for (const auto& m : kept)
        ids.addIfNotAlreadyThere (m.id);
    CHECK (ids.size() == 3);

    // A song without markers writes none and opens with none.
    auto plain = Project::createUntitled (engine());
    const auto empty = format::write (plain->getEdit(), temp.dir);
    CHECK_FALSE (empty.hasProperty ("markers"));
    auto reopenedPlain = Project::createUntitled (engine());
    REQUIRE (format::read (empty, reopenedPlain->getEdit(), temp.dir, warnings).wasOk());
    CHECK (markers::listOf (reopenedPlain->getEdit()).empty());
}
