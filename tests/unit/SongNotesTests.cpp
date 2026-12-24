// The user's notes on a song (engine/daw/SongNotes): undoable, and saved in project.json.
#include "TestHelpers.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/SongNotes.h"

using namespace label;
using namespace label::test;

TEST_CASE ("song notes: set, undone, and the same text again changes nothing")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    juce::UndoManager undo;
    CHECK (songnotes::textOf (edit).isEmpty());

    undo.beginNewTransaction();
    CHECK (songnotes::setText (edit, "Verse: Am F", &undo));
    CHECK_FALSE (songnotes::setText (edit, "Verse: Am F", &undo));
    CHECK (songnotes::textOf (edit) == "Verse: Am F");
    undo.undo();
    CHECK (songnotes::textOf (edit).isEmpty());

    songnotes::setText (edit, juce::String::repeatedString ("a", songnotes::maxLength + 10), nullptr);
    CHECK (songnotes::textOf (edit).length() == songnotes::maxLength);
}

TEST_CASE ("song notes: saved with the song as they were typed, and absent when there are none")
{
    const auto text = juce::String::fromUTF8 ("Chorus: \"higher\"\n\n\t- \xe3\x82\xb5\xe3\x83\x93 louder\n");
    auto song = Project::createUntitled (engine());
    CHECK_FALSE (format::write (song->getEdit(), {}).hasProperty ("notes"));
    songnotes::setText (song->getEdit(), text, nullptr);

    // Through text, as the file has it.
    const auto json = juce::JSON::parse (juce::JSON::toString (format::write (song->getEdit(), {})));
    auto other = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, other->getEdit(), {}, warnings).wasOk());
    CHECK (warnings.isEmpty());
    CHECK (songnotes::textOf (other->getEdit()) == text);
}
