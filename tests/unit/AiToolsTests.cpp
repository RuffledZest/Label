// The AI assistant's tools (engine/ai/Tools, docs/plan-ai.md step 1): the catalogue providers read,
// and how each call becomes the commands Label's UI sends. A fake Session keeps a small song and
// records the commands; the real Session is checked end to end (tests/e2e/ai-tools-test.mjs).
#include "TestHelpers.h"

#include "ai/Tools.h"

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
                             "notes": [ { "pitch": 69, "start": 0, "length": 1, "velocity": 100, "lyric": "さ" },
                                        { "pitch": 71, "start": 1, "length": 1, "velocity": 100, "lyric": "く" } ] } ] } ] })");

        std::vector<juce::var> sent;   // every command but project.state
        juce::String refuse;           // a command type that fails, as Session would
        int nextId = 10;

        juce::var send (const juce::var& command) override
        {
            const auto type = command["type"].toString();
            if (type == "project.state")
                return json (("{ \"ok\": true, \"state\": " + juce::JSON::toString (song, true) + " }").toRawUTF8());

            sent.push_back (command);

            if (type == refuse)
                return json (R"({ "ok": false, "error": "That track no longer exists." })");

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

    CHECK ((bool) runner.run ("play", json (R"({ "from_beat": 8 })"))["ok"]);
    CHECK (session.sent[session.sent.size() - 2]["type"].toString() == "transport.seek");
    CHECK ((double) session.sent[session.sent.size() - 2]["time"] == doctest::Approx (4.0));
    CHECK (session.last()["type"].toString() == "transport.play");
}
