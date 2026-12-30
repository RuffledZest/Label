// The AI assistant's tools (engine/ai/Tools, docs/plan-ai.md step 1): the catalogue providers read,
// and how each call becomes the commands Label's UI sends. A fake Session keeps a small song and
// records the commands; the real Session is checked end to end (tests/e2e/ai-tools-test.mjs).
#include "TestHelpers.h"

#include "ai/Tools.h"
#include "ai/Harness.h"
#include "ai/SongTime.h"
#include "ai/SoundReport.h"
#include "daw/Effects.h"
#include "daw/Instruments.h"

#include <set>

using namespace label;

namespace
{
    juce::var json (const char* text)    { return juce::JSON::parse (juce::String::fromUTF8 (text)); }

    struct FakeSession final : ai::Commands
    {
        // 120 BPM: a beat is half a second.
        juce::var song = json (R"({ "bpm": 120, "timeSignature": [4, 4], "end": 8,
            "master": { "volumeDb": 0, "plugins": [] },
            "tracks": [
              { "id": "t1", "name": "Piano", "kind": "instrument", "volumeDb": -3, "pan": 0, "mute": false, "solo": false,
                "plugins": [ { "id": "p1", "name": "Reverb", "enabled": true,
                               "params": [ { "id": "wet", "name": "Wet", "value": 0.3, "min": 0, "max": 1, "text": "30%" } ] } ],
                "sends": [],
                "clips": [ { "id": "c1", "kind": "midi", "name": "Chords", "start": 2, "length": 4,
                             "notes": [ { "pitch": 60, "start": 0, "length": 1, "velocity": 90 } ] } ] },
              { "id": "t2", "name": "Vocal", "kind": "vocal", "volumeDb": 0, "pan": 0, "mute": false, "solo": false,
                "plugins": [], "sends": [], "vocal": { "voice": { "name": "Teto" }, "language": "ja" },
                "clips": [ { "id": "c2", "kind": "midi", "name": "Verse", "start": 0, "length": 2,
                             "notes": [ { "pitch": 69, "start": 0, "length": 1, "velocity": 100, "lyric": "さ", "vibratoDepth": 0.4, "glide": 0.05 },
                                        { "pitch": 71, "start": 1, "length": 1, "velocity": 100, "lyric": "く" } ] } ] } ] })");

        std::vector<juce::var> sent;   // every command but project.state
        juce::String voices = "[]";    // what "vocal.voices" lists
        juce::String refusal = "That track no longer exists.";
        juce::String refuse;           // a command type that fails, as Session would
        std::map<juce::String, const char*> replies { { "plugin.params", R"({ "ok": true, "matching": 1, "params": [ { "id": "wet", "name": "Wet", "value": 0.3, "min": 0, "max": 1, "text": "30%" } ] })" } };
        int nextId = 10;

        juce::var send (const juce::var& command) override
        {
            const auto type = command["type"].toString();
            if (type == "project.state")
                return json (("{ \"ok\": true, \"state\": " + juce::JSON::toString (song, true) + " }").toRawUTF8());

            sent.push_back (command);

            if (type == "vocal.voices")
                return json (("{ \"ok\": true, \"voices\": " + voices + " }").toRawUTF8());

            if (type == refuse)
                return json (("{ \"ok\": false, \"error\": \"" + refusal + "\" }").toRawUTF8());

            if (replies.count (type) > 0)
                return json (replies[type]);

            auto reply = json (R"({ "ok": true })");
            if (type == "track.add" || type == "clip.addMidi" || type == "plugin.add" || type == "send.add")
                reply.getDynamicObject()->setProperty ("id", "n" + juce::String (nextId++));
            if (type == "send.add")
                reply.getDynamicObject()->setProperty ("busId", "bus" + juce::String (nextId++));
            return reply;
        }

        const juce::var& last() const    { return sent.back(); }
    };
}

TEST_CASE ("AI: a drum track's notes don't count towards the song's key and chords")
{
    const auto song = json (R"({ "bpm": 120, "timeSignature": [4, 4], "end": 4, "tracks": [
        { "kind": "instrument", "plugins": [ { "type": "4osc" } ], "clips": [ { "start": 0, "length": 2, "notes": [ { "pitch": 63, "start": 0, "length": 1, "velocity": 100 } ] } ] },
        { "kind": "instrument", "plugins": [ { "type": "labelDrums" } ], "clips": [ { "start": 0, "length": 2, "notes": [ { "pitch": 42, "start": 0, "length": 1, "velocity": 100 } ] } ] },
        { "kind": "instrument", "plugins": [], "clips": [ { "start": 2, "length": 2, "notes": [ { "pitch": 65, "start": 0, "length": 1, "velocity": 100 } ] },
            { "start": 2, "length": 2, "muted": true, "notes": [ { "pitch": 66, "start": 0, "length": 1, "velocity": 100 } ] } ] } ] })");
    const auto notes = ai::songNotes (song, true);
    REQUIRE (notes.size() == 2); // nor do a muted clip's
    CHECK (notes[0].pitch == 63);
    CHECK (notes[1].pitch == 65); // a track with no instrument counts
}

TEST_CASE ("AI tools: every tool has a name, a description and an object schema whose required fields exist")
{
    std::set<juce::String> names;

    for (const auto& tool : ai::tools())
    {
        CAPTURE (tool.name);
        CHECK (tool.name.isNotEmpty());
        CHECK (tool.name.containsOnly ("abcdefghijklmnopqrstuvwxyz_"));
        CHECK (names.insert (tool.name).second);
        CHECK (tool.description.length() > 10);
        CHECK (tool.input["type"].toString() == "object");
        REQUIRE (tool.input["properties"].isObject());
        REQUIRE (tool.input["required"].isArray());

        for (const auto& r : *tool.input["required"].getArray())
            CHECK (tool.input["properties"].hasProperty (r.toString()));
    }

    CHECK (names.count ("get_song") == 1);
    CHECK (names.count ("set_notes") == 1);
    // Nothing outside the song: no files, no settings, no plugin scanning.
    for (const auto& n : names)
        CHECK_FALSE ((n.contains ("file") || n.contains ("save") || n.contains ("open") || n.contains ("export") || n.contains ("scan")));

    // As providers get it: one JSON list.
    const auto described = ai::describeTools();
    REQUIRE (described.isArray());
    CHECK (described.size() == (int) ai::tools().size());
    CHECK (described[0]["input_schema"]["type"].toString() == "object");
}

TEST_CASE ("AI tools: every sound and effect Label has is offered")
{
    const auto offered = [] (const char* toolName, const char* argument)
    {
        juce::StringArray ids;
        for (const auto& tool : ai::tools())
            if (tool.name == toolName)
                for (const auto& id : *tool.input["properties"][argument]["enum"].getArray())
                    ids.add (id.toString());
        ids.sort (false);
        return ids.joinIntoString (" ");
    };

    juce::StringArray sounds, effects;
    for (const auto& p : instruments::presets())
        if (juce::String (p.id) != "sampler") // silent until the user gives it a file
            sounds.add (p.id);
    for (const auto& e : effects::list())
        effects.add (e.id);
    sounds.sort (false);
    effects.sort (false);

    CHECK (offered ("add_track", "preset") == sounds.joinIntoString (" "));
    CHECK (offered ("set_sound", "sound") == sounds.joinIntoString (" "));
    CHECK (offered ("add_effect", "effect") == effects.joinIntoString (" "));
}

TEST_CASE ("AI tools: set_sound changes a track's sound")
{
    FakeSession session;
    ai::ToolRunner runner (session);
    CHECK ((bool) runner.run ("set_sound", json (R"({ "track_id": "t1", "sound": "harp" })"))["ok"]);
    REQUIRE (session.sent.size() == 1);
    CHECK (session.last()["type"].toString() == "track.setInstrument");
    CHECK (session.last()["id"].toString() == "t1");
    CHECK (session.last()["preset"].toString() == "harp");
    CHECK_FALSE ((bool) runner.run ("set_sound", json (R"({ "track_id": "gone", "sound": "harp" })"))["ok"]);
    CHECK (session.sent.size() == 1);
}

TEST_CASE ("AI tools: get_song gives positions in beats, effects, voices and lyrics")
{
    FakeSession session;
    ai::ToolRunner runner (session);
    const auto song = runner.run ("get_song", {});

    CHECK ((bool) song["ok"]);
    CHECK ((double) song["bpm"] == 120.0);
    CHECK ((int) song["beats_per_bar"] == 4);
    CHECK ((double) song["length_beats"] == doctest::Approx (16.0));

    const auto& piano = song["tracks"][0];
    CHECK (piano["id"].toString() == "t1");
    CHECK ((double) piano["clips"][0]["start_beat"] == doctest::Approx (4.0));    // 2 s at 120 BPM
    CHECK ((double) piano["clips"][0]["length_beats"] == doctest::Approx (8.0));
    CHECK ((int) piano["clips"][0]["notes"] == 1);
    CHECK (piano["plugins"][0]["name"].toString() == "Reverb");

    const auto& vocal = song["tracks"][1];
    CHECK (vocal["voice"].toString() == "Teto");
    CHECK (vocal["language"].toString() == "ja");
    CHECK (vocal["clips"][0]["lyrics"].toString() == "さ く");
    CHECK (session.sent.empty()); // reading changes nothing
}

TEST_CASE ("AI tools: a clip is placed in beats, and notes grow the clip and keep their lyrics")
{
    FakeSession session;
    ai::ToolRunner runner (session);

    const auto added = runner.run ("add_midi_clip", json (R"({ "track_id": "t1", "start_beat": 8, "length_beats": 4 })"));
    REQUIRE ((bool) added["ok"]);
    CHECK (session.last()["type"].toString() == "clip.addMidi");
    CHECK ((double) session.last()["start"] == doctest::Approx (4.0));   // 8 beats = 4 s
    CHECK ((double) session.last()["length"] == doctest::Approx (2.0));
    CHECK (runner.made().contains (added["clip_id"].toString()));

    // c2 is 2 s (4 beats) long; notes to beat 6 make it 3 s.
    const auto set = runner.run ("set_notes", json (R"({ "clip_id": "c2", "notes": [
        { "pitch": 69, "start": 0, "length": 2, "lyric": "ら" }, { "pitch": 72, "start": 4, "length": 2, "velocity": 80 } ] })"));
    REQUIRE ((bool) set["ok"]);
    const auto& command = session.last();
    CHECK (command["type"].toString() == "clip.setNotes");
    CHECK ((double) command["length"] == doctest::Approx (3.0));
    CHECK ((int) command["notes"][0]["velocity"] == 100);   // the default
    CHECK (command["notes"][0]["lyric"].toString() == "ら");
    CHECK ((int) command["notes"][1]["velocity"] == 80);

    // Notes inside the clip leave its length alone.
    runner.run ("set_notes", json (R"({ "clip_id": "c2", "notes": [ { "pitch": 60, "start": 0, "length": 1 } ] })"));
    CHECK_FALSE (session.last().hasProperty ("length"));
}

TEST_CASE ("AI tools: bad arguments are refused with a reason, and nothing is sent")
{
    FakeSession session;
    ai::ToolRunner runner (session);

    const auto pitch = runner.run ("set_notes", json (R"({ "clip_id": "c1", "notes": [ { "pitch": 200, "start": 0, "length": 1 } ] })"));
    CHECK_FALSE ((bool) pitch["ok"]);
    CHECK (pitch["error"].toString().contains ("pitch"));

    const auto track = runner.run ("set_volume", json (R"({ "track_id": "nope", "db": -6 })"));
    CHECK_FALSE ((bool) track["ok"]);
    CHECK (track["error"].toString().contains ("get_song"));

    CHECK_FALSE ((bool) runner.run ("set_tempo", json (R"({ "bpm": 1000 })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("set_tempo", json (R"({ "bpm": "fast" })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("set_effect_param", json (R"({ "effect_id": "p1", "param": "wet", "value": 5 })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("set_effect_param", json (R"({ "effect_id": "p1", "param": "nope", "value": 0.5 })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("format_disk", {})["ok"]);
    CHECK (session.sent.empty());

    // A command Label refuses comes back as the tool's error.
    session.refuse = "track.setMute";
    const auto refused = runner.run ("set_mute", json (R"({ "track_id": "t1", "on": true })"));
    CHECK_FALSE ((bool) refused["ok"]);
    CHECK (refused["error"].toString() == "That track no longer exists.");
}

TEST_CASE ("AI tools: list_voices names the user's voices, and set_voice chooses only from them")
{
    FakeSession session;
    ai::ToolRunner runner (session);

    const auto none = runner.run ("set_voice", json (R"({ "track_id": "t2", "voice": "Teto" })"));
    CHECK_FALSE ((bool) none["ok"]);
    CHECK (none["error"].toString().contains ("no voices"));

    session.voices = R"([ { "path": "C:/Voices/Teto", "name": "Teto", "kind": "utau" },
                          { "path": "C:/Voices/Teto DS", "name": "Teto", "kind": "diffsinger" },
                          { "path": "C:/Voices/Rei", "name": "Adachi Rei", "kind": "diffsinger" } ])";

    const auto listed = runner.run ("list_voices", json ("{}"));
    REQUIRE (listed["voices"].size() == 3);
    CHECK (listed["voices"][0]["name"].toString() == "Adachi Rei");
    CHECK (listed["voices"][1]["name"].toString() == "Teto");
    CHECK (listed["voices"][2]["name"].toString() == "Teto (2)"); // two of a name can be told apart
    CHECK_FALSE (juce::JSON::toString (listed).contains ("C:/")); // no folders of the user's

    CHECK ((bool) runner.run ("set_voice", json (R"({ "track_id": "t2", "voice": "adachi rei" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "vocal.setVoice");
    CHECK (session.last()["trackId"].toString() == "t2");
    CHECK (session.last()["path"].toString() == "C:/Voices/Rei");

    CHECK ((bool) runner.run ("set_voice", json (R"j({ "track_id": "t2", "voice": "Teto (2)" })j"))["ok"]);
    CHECK (session.last()["path"].toString() == "C:/Voices/Teto DS");

    for (const auto* bad : { R"({ "track_id": "t2", "voice": "C:/Voices/Rei" })", // a folder isn't a name
                             R"({ "track_id": "t1", "voice": "Adachi Rei" })" })  // a piano doesn't sing
    {
        CAPTURE (bad);
        CHECK_FALSE ((bool) runner.run ("set_voice", json (bad))["ok"]);
        CHECK (session.last()["path"].toString() != "C:/Voices/Rei");
    }

    // Label's own error names the folder: the agent gets the voice's name only.
    session.refuse = "vocal.setVoice";
    session.refusal = "There's no voice at C:/Voices/Rei any more.";
    const auto gone = runner.run ("set_voice", json (R"({ "track_id": "t2", "voice": "Adachi Rei" })"));
    CHECK_FALSE ((bool) gone["ok"]);
    CHECK (gone["error"].toString().contains ("Adachi Rei"));
    CHECK_FALSE (gone["error"].toString().contains ("C:/"));
}

TEST_CASE ("AI tools: deleting the user's own track or clip needs their OK; the AI's own work doesn't")
{
    FakeSession session;
    ai::ToolRunner runner (session);

    // No one to ask: refused, saying it needs confirmation.
    const auto refused = runner.run ("delete_track", json (R"({ "track_id": "t1" })"));
    CHECK_FALSE ((bool) refused["ok"]);
    CHECK ((bool) refused["needsConfirmation"]);
    CHECK (session.sent.empty());

    // A track this turn made goes without asking.
    const auto made = runner.run ("add_track", json (R"({ "kind": "instrument", "preset": "bass", "name": "Bass" })"));
    REQUIRE ((bool) made["ok"]);
    CHECK (session.sent[0]["preset"].toString() == "bass");
    CHECK (session.sent[1]["type"].toString() == "track.rename");
    session.song["tracks"].getArray()->add (json ((R"({ "id": ")" + made["track_id"].toString() + R"(", "name": "Bass", "clips": [] })").toRawUTF8()));
    CHECK ((bool) runner.run ("delete_track", json (("{ \"track_id\": \"" + made["track_id"].toString() + "\" }").toRawUTF8()))["ok"]);

    // The user said yes / no.
    juce::String asked;
    runner.confirmDelete = [&] (const juce::String& what) { asked = what; return false; };
    CHECK_FALSE ((bool) runner.run ("delete_clip", json (R"({ "clip_id": "c1" })"))["ok"]);
    CHECK (asked.contains ("Chords"));
    runner.confirmDelete = [] (const juce::String&) { return true; };
    CHECK ((bool) runner.run ("delete_clip", json (R"({ "clip_id": "c1" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "clip.delete");
}

TEST_CASE ("AI tools: folders show in get_song, and deleting one names the tracks it takes along")
{
    FakeSession session;
    auto* tracks = session.song["tracks"].getArray();
    tracks->insert (0, json (R"({ "id": "f1", "name": "Keys Group", "kind": "folder", "parent": null, "volumeDb": -6, "pan": 0,
                                  "mute": false, "solo": false, "plugins": [], "sends": [], "clips": [] })"));
    (*tracks)[1].getDynamicObject()->setProperty ("parent", "f1"); // Piano is in it
    ai::ToolRunner runner (session);

    const auto song = runner.run ("get_song", {});
    REQUIRE ((bool) song["ok"]);
    const auto& listed = song["tracks"];
    CHECK (listed[0]["kind"].toString() == "folder");
    CHECK (listed[1]["in_folder"].toString() == "f1");
    CHECK_FALSE (listed[2].hasProperty ("in_folder")); // Vocal, at the top level
    CHECK_FALSE ((bool) song["ripple"]); // the song's Ripple switch (arranging step 5), off here

    juce::String asked;
    runner.confirmDelete = [&] (const juce::String& what) { asked = what; return false; };
    CHECK_FALSE ((bool) runner.run ("delete_track", json (R"({ "track_id": "f1" })"))["ok"]);
    CHECK (asked.contains ("folder \"Keys Group\""));
    CHECK (asked.contains ("\"Piano\""));
}

TEST_CASE ("AI tools: folders and track order: add_folder, move_track, unpack_folder, set_track_colour")
{
    FakeSession session;
    auto* tracks = session.song["tracks"].getArray();
    tracks->add (json (R"({ "id": "f1", "name": "Keys Group", "kind": "folder", "volumeDb": 0, "pan": 0, "colour": "#4f9dde",
                            "mute": false, "solo": false, "plugins": [], "sends": [], "clips": [] })"));
    ai::ToolRunner runner (session);

    // get_song shows each track's colour.
    CHECK (runner.run ("get_song", {})["tracks"][2]["colour"].toString() == "#4f9dde");

    // A folder holding two tracks, in the order given, named after it is made; the AI made it.
    const auto made = runner.run ("add_folder", json (R"({ "name": "Band", "track_ids": ["t2", "t1"] })"));
    REQUIRE ((bool) made["ok"]);
    REQUIRE (session.sent.size() == 2);
    CHECK (session.sent[0]["type"].toString() == "track.add");
    CHECK (session.sent[0]["kind"].toString() == "folder");
    CHECK (session.sent[0]["tracks"].size() == 2);
    CHECK (session.sent[0]["tracks"][0].toString() == "t2");
    CHECK (session.sent[1]["type"].toString() == "track.rename");
    CHECK (session.sent[1]["name"].toString() == "Band");
    CHECK (runner.made().contains (made["folder_id"].toString()));

    // An empty folder at the end: no "tracks", no rename.
    session.sent.clear();
    CHECK ((bool) runner.run ("add_folder", json ("{}"))["ok"]);
    CHECK (session.sent.size() == 1);
    CHECK_FALSE (session.sent[0].hasProperty ("tracks"));

    // A folder can't be put in one, and an unknown id says so; nothing is sent.
    session.sent.clear();
    CHECK_FALSE ((bool) runner.run ("add_folder", json (R"({ "track_ids": ["f1"] })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("add_folder", json (R"({ "track_ids": ["nope"] })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("add_folder", json (R"({ "track_ids": "t1" })"))["ok"]);
    CHECK (session.sent.empty());
    // null is "not given": an empty folder.
    CHECK ((bool) runner.run ("add_folder", json (R"({ "track_ids": null })"))["ok"]);
    REQUIRE (session.sent.size() == 1);
    CHECK_FALSE (session.sent[0].hasProperty ("tracks"));
    session.sent.clear();

    // move_track: in front of a track, into a folder, or to the end.
    CHECK ((bool) runner.run ("move_track", json (R"({ "track_id": "t2", "before_track_id": "t1" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "track.move");
    CHECK (session.last()["before"].toString() == "t1");
    CHECK_FALSE (session.last().hasProperty ("into"));
    CHECK ((bool) runner.run ("move_track", json (R"({ "track_id": "t1", "into_folder_id": "f1" })"))["ok"]);
    CHECK (session.last()["into"].toString() == "f1");
    CHECK (session.last()["before"].toString().isEmpty());
    CHECK ((bool) runner.run ("move_track", json (R"({ "track_id": "t1" })"))["ok"]);
    CHECK (session.last()["before"].toString().isEmpty());
    CHECK_FALSE (session.last().hasProperty ("into"));

    // Refused: into something that isn't a folder, or both places at once.
    const auto count = session.sent.size();
    const auto notFolder = runner.run ("move_track", json (R"({ "track_id": "t1", "into_folder_id": "t2" })"));
    CHECK_FALSE ((bool) notFolder["ok"]);
    CHECK (notFolder["error"].toString().contains ("isn't a folder"));
    CHECK_FALSE ((bool) runner.run ("move_track", json (R"({ "track_id": "t1", "into_folder_id": "f1", "before_track_id": "t2" })"))["ok"]);
    CHECK (session.sent.size() == count);

    // Unpacking the user's folder asks first; with their OK it becomes folder.unpack.
    juce::String asked;
    runner.confirmDelete = [&] (const juce::String& what) { asked = what; return false; };
    const auto declined = runner.run ("unpack_folder", json (R"({ "folder_id": "f1" })"));
    CHECK_FALSE ((bool) declined["ok"]);
    CHECK (asked.contains ("folder \"Keys Group\""));
    CHECK (declined["error"].toString().startsWith ("The user didn't agree to unpack "));
    CHECK (session.sent.size() == count);
    // A track isn't a folder: refused before anyone is asked.
    asked.clear();
    const auto notAFolder = runner.run ("unpack_folder", json (R"({ "folder_id": "t1" })"));
    CHECK_FALSE ((bool) notAFolder["ok"]);
    CHECK (notAFolder["error"].toString().contains ("isn't a folder"));
    CHECK (asked.isEmpty());
    // With no one to ask, the refusal says what it would have asked (the chat panel's question).
    runner.confirmDelete = nullptr;
    const auto unasked = runner.run ("unpack_folder", json (R"({ "folder_id": "f1" })"));
    CHECK ((bool) unasked["needsConfirmation"]);
    CHECK (unasked["confirm"]["verb"].toString() == "unpack");
    CHECK (unasked["confirm"]["what"].toString() == "the folder \"Keys Group\" (its tracks stay)");
    CHECK (session.sent.size() == count);
    runner.confirmDelete = [] (const juce::String&) { return true; };
    CHECK ((bool) runner.run ("unpack_folder", json (R"({ "folder_id": "f1" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "folder.unpack");
    CHECK (session.last()["id"].toString() == "f1");

    // A folder this turn made goes without asking.
    const auto own = runner.run ("add_folder", json ("{}"));
    REQUIRE ((bool) own["ok"]);
    const auto ownId = own["folder_id"].toString();
    const auto ownEntry = R"({ "id": ")" + ownId.toStdString() + R"(", "name": "Folder 2", "kind": "folder", "volumeDb": 0, "pan": 0,
                            "colour": "#4f9dde", "mute": false, "solo": false, "plugins": [], "sends": [], "clips": [] })";
    tracks->add (json (ownEntry.c_str()));
    asked.clear();
    runner.confirmDelete = [&] (const juce::String& what) { asked = what; return false; };
    const auto ownUnpack = R"({ "folder_id": ")" + ownId.toStdString() + R"(" })";
    CHECK ((bool) runner.run ("unpack_folder", json (ownUnpack.c_str()))["ok"]);
    CHECK (asked.isEmpty());
    CHECK (session.last()["type"].toString() == "folder.unpack");
    CHECK (session.last()["id"].toString() == ownId);

    CHECK ((bool) runner.run ("set_track_colour", json (R"({ "track_id": "t1", "colour": "#e0457b" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "track.setColour");
    CHECK (session.last()["colour"].toString() == "#e0457b");
}

TEST_CASE ("AI tools: the user's own plugins can be listed, added and set by what a control should read")
{
    FakeSession session;
    session.replies["plugins.list"] = R"({ "ok": true, "plugins": [
        { "id": "V-comp", "name": "Big Squeeze", "vendor": "Acme", "instrument": false },
        { "id": "V-synth", "name": "Wobble", "vendor": "Acme", "instrument": true } ] })";
    session.replies["plugin.setShown"] = R"({ "ok": true, "value": 0.41, "shown": "-12.0 dB", "automated": true })";
    session.song["tracks"][0]["plugins"].getArray()->add (json (R"({ "id": "p2", "name": "Big Squeeze", "enabled": true, "external": true, "params": [] })"));
    session.song["tracks"][0]["plugins"].getArray()->add (json (R"({ "id": "p3", "name": "Gone", "enabled": true, "external": true, "absent": true, "params": [] })"));
    session.song["tracks"][0]["plugins"].getArray()->add (json (R"({ "id": "p4", "name": "Shaky", "enabled": true, "external": true, "crashed": true, "params": [] })"));
    ai::ToolRunner runner (session);

    const auto listed = runner.run ("list_plugins", json (R"({ "find": "acme w" })"));
    CHECK ((int) listed["matching"] == 1);
    CHECK (listed["plugins"][0]["plugin_id"].toString() == "V-synth");
    CHECK (listed["plugins"][0]["kind"].toString() == "instrument");

    CHECK ((bool) runner.run ("add_effect", json (R"({ "track_id": "t1", "plugin_id": "V-comp" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "plugin.add");
    CHECK (session.last()["plugin"].toString() == "V-comp");
    CHECK ((bool) runner.run ("set_sound", json (R"({ "track_id": "t1", "plugin_id": "V-synth" })"))["ok"]);
    CHECK (session.last()["plugin"].toString() == "V-synth");

    // An instrument isn't an effect, nor the other way round, and made-up ids go nowhere.
    CHECK (runner.run ("add_effect", json (R"({ "track_id": "t1", "plugin_id": "V-synth" })"))["error"].toString().contains ("set_sound"));
    CHECK (runner.run ("set_sound", json (R"({ "track_id": "t1", "plugin_id": "V-comp" })"))["error"].toString().contains ("add_effect"));
    CHECK (runner.run ("add_effect", json (R"({ "track_id": "t1", "plugin_id": "nope" })"))["error"].toString().contains ("list_plugins"));

    CHECK ((bool) runner.run ("get_effect", json (R"({ "effect_id": "p2", "find": "thresh", "first": 40 })"))["ok"]);
    CHECK (session.last()["find"].toString() == "thresh");
    CHECK ((int) session.last()["first"] == 40);

    const auto set = runner.run ("set_effect_param", json (R"({ "effect_id": "p2", "param": "7", "shown": "-12 dB" })"));
    CHECK (session.last()["type"].toString() == "plugin.setShown");
    CHECK (set["shown"].toString() == "-12.0 dB");
    CHECK (set["note"].toString().contains ("automation"));

    // By value: 0 to 1, whatever the parameter.
    CHECK ((bool) runner.run ("set_effect_param", json (R"({ "effect_id": "p2", "param": "7", "value": 0.4 })"))["ok"]);
    CHECK (session.last()["type"].toString() == "plugin.setParam");
    CHECK_FALSE ((bool) runner.run ("set_effect_param", json (R"({ "effect_id": "p2", "param": "7", "value": 12 })"))["ok"]);

    CHECK (runner.run ("get_effect", json (R"({ "effect_id": "p3" })"))["error"].toString().contains ("isn't on this computer"));
    CHECK (runner.run ("set_effect_param", json (R"({ "effect_id": "p4", "param": "1", "shown": "5" })"))["error"].toString().contains ("crashed"));
}

TEST_CASE ("AI tools: mixing, effects, sends and playback become Label's commands")
{
    FakeSession session;
    ai::ToolRunner runner (session);

    CHECK ((bool) runner.run ("set_volume", json (R"({ "track_id": "master", "db": -2 })"))["ok"]);
    CHECK (session.last()["type"].toString() == "master.setVolume");

    CHECK ((bool) runner.run ("set_pan", json (R"({ "track_id": "t1", "pan": -0.5 })"))["ok"]);
    CHECK ((double) session.last()["pan"] == doctest::Approx (-0.5));

    const auto effect = runner.run ("add_effect", json (R"({ "track_id": "t2", "effect": "reverb" })"));
    CHECK ((bool) effect["ok"]);
    CHECK (session.last()["target"].toString() == "t2");

    const auto params = runner.run ("get_effect", json (R"({ "effect_id": "p1" })"));
    CHECK (params["params"][0]["id"].toString() == "wet");
    CHECK ((bool) runner.run ("set_effect_param", json (R"({ "effect_id": "p1", "param": "wet", "value": 0.5 })"))["ok"]);
    CHECK (session.last()["type"].toString() == "plugin.setParam");

    const auto send = runner.run ("add_send", json (R"({ "track_id": "t2" })"));
    CHECK ((bool) send["ok"]);
    CHECK ((bool) session.last()["newBus"]);
    CHECK (runner.made().contains (send["bus_id"].toString()));   // the new bus is the AI's own

    CHECK ((bool) runner.run ("set_output", json (R"({ "track_id": "t2" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "track.setOutput");
    CHECK ((bool) session.last()["newBus"]);
    CHECK ((bool) runner.run ("set_output", json (R"({ "track_id": "t2", "bus_id": "master" })"))["ok"]);
    CHECK_FALSE (session.last().hasProperty ("newBus"));
    CHECK (session.last()["busId"].toString().isEmpty());

    CHECK ((bool) runner.run ("play", json (R"({ "from_beat": 8 })"))["ok"]);
    CHECK (session.sent[session.sent.size() - 2]["type"].toString() == "transport.seek");
    CHECK ((double) session.sent[session.sent.size() - 2]["time"] == doctest::Approx (4.0));
    CHECK (session.last()["type"].toString() == "transport.play");
}

TEST_CASE ("AI tools: edit_notes changes only what it names; lyrics and how notes are sung stay")
{
    FakeSession session;
    ai::ToolRunner runner (session);

    const auto r = runner.run ("edit_notes", json (R"({ "clip_id": "c2", "change": [ { "index": 0, "pitch": 71 } ], "remove": [ 1 ],
        "add": [ { "pitch": 72, "start": 4, "length": 2, "lyric": "ら" } ] })"));
    REQUIRE ((bool) r["ok"]);
    CHECK ((int) r["changed"] == 1);
    CHECK ((int) r["removed"] == 1);
    CHECK ((int) r["added"] == 1);

    const auto& notes = session.last()["notes"];
    REQUIRE (notes.size() == 2);
    CHECK ((int) notes[0]["pitch"] == 71);
    CHECK (notes[0]["lyric"].toString() == juce::String::fromUTF8 ("さ"));          // kept
    CHECK ((double) notes[0]["vibratoDepth"] == doctest::Approx (0.4));             // kept
    CHECK ((double) notes[0]["glide"] == doctest::Approx (0.05));                   // kept
    CHECK (notes[1]["lyric"].toString() == juce::String::fromUTF8 ("ら"));
    CHECK ((double) session.last()["length"] == doctest::Approx (3.0));             // 4 beats long; grows to 6 (3 s)

    // A stale index is refused, nothing sent.
    const auto sent = session.sent.size();
    CHECK_FALSE ((bool) runner.run ("edit_notes", json (R"({ "clip_id": "c2", "change": [ { "index": 9, "pitch": 60 } ] })"))["ok"]);
    CHECK (session.sent.size() == sent);
}

TEST_CASE ("AI tools: transform_notes does the maths in key, on what it's aimed at, and keeps the rest")
{
    FakeSession session;
    ai::ToolRunner runner (session);

    // Up a third in C major: A4 -> C5, B4 -> D5 (scale steps), lyrics and vibrato kept.
    auto r = runner.run ("transform_notes", json (R"({ "clip_ids": ["c2"], "scale_steps": 2, "key": "C major" })"));
    REQUIRE ((bool) r["ok"]);
    CHECK ((int) r["notes_changed"] == 2);
    CHECK (r["key"].toString() == "C major");
    auto notes = session.last()["notes"];
    CHECK ((int) notes[0]["pitch"] == 72);
    CHECK ((int) notes[1]["pitch"] == 74);
    CHECK (notes[0]["lyric"].toString() == juce::String::fromUTF8 ("さ"));
    CHECK ((double) notes[0]["vibratoDepth"] == doctest::Approx (0.4));

    // Softer, only from bar 1 to bar 1 of the vocal (both notes start in bar 1).
    runner.run ("transform_notes", json (R"({ "clip_ids": ["c2"], "from_bar": 1, "to_bar": 1, "velocity_scale": 0.5 })"));
    CHECK ((int) session.last()["notes"][0]["velocity"] == 50);

    // A bar range that holds none of its notes changes nothing and sends nothing.
    const auto sent = session.sent.size();
    r = runner.run ("transform_notes", json (R"({ "clip_ids": ["c2"], "from_bar": 3, "velocity_add": 10 })"));
    CHECK ((int) r["notes_changed"] == 0);
    CHECK (session.sent.size() == sent);

    // Quantize on the song's grid: c1 starts at beat 4; a note at 0.1 into it goes to 0.
    session.song["tracks"][0]["clips"][0]["notes"][0].getDynamicObject()->setProperty ("start", 0.1);
    runner.run ("transform_notes", json (R"({ "track_ids": ["t1"], "quantize_grid": 0.25 })"));
    CHECK ((double) session.last()["notes"][0]["start"] == doctest::Approx (0.0));

    // With swing: song beat 4.26 is nearest line 17 (an off-beat 16th), played a third of a step late.
    session.song["tracks"][0]["clips"][0]["notes"][0].getDynamicObject()->setProperty ("start", 0.26);
    runner.run ("transform_notes", json (R"({ "track_ids": ["t1"], "quantize_grid": 0.25, "quantize_swing": 1 })"));
    CHECK ((double) session.last()["notes"][0]["start"] == doctest::Approx (0.25 + 0.25 / 3));
    CHECK_FALSE ((bool) runner.run ("transform_notes", json (R"({ "track_ids": ["t1"], "quantize_grid": 0.25, "quantize_swing": 2 })"))["ok"]);

    // Earlier than the clip's start: held at its start, and said so.
    r = runner.run ("transform_notes", json (R"({ "clip_ids": ["c1"], "shift_beats": -2 })"));
    CHECK (r["warnings"].toString().contains ("before the clip's start"));

    // Legato: each note lasts until the next one.
    runner.run ("transform_notes", json (R"({ "clip_ids": ["c2"], "length_scale": 0.5 })"));
    session.song["tracks"][1]["clips"][0]["notes"][0].getDynamicObject()->setProperty ("length", 0.5);
    runner.run ("transform_notes", json (R"({ "clip_ids": ["c2"], "legato": true })"));
    CHECK ((double) session.last()["notes"][0]["length"] == doctest::Approx (1.0));

    // The user's selection.
    CHECK_FALSE ((bool) runner.run ("transform_notes", json (R"({ "selection": true, "transpose_semitones": 12 })"))["ok"]);
    runner.focus.selectedClips.add ("c1");
    r = runner.run ("transform_notes", json (R"({ "selection": true, "transpose_semitones": 12 })"));
    CHECK ((bool) r["ok"]);
    CHECK (r["clips"][0]["clip_id"].toString() == "c1");
    CHECK ((int) session.last()["notes"][0]["pitch"] == 72);

    // Nothing named, or nothing to do: refused with how to say it.
    CHECK (runner.run ("transform_notes", json (R"({ "velocity_add": 5 })"))["error"].toString().contains ("Say which notes"));
    CHECK (runner.run ("transform_notes", json (R"({ "clip_ids": ["c1"] })"))["error"].toString().contains ("Say what to change"));
    CHECK (runner.run ("transform_notes", json (R"({ "clip_ids": ["c1"], "keep_in_key": true, "key": "H dorian" })"))["error"].toString().contains ("isn't a key"));
}

TEST_CASE ("AI tools: analyze_clip and duplicate_bars")
{
    FakeSession session;
    ai::ToolRunner runner (session);

    const auto a = runner.run ("analyze_clip", json (R"({ "clip_id": "c2" })"));
    REQUIRE ((bool) a["ok"]);
    CHECK ((int) a["notes"] == 2);
    CHECK (a["range"].toString() == "A4-B4");
    CHECK (a["grid"].toString() == "quarter notes");
    CHECK (a["lyrics"].toString() == juce::String::fromUTF8 ("さ く"));
    CHECK (a["bars"].toString() == "bar 1");
    CHECK (a["key"].isString());
    CHECK (a["drums"].isVoid());

    // On a drum track the pitches are drums: no key, chords or range made of them.
    {
        FakeSession beat;
        beat.song["tracks"][0]["plugins"].getArray()->add (json (R"({ "id": "p2", "name": "Drums", "type": "labelDrums", "enabled": true, "params": [] })"));
        ai::ToolRunner onDrums (beat);
        const auto d = onDrums.run ("analyze_clip", json (R"({ "clip_id": "c1" })"));
        REQUIRE ((bool) d["ok"]);
        CHECK ((bool) d["drums"]);
        CHECK (d["key"].isVoid());
        CHECK (d["range"].isVoid());
        CHECK (d["chords_by_bar"].isVoid());
        CHECK ((int) d["notes"] == 1);
    }

    // Bar 1 (the vocal's two notes) copied to bar 3, a new clip with the same notes and lyrics.
    const auto d = runner.run ("duplicate_bars", json (R"({ "from_bar": 1, "to_bar": 1, "to": 3, "track_ids": ["t2"] })"));
    REQUIRE ((bool) d["ok"]);
    CHECK (d["at"].toString() == "bar 3");
    const auto& add = session.sent[session.sent.size() - 2];
    CHECK (add["type"].toString() == "clip.addMidi");
    CHECK ((double) add["start"] == doctest::Approx (4.0));      // bar 3 = beat 8 = 4 s at 120 BPM
    CHECK ((double) add["length"] == doctest::Approx (2.0));
    const auto& copied = session.last()["notes"];
    CHECK (copied.size() == 2);
    CHECK (copied[1]["lyric"].toString() == juce::String::fromUTF8 ("く"));
    CHECK ((double) copied[0]["vibratoDepth"] == doctest::Approx (0.4));
    CHECK (runner.made().contains (d["copied"][0]["clip_id"].toString()));

    CHECK_FALSE ((bool) runner.run ("duplicate_bars", json (R"({ "from_bar": 7, "to_bar": 8, "to": 9 })"))["ok"]);

    // Controller lanes go with the notes. c1 starts at beat 4 (bar 2): its mod wheel events are at
    // song beats 4, 7 and 9; a second note at song beat 8.5 puts notes in bar 3 too.
    auto& c1 = session.song["tracks"][0]["clips"][0];
    c1.getDynamicObject()->setProperty ("controllers", json (R"({ "cc1": [0, 10, 3, 90, 5, 30] })"));
    c1["notes"].getArray()->add (json (R"({ "pitch": 64, "start": 4.5, "length": 1, "velocity": 90 })"));
    const auto lane = [&]
    {
        for (int i = (int) session.sent.size(); --i >= 0;)
            if (session.sent[i]["type"].toString() == "clip.setControllers")
                return session.sent[i];
        return juce::var();
    };

    REQUIRE ((bool) runner.run ("duplicate_bars", json (R"({ "from_bar": 2, "to_bar": 2, "to": 5, "track_ids": ["t1"] })"))["ok"]);
    CHECK (lane()["lane"].toString() == "cc1");
    CHECK (juce::JSON::toString (lane()["points"], true) == "[0.0, 10.0, 3.0, 90.0]");

    // Bar 3 starts after the 90 at song beat 7: the copy starts with it, then the 30 at beat 9.
    REQUIRE ((bool) runner.run ("duplicate_bars", json (R"({ "from_bar": 3, "to_bar": 3, "to": 6, "track_ids": ["t1"] })"))["ok"]);
    CHECK (juce::JSON::toString (lane()["points"], true) == "[0.0, 90.0, 1.0, 30.0]");
}

TEST_CASE ("AI tools: a clip that repeats is read, and copied, as every repeat plays it")
{
    FakeSession session;
    ai::ToolRunner runner (session);

    // c2 (beats 0 to 4) becomes two beats that go round over bars 1 and 2.
    auto& c2 = session.song["tracks"][1]["clips"][0];
    c2.getDynamicObject()->setProperty ("length", 4.0);
    c2.getDynamicObject()->setProperty ("loop", json (R"({ "start": 0, "length": 2, "phase": 0 })"));
    c2.getDynamicObject()->setProperty ("notes", json (R"([ { "pitch": 69, "start": 0.5, "length": 9, "velocity": 90, "lyric": "a" } ])"));

    const auto heard = ai::songNotes (session.song, true);
    std::vector<double> starts;
    for (const auto& n : heard)
        if (n.pitch == 69)
        {
            starts.push_back (n.start);
            CHECK (n.length == doctest::Approx (1.5)); // cut where the pass ends
        }
    CHECK (starts == std::vector<double> { 0.5, 2.5, 4.5, 6.5 });

    REQUIRE ((bool) runner.run ("duplicate_bars", json (R"({ "from_bar": 2, "to_bar": 2, "to": 5, "track_ids": ["t2"] })"))["ok"]);
    const auto& copied = session.last()["notes"];
    REQUIRE (copied.size() == 2);
    CHECK ((double) copied[0]["start"] == doctest::Approx (0.5));
    CHECK ((double) copied[1]["start"] == doctest::Approx (2.5));
}

TEST_CASE ("AI harness: the context tells the AI the song, the key, chords by bar, and what the user is looking at")
{
    FakeSession session;
    auto song = session.song;
    song.getDynamicObject()->setProperty ("position", 3.0);   // beat 6 at 120 BPM = bar 2, beat 3

    ai::Focus focus;
    focus.selectedClips.add ("c2");
    focus.editorClip = "c1";
    const auto text = ai::describeContext (song, focus);
    CAPTURE (text);

    CHECK (text.contains ("Song: 120 BPM, 4/4"));
    CHECK (text.contains ("Key (as Label hears the notes):"));
    CHECK (text.contains ("Chords by bar:"));
    CHECK (text.contains ("\"Piano\" [t1] instrument, -3 dB; plugins: Reverb [p1]"));
    CHECK (text.contains ("clip \"Chords\" [c1] midi, bars 2-3 (beat 4, 8 beats)") );
    CHECK (text.contains ("voice Teto, sings Japanese"));
    CHECK (text.contains (juce::String::fromUTF8 ("lyrics \"さ く\"")));
    CHECK (text.contains ("[c2] midi, bar 1 (beat 0, 4 beats), 2 notes A4-B4"));
    CHECK (text.contains ("<- selected"));
    CHECK (text.contains ("<- open in the editor"));
    CHECK (text.contains ("Playhead: bar 2, beat 3."));
    CHECK (text.contains ("Selected: 1 clip"));
    CHECK (text.length() < 4000);   // compact

    CHECK (ai::barOf (8, 4) == "bar 3");
    CHECK (ai::barOf (9.5, 4) == "bar 3, beat 2.5");
    CHECK (ai::describeContext (song, {}).contains ("Nothing is selected."));
}

namespace
{
    /** The fake song with a tempo map: 120 BPM, then 60 BPM from bar 3 (beat 8, at 4 s). */
    void addTempoChange (FakeSession& session)
    {
        session.song.getDynamicObject()->setProperty ("tempos", json (R"([ { "beat": 0, "bpm": 120, "time": 0 },
                                                                         { "beat": 8, "bpm": 60, "time": 4 } ])"));
    }
}

TEST_CASE ("AI tools: positions follow the tempo map (beats and bars stay musical after a tempo change)")
{
    FakeSession session;
    addTempoChange (session);
    session.song.getDynamicObject()->setProperty ("end", 8.0);   // 4 s to beat 8, then 4 beats of 1 s
    ai::ToolRunner runner (session);

    // c1 runs 2 s-6 s: beats 4-8 at 120 BPM, then 2 s at 60 BPM = 2 beats.
    const auto song = runner.run ("get_song", {});
    CHECK ((double) song["length_beats"] == doctest::Approx (12.0));
    CHECK ((double) song["tracks"][0]["clips"][0]["start_beat"] == doctest::Approx (4.0));
    CHECK ((double) song["tracks"][0]["clips"][0]["length_beats"] == doctest::Approx (6.0));
    REQUIRE (song["tempo_changes"].size() == 1);
    CHECK ((int) song["tempo_changes"][0]["bar"] == 3);
    CHECK ((double) song["tempo_changes"][0]["bpm"] == doctest::Approx (60.0));

    // A clip at beat 10 for 2 beats: 4 s + 2 s = 6 s, lasting 2 s.
    REQUIRE ((bool) runner.run ("add_midi_clip", json (R"({ "track_id": "t1", "start_beat": 10, "length_beats": 2 })"))["ok"]);
    CHECK ((double) session.last()["start"] == doctest::Approx (6.0));
    CHECK ((double) session.last()["length"] == doctest::Approx (2.0));

    // Across the change: beats 6-10 = 1 s at 120 + 2 s at 60.
    runner.run ("add_midi_clip", json (R"({ "track_id": "t1", "start_beat": 6, "length_beats": 4 })"));
    CHECK ((double) session.last()["start"] == doctest::Approx (3.0));
    CHECK ((double) session.last()["length"] == doctest::Approx (3.0));

    // Moving and playing by beat.
    runner.run ("move_clip", json (R"({ "clip_id": "c1", "start_beat": 9 })"));
    CHECK ((double) session.last()["start"] == doctest::Approx (5.0));
    runner.run ("play", json (R"({ "from_beat": 12 })"));
    CHECK ((double) session.sent[session.sent.size() - 2]["time"] == doctest::Approx (8.0));

    // Notes past c1's end grow it on the map: c1 starts at beat 4; notes to beat 8 from there
    // end at beat 12 = 8 s, so the clip becomes 6 s long.
    runner.run ("set_notes", json (R"({ "clip_id": "c1", "notes": [ { "pitch": 60, "start": 0, "length": 8 } ] })"));
    CHECK ((double) session.last()["length"] == doctest::Approx (6.0));

    // Bar 3 of the vocal track copied to bar 4: bar 4 starts at beat 12 = 8 s; 4 beats = 4 s.
    const auto d = runner.run ("duplicate_bars", json (R"({ "from_bar": 1, "to_bar": 1, "to": 4, "track_ids": ["t2"] })"));
    REQUIRE ((bool) d["ok"]);
    const auto& add = session.sent[session.sent.size() - 2];
    CHECK ((double) add["start"] == doctest::Approx (8.0));
    CHECK ((double) add["length"] == doctest::Approx (4.0));
}

TEST_CASE ("AI tools: set_tempo sets the starting tempo or a change at a bar; remove_tempo_change takes one away")
{
    FakeSession session;
    addTempoChange (session);
    ai::ToolRunner runner (session);

    REQUIRE ((bool) runner.run ("set_tempo", json (R"({ "bpm": 100 })"))["ok"]);
    CHECK (session.last()["type"].toString() == "tempo.set");
    CHECK ((int) session.last()["index"] == 0);
    CHECK ((double) session.last()["bpm"] == doctest::Approx (100.0));

    // Bar 3 already has a change: it's set, not doubled.
    REQUIRE ((bool) runner.run ("set_tempo", json (R"({ "bpm": 90, "from_bar": 3 })"))["ok"]);
    CHECK (session.last()["type"].toString() == "tempo.set");
    CHECK ((int) session.last()["index"] == 1);

    // Bar 5 has none: a new change at beat 16.
    REQUIRE ((bool) runner.run ("set_tempo", json (R"({ "bpm": 140, "from_bar": 5 })"))["ok"]);
    CHECK (session.last()["type"].toString() == "tempo.add");
    CHECK ((double) session.last()["beat"] == doctest::Approx (16.0));
    CHECK ((double) session.last()["bpm"] == doctest::Approx (140.0));

    REQUIRE ((bool) runner.run ("remove_tempo_change", json (R"({ "at_bar": 3 })"))["ok"]);
    CHECK (session.last()["type"].toString() == "tempo.remove");
    CHECK ((int) session.last()["index"] == 1);

    const auto before = session.sent.size();
    CHECK (runner.run ("remove_tempo_change", json (R"({ "at_bar": 4 })"))["error"].toString().contains ("no tempo change"));
    CHECK_FALSE ((bool) runner.run ("remove_tempo_change", json (R"({ "at_bar": 1 })"))["ok"]);
    CHECK (session.sent.size() == before);
}

TEST_CASE ("AI tools: in x/8 a beat is an eighth note, so it lasts half as long as a quarter")
{
    FakeSession session;
    session.song.getDynamicObject()->setProperty ("timeSignature", json ("[6, 8]"));
    ai::ToolRunner runner (session);

    // 120 quarter notes a minute = 240 eighths: a beat is 0.25 s, so c1 (2 s) starts at beat 8.
    const auto song = runner.run ("get_song", {});
    CHECK ((double) song["tracks"][0]["clips"][0]["start_beat"] == doctest::Approx (8.0));
    runner.run ("add_midi_clip", json (R"({ "track_id": "t1", "start_beat": 6, "length_beats": 6 })"));
    CHECK ((double) session.last()["start"] == doctest::Approx (1.5));
    CHECK ((double) session.last()["length"] == doctest::Approx (1.5));
}

TEST_CASE ("AI harness: tempo changes are listed by bar, and bars after them count on the map")
{
    FakeSession session;
    addTempoChange (session);
    auto song = session.song;
    song.getDynamicObject()->setProperty ("position", 5.0);   // 4 s = bar 3, then 1 s at 60 BPM = beat 2

    const auto text = ai::describeContext (song, {});
    CAPTURE (text);
    CHECK (text.contains ("Song: 120 BPM at the start, 4/4"));
    CHECK (text.contains ("Tempo changes: bar 3: 60 BPM."));
    CHECK_FALSE (text.contains ("starting tempo"));
    CHECK (text.contains ("Playhead: bar 3, beat 2."));
    CHECK (text.contains ("clip \"Chords\" [c1] midi, bars 2-3 (beat 4, 6 beats)"));
}

TEST_CASE ("the AI counts bars on the song's time-signature changes")
{
    // 4/4, then 3/4 from bar 3 (beat 8), then 5/4 from bar 6 (beat 17).
    juce::DynamicObject::Ptr song = new juce::DynamicObject();
    song->setProperty ("bpm", 120.0);
    song->setProperty ("timeSignature", juce::Array<juce::var> { 4, 4 });
    juce::Array<juce::var> meters;
    for (auto [beat, numerator, bar] : { std::tuple { 0.0, 4, 1 }, std::tuple { 8.0, 3, 3 }, std::tuple { 17.0, 5, 6 } })
    {
        juce::DynamicObject::Ptr m = new juce::DynamicObject();
        m->setProperty ("beat", beat);
        m->setProperty ("numerator", numerator);
        m->setProperty ("bar", bar);
        meters.add (juce::var (m.get()));
    }
    song->setProperty ("timeSignatures", meters);

    const ai::SongTime time { juce::var (song.get()) };
    CHECK (time.hasMeterChanges());
    CHECK (time.barAt (0) == 1);
    CHECK (time.barAt (8) == 3);
    CHECK (time.barAt (11) == 4);
    CHECK (time.barAt (21.9) == 6);
    CHECK (time.barAt (22) == 7);
    CHECK (time.beatOfBar (4) == doctest::Approx (11.0));
    CHECK (time.beatOfBar (7) == doctest::Approx (22.0));
    CHECK (time.beatsPerBarAt (12) == 3);
    CHECK (ai::barOf (12.5, time) == "bar 4, beat 2.5");
    CHECK (ai::barOf (17, time) == "bar 6");

    // Without changes, the same as counting in the one time signature.
    juce::DynamicObject::Ptr plain = new juce::DynamicObject();
    plain->setProperty ("bpm", 120.0);
    plain->setProperty ("timeSignature", juce::Array<juce::var> { 3, 4 });
    const ai::SongTime waltz { juce::var (plain.get()) };
    CHECK_FALSE (waltz.hasMeterChanges());
    CHECK (waltz.barAt (6) == 3);
    CHECK (ai::barOf (7, waltz) == ai::barOf (7, 3));
}

TEST_CASE ("AI tools: set_marker names a bar (adding a marker or renaming the one there); the song and context list markers")
{
    FakeSession session;
    session.song.getDynamicObject()->setProperty ("markers", json (R"([ { "id": "m1", "beat": 16, "time": 8, "name": "Verse", "colour": "" } ])"));
    ai::ToolRunner runner (session);

    // Bar 5 (beat 16) has "Verse": renamed. Bar 9 has none: a new one at beat 32.
    REQUIRE ((bool) runner.run ("set_marker", json (R"({ "name": "Verse 1", "at_bar": 5 })"))["ok"]);
    CHECK (session.last()["type"].toString() == "marker.set");
    CHECK (session.last()["id"].toString() == "m1");
    CHECK (session.last()["name"].toString() == "Verse 1");

    REQUIRE ((bool) runner.run ("set_marker", json (R"({ "name": "Chorus", "at_bar": 9 })"))["ok"]);
    CHECK (session.last()["type"].toString() == "marker.add");
    CHECK ((double) session.last()["beat"] == doctest::Approx (32.0));
    CHECK (session.last()["name"].toString() == "Chorus");

    const auto before = session.sent.size();
    CHECK_FALSE ((bool) runner.run ("set_marker", json (R"({ "at_bar": 2 })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("set_marker", json (R"({ "name": "X", "at_bar": 0 })"))["ok"]);
    CHECK (session.sent.size() == before);

    const auto song = runner.run ("get_song", {});
    REQUIRE (song["markers"].size() == 1);
    CHECK (song["markers"][0]["name"].toString() == "Verse");
    CHECK (song["markers"][0]["at"].toString() == "bar 5");
    CHECK (ai::describeContext (session.song, {}).contains ("Markers: \"Verse\" at bar 5."));
}

TEST_CASE ("AI tools: edit_section duplicates, deletes or moves a section named by its marker")
{
    FakeSession session;
    session.song.getDynamicObject()->setProperty ("markers", json (R"([ { "id": "m1", "beat": 0, "time": 0, "name": "Verse", "colour": "" },
                                                                         { "id": "m2", "beat": 16, "time": 8, "name": "Chorus", "colour": "" } ])"));
    ai::ToolRunner runner (session);

    REQUIRE ((bool) runner.run ("edit_section", json (R"({ "marker": "chorus", "action": "duplicate" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "section.duplicate");
    CHECK (session.last()["id"].toString() == "m2");

    REQUIRE ((bool) runner.run ("edit_section", json (R"({ "marker": "Chorus", "action": "move", "before": "Verse" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "section.move");
    CHECK (session.last()["before"].toString() == "m1");

    REQUIRE ((bool) runner.run ("edit_section", json (R"({ "marker": "Verse", "action": "move" })"))["ok"]);
    CHECK (session.last()["before"].toString().isEmpty());

    REQUIRE ((bool) runner.run ("edit_section", json (R"({ "marker": "Verse", "action": "delete" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "section.delete");

    const auto before = session.sent.size();
    CHECK (runner.run ("edit_section", json (R"({ "marker": "Bridge", "action": "delete" })"))["error"].toString().contains ("No marker"));
    CHECK_FALSE ((bool) runner.run ("edit_section", json (R"({ "marker": "Verse", "action": "explode" })"))["ok"]);
    CHECK (session.sent.size() == before);
}

TEST_CASE ("AI tools: controller lanes and MIDI takes: get_song and get_notes show them, set_lane and choose_take edit them")
{
    FakeSession session;
    ai::ToolRunner runner (session);
    auto* chords = session.song["tracks"][0]["clips"][0].getDynamicObject();
    chords->setProperty ("controllers", json (R"({ "cc1": [0, 20, 2.5, 90], "pitchBend": [1, -4096] })"));
    chords->setProperty ("takes", json (R"({ "count": 3, "current": 2 })"));

    const auto song = runner.run ("get_song", json ("{}"));
    const auto& clip = song["tracks"][0]["clips"][0];
    CHECK (clip["lanes"].toString() == "cc1 pitchBend");
    CHECK ((int) clip["takes"]["count"] == 3);
    CHECK ((int) clip["takes"]["playing"] == 3); // numbered from 1
    CHECK_FALSE (song["tracks"][1]["clips"][0].hasProperty ("lanes"));

    const auto notes = runner.run ("get_notes", json (R"({ "clip_id": "c1" })"));
    const auto& lanes = notes["lanes"];
    REQUIRE (lanes["cc1"].size() == 2);
    CHECK ((double) lanes["cc1"][1][0] == doctest::Approx (2.5));
    CHECK ((int) lanes["cc1"][1][1] == 90);
    REQUIRE (lanes["pitchBend"].size() == 1);
    CHECK ((int) lanes["pitchBend"][0][1] == -4096);

    // set_lane: [beat, value] pairs become the lane's flat list, values rounded.
    REQUIRE ((bool) runner.run ("set_lane", json (R"({ "clip_id": "c1", "lane": "cc64", "points": [[0, 127], [3.5, 0.4]] })"))["ok"]);
    CHECK (session.last()["type"].toString() == "clip.setControllers");
    CHECK (session.last()["lane"].toString() == "cc64");
    const auto& points = session.last()["points"];
    REQUIRE (points.size() == 4);
    CHECK ((int) points[1] == 127);
    CHECK ((double) points[2] == doctest::Approx (3.5));
    CHECK ((int) points[3] == 0);
    const auto sent = session.sent.size();
    CHECK_FALSE ((bool) runner.run ("set_lane", json (R"({ "clip_id": "c1", "lane": "cc1", "points": [[0]] })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("set_lane", json (R"({ "clip_id": "c1", "lane": "cc1", "points": 5 })"))["ok"]);
    CHECK (session.sent.size() == sent);

    // choose_take: numbered from 1; deleting asks the user first.
    REQUIRE ((bool) runner.run ("choose_take", json (R"({ "clip_id": "c1", "action": "play", "take": 1 })"))["ok"]);
    CHECK (session.last()["type"].toString() == "clip.selectTake");
    CHECK ((int) session.last()["take"] == 0);
    CHECK_FALSE ((bool) runner.run ("choose_take", json (R"({ "clip_id": "c1", "action": "play", "take": 4 })"))["ok"]);
    const auto refused = runner.run ("choose_take", json (R"({ "clip_id": "c1", "action": "delete", "take": 2 })"));
    CHECK_FALSE ((bool) refused["ok"]);
    CHECK ((bool) refused["needsConfirmation"]);
    juce::String asked;
    runner.confirmDelete = [&] (const juce::String& what) { asked = what; return true; };
    REQUIRE ((bool) runner.run ("choose_take", json (R"({ "clip_id": "c1", "action": "delete", "take": 2 })"))["ok"]);
    CHECK (asked.contains ("take 2"));
    CHECK (session.last()["type"].toString() == "clip.deleteTake");
    CHECK ((int) session.last()["take"] == 1);
    REQUIRE ((bool) runner.run ("choose_take", json (R"({ "clip_id": "c1", "action": "keep_only" })"))["ok"]);
    CHECK (session.last()["type"].toString() == "clip.keepTake");
    CHECK_FALSE ((bool) runner.run ("choose_take", json (R"({ "clip_id": "c2", "action": "play", "take": 1 })"))["ok"]); // no takes

    // Values out of range, and a vocal clip, are refused (nothing sent).
    const auto before = session.sent.size();
    CHECK_FALSE ((bool) runner.run ("set_lane", json (R"({ "clip_id": "c1", "lane": "cc1", "points": [[0, 200]] })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("set_lane", json (R"({ "clip_id": "c1", "lane": "pitchBend", "points": [[0, 9000]] })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("set_lane", json (R"({ "clip_id": "c1", "lane": "cc1", "points": [[-1, 10]] })"))["ok"]);
    CHECK ((bool) runner.run ("set_lane", json (R"({ "clip_id": "c1", "lane": "pitchBend", "points": [[0, -8192]] })"))["ok"]);
    CHECK_FALSE ((bool) runner.run ("set_lane", json (R"({ "clip_id": "c2", "lane": "cc1", "points": [[0, 10]] })"))["ok"]);
    CHECK (session.sent.size() == before + 1);
}

TEST_CASE ("AI tools: an audio take folder isn't a MIDI clip's takes")
{
    FakeSession session;
    ai::ToolRunner runner (session);
    session.song["tracks"][0]["clips"].getArray()->add (json (R"({ "id": "f1", "kind": "takes", "name": "Vocal takes", "start": 6, "length": 2,
        "takes": [ { "id": 1, "name": "Take 1" }, { "id": 2, "name": "Take 2" } ] })"));

    const auto song = runner.run ("get_song", json ("{}"));
    CHECK_FALSE (song["tracks"][0]["clips"][1].hasProperty ("takes"));
    runner.confirmDelete = [] (const juce::String&) { return true; };
    const auto sent = session.sent.size();
    CHECK_FALSE ((bool) runner.run ("choose_take", json (R"({ "clip_id": "f1", "action": "keep_only" })"))["ok"]);
    CHECK (session.sent.size() == sent);
}

TEST_CASE ("AI tools: the key the user chose for the song is in get_song and the context")
{
    FakeSession session;
    ai::ToolRunner runner (session);
    CHECK_FALSE (runner.run ("get_song", {}).hasProperty ("key"));
    CHECK_FALSE (ai::describeContext (session.song, {}).contains ("Key the user chose"));

    session.song.getDynamicObject()->setProperty ("key", json (R"({ "root": 3, "scale": "Harmonic minor" })"));
    CHECK (runner.run ("get_song", {})["key"].toString() == "Eb harmonic minor");
    CHECK (ai::describeContext (session.song, {}).contains ("Key the user chose for the song: Eb harmonic minor."));

    // The name it's given is one its tools take back...
    CHECK ((bool) runner.run ("transform_notes", json (R"({ "clip_ids": ["c1"], "keep_in_key": true, "key": "Eb harmonic minor" })"))["ok"]);
    // ...and with no key given, keep_in_key uses the song's: D major pentatonic (D E F# A B)
    // takes the C4 down to B3.
    session.song.getDynamicObject()->setProperty ("key", json (R"({ "root": 2, "scale": "Major pentatonic" })"));
    const auto r = runner.run ("transform_notes", json (R"({ "clip_ids": ["c1"], "keep_in_key": true })"));
    CHECK ((bool) r["ok"]);
    CHECK (r["key"].toString().startsWith ("D major pentatonic"));
    CHECK ((int) session.last()["notes"][0]["pitch"] == 59);
}

TEST_CASE ("AI tools: measure_sound asks for the right part of the song, and answers when the render is over")
{
    struct SlowSession final : ai::Commands
    {
        FakeSession fake;
        juce::var asked;
        std::function<void (juce::var)> answer;

        juce::var send (const juce::var& command) override    { return fake.send (command); }
        void sendSlow (const juce::var& command, std::function<void (juce::var)> reply) override
        {
            asked = command;
            answer = std::move (reply);
        }
    } session;

    juce::var result;
    const auto done = [&result] (juce::var r) { result = std::move (r); };
    {
        ai::ToolRunner runner (session);
        runner.start ("measure_sound", json (R"({ "from_bar": 2, "to_bar": 3 })"), done);
        CHECK (session.asked["type"].toString() == "project.measure");
        CHECK (session.asked["what"].toString() == "mix");
        CHECK ((double) session.asked["from"] == doctest::Approx (2.0));   // 120 BPM: a bar is two seconds
        CHECK ((double) session.asked["to"] == doctest::Approx (6.0));
        CHECK (result.isVoid());
    }

    // The turn (and its runner) can be over before the render is.
    session.answer (json (R"({ "ok": true, "sounds": [ { "name": "x", "analysis": { "seconds": 4, "peakDb": -3, "truePeakDb": -2.5, "integratedLufs": -15.2 } } ] })"));
    CHECK ((bool) result["ok"]);
    CHECK ((double) result["mix"]["lufs"] == doctest::Approx (-15.2));

    ai::ToolRunner runner (session);
    runner.start ("measure_sound", json (R"({ "what": "tracks", "track_ids": ["t2"] })"), done);
    CHECK (session.asked["trackIds"][0].toString() == "t2");
    CHECK_FALSE (session.asked.hasProperty ("from"));
    session.answer (json (R"({ "ok": true, "sounds": [ { "name": "Vocal", "trackId": "t2", "analysis": { "seconds": 4, "peakDb": -100 } } ] })"));
    CHECK (result["tracks"][0]["track_id"].toString() == "t2");
    CHECK ((bool) result["tracks"][0]["silent"]);

    runner.start ("measure_sound", json (R"({ "what": "causes", "from_bar": 1, "to_bar": 1 })"), done);
    CHECK (session.asked["what"].toString() == "causes");
    session.answer (json (R"({ "ok": true, "causes": [ { "id": "mud", "db": -20, "tracks": [ { "trackId": "t2", "name": "Vocal", "without": 4.5 } ] } ] })"));
    CHECK ((double) result["causes"][0]["tracks"][0]["without"] == doctest::Approx (4.5));

    // A render that fails says why; wrong arguments never start one.
    runner.start ("measure_sound", {}, done);
    session.answer (json (R"({ "ok": false, "error": "The export was cancelled." })"));
    CHECK (result["error"].toString() == "The export was cancelled.");

    session.asked = juce::var();
    for (const auto* wrong : { R"({ "what": "drums" })", R"({ "track_ids": ["t1"] })", R"({ "what": "tracks", "track_ids": ["nope"] })", R"({ "from_bar": 3, "to_bar": 2 })", R"({ "from_bar": 0 })" })
    {
        runner.start ("measure_sound", json (wrong), done);
        CHECK_FALSE ((bool) result["ok"]);
        CHECK (result["error"].toString().isNotEmpty());
    }
    CHECK (session.asked.isVoid());

    // Not one of several sent together; any other tool goes through start() at once.
    CHECK (runner.run ("measure_sound", {})["error"].toString().contains ("by itself"));
    runner.start ("get_song", {}, done);
    CHECK ((bool) result["ok"]);
}

TEST_CASE ("AI: a sound's report has its loudness and tone, and names what is usually a fault")
{
    // Half the time only bass, half the time silence; the mids 10 dB below it.
    const auto analysis = json (R"({ "seconds": 10, "peakDb": 0.4, "truePeakDb": 0.9, "integratedLufs": -9.1, "maxShortTermLufs": -8, "loudnessRangeLu": 3,
        "dynamics": { "crestFactorDb": 8.5 }, "spectrum": { "balance": { "lowPct": 90 } },
        "stereo": { "width": 0.5, "correlation": 0.3, "balance": -0.4, "monoLossDb": 1.2, "lowBand": { "correlation": -0.5 } },
        "spectrogram": { "bands": [ { "name": "bass", "lowHz": 60, "highHz": 150, "levelsDb": [0, -100] },
                                    { "name": "mid", "lowHz": 400, "highHz": 1000, "levelsDb": [-10, -100] } ] } })");

    const auto mix = ai::soundReport (analysis, true);
    CHECK ((double) mix["lufs"] == doctest::Approx (-9.1));
    CHECK ((double) mix["true_peak_db"] == doctest::Approx (0.9));
    // Shares of the whole: a pause takes nothing from either (averaging decibels would).
    CHECK ((double) mix["tone_db"]["bass_60_150hz"] == doctest::Approx (-0.4));
    CHECK ((double) mix["tone_db"]["mid_400_1000hz"] == doctest::Approx (-10.4));
    CHECK ((double) mix["stereo"]["balance"] == doctest::Approx (-0.4));
    REQUIRE (mix["check"].size() == 3);
    CHECK (mix["check"][0].toString().contains ("over 0 dB"));
    CHECK (mix["check"][1].toString().contains ("lows"));
    CHECK (mix["check"][2].toString().contains ("left"));

    // One track may peak over 0 dB or sit to one side: only what it does to a mono speaker is a fault.
    CHECK (ai::soundReport (analysis, false)["check"].size() == 1);

    // Nothing to report without sound, and nothing made up from missing figures.
    CHECK (ai::soundReport (json (R"({ "seconds": 3 })"), true)["silent"].equals (true));
    const auto plain = ai::soundReport (json (R"({ "seconds": 1, "peakDb": -6, "truePeakDb": -6, "integratedLufs": null })"), true);
    CHECK_FALSE (plain.hasProperty ("lufs"));
    CHECK_FALSE (plain.hasProperty ("check"));
    CHECK_FALSE (plain.hasProperty ("tone_db"));
}
