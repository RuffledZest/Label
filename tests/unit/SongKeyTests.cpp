// The song's key (daw/SongKey.h): what the pitch view tunes to, saved with the song.
#include "TestHelpers.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/SongKey.h"

using namespace label;
using namespace label::test;

TEST_CASE ("song key: none at first; set, undone, refused when it isn't a key")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& undo = edit.getUndoManager();
    CHECK_FALSE (songkey::keyOf (edit).has_value());
    CHECK (songkey::describe (edit).isVoid());

    undo.beginNewTransaction();
    songkey::setKey (edit, songkey::Key { 9, "Minor" }, &undo);
    REQUIRE (songkey::keyOf (edit).has_value());
    CHECK (*songkey::keyOf (edit) == songkey::Key { 9, "Minor" });
    CHECK ((int) songkey::describe (edit)["root"] == 9);
    CHECK (songkey::describe (edit)["scale"].toString() == "Minor");

    undo.beginNewTransaction();
    songkey::setKey (edit, std::nullopt, &undo);
    CHECK_FALSE (songkey::keyOf (edit).has_value());
    undo.undo();
    CHECK (*songkey::keyOf (edit) == songkey::Key { 9, "Minor" });
    undo.undo();
    CHECK_FALSE (songkey::keyOf (edit).has_value());

    CHECK (songkey::check ({ 12, "Major" }).contains ("0"));
    CHECK (songkey::check ({ -1, "Major" }).isNotEmpty());
    CHECK (songkey::check ({ 0, "Lydian" }).contains ("Major"));
    CHECK (songkey::check ({ 0, "Chromatic" }).isNotEmpty()); // no key is nullopt, not a scale
    songkey::setKey (edit, songkey::Key { 0, "Lydian" }, nullptr);
    CHECK_FALSE (songkey::keyOf (edit).has_value());
    for (const auto& scale : songkey::scales())
        CHECK (songkey::check ({ 4, scale }).isEmpty());
}

TEST_CASE ("song key: saved in project.json and read back; a key this build doesn't know is left out")
{
    auto song = Project::createUntitled (engine());
    songkey::setKey (song->getEdit(), songkey::Key { 2, "Harmonic minor" }, nullptr);
    auto json = format::write (song->getEdit(), {});
    CHECK ((int) json["key"]["root"] == 2);
    CHECK (json["key"]["scale"].toString() == "Harmonic minor");

    auto other = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, other->getEdit(), {}, warnings).wasOk());
    CHECK (warnings.isEmpty());
    REQUIRE (songkey::keyOf (other->getEdit()).has_value());
    CHECK (*songkey::keyOf (other->getEdit()) == songkey::Key { 2, "Harmonic minor" });

    // None: nothing written.
    songkey::setKey (song->getEdit(), std::nullopt, nullptr);
    CHECK_FALSE (format::write (song->getEdit(), {}).hasProperty ("key"));

    // A scale from a later build: the song opens, without the key, saying so.
    json.getDynamicObject()->setProperty ("key", juce::JSON::parse (R"({ "root": 1, "scale": "Dorian" })"));
    auto third = Project::createUntitled (engine());
    warnings.clear();
    REQUIRE (format::read (json, third->getEdit(), {}, warnings).wasOk());
    CHECK_FALSE (songkey::keyOf (third->getEdit()).has_value());
    CHECK (warnings.joinIntoString (" ").contains ("key"));
}
