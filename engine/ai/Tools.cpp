#include "ai/Tools.h"

#include <cmath>
#include <initializer_list>
#include <utility>

namespace label::ai
{

namespace
{
    using Field = std::pair<juce::Identifier, juce::var>;

    juce::var object (std::initializer_list<Field> fields)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [name, value] : fields)
            o->setProperty (name, value);
        return juce::var (o);
    }

    juce::var list (std::initializer_list<juce::var> items)
    {
        juce::Array<juce::var> a;
        for (const auto& i : items)
            a.add (i);
        return a;
    }

    // ---- JSON Schema pieces ------------------------------------------------------------------
    juce::var number (const char* description)  { return object ({ { "type", "number" }, { "description", description } }); }
    juce::var integer (const char* description) { return object ({ { "type", "integer" }, { "description", description } }); }
    juce::var text (const char* description)    { return object ({ { "type", "string" }, { "description", description } }); }
    juce::var flag (const char* description)    { return object ({ { "type", "boolean" }, { "description", description } }); }

    juce::var oneOf (const char* description, std::initializer_list<juce::var> values)
    {
        return object ({ { "type", "string" }, { "enum", list (values) }, { "description", description } });
    }

    juce::var arguments (std::initializer_list<Field> properties, std::initializer_list<juce::var> required)
    {
        return object ({ { "type", "object" }, { "properties", object (properties) }, { "required", list (required) },
                         { "additionalProperties", false } });
    }

    const auto trackId = "The track's id, from get_song.";
    const auto clipId = "The clip's id, from get_song.";

    juce::var noteSchema()
    {
        return object ({ { "type", "object" },
                         { "properties", object ({ { "pitch", integer ("MIDI note number, 60 = middle C.") },
                                                   { "start", number ("Beats from the start of the clip.") },
                                                   { "length", number ("Length in beats.") },
                                                   { "velocity", integer ("1-127, default 100.") },
                                                   { "lyric", text ("Vocal tracks: the syllable sung on this note (kana or romaji for Japanese, a word or syllable for English, \"+\" holds the previous sound).") } }) },
                         { "required", list ({ "pitch", "start", "length" }) },
                         { "additionalProperties", false } });
    }

    std::vector<Tool> makeTools()
    {
        return {
            { "get_song",
              "Reads the song: tempo, time signature, and every track with its id, kind, mix settings, effects and clips (positions in beats). Call this first, and again after changes when you need ids.",
              arguments ({}, {}) },
            { "get_notes",
              "Reads a MIDI or vocal clip's notes (pitch, start and length in beats from the clip's start, velocity, lyric).",
              arguments ({ { "clip_id", text (clipId) } }, { "clip_id" }) },
            { "set_tempo", "Sets the song's tempo.",
              arguments ({ { "bpm", number ("Beats per minute, 20-400.") } }, { "bpm" }) },
            { "set_time_signature", "Sets the song's time signature.",
              arguments ({ { "numerator", integer ("Beats per bar, 1-32.") }, { "denominator", integer ("The beat's note value: 2, 4, 8 or 16.") } },
                         { "numerator", "denominator" }) },
            { "add_track",
              "Adds a track. An instrument track plays MIDI clips with a built-in synth preset; a vocal track sings MIDI clips with lyrics in the voice the user last chose; a bus takes sends from other tracks. Returns its id.",
              arguments ({ { "kind", oneOf ("What the track is.", { "instrument", "vocal", "bus" }) },
                           { "preset", oneOf ("Instrument tracks: the synth sound.", { "keys", "bass", "lead", "pad" }) },
                           { "name", text ("A name for the track.") } },
                         { "kind" }) },
            { "rename_track", "Renames a track.",
              arguments ({ { "track_id", text (trackId) }, { "name", text ("The new name.") } }, { "track_id", "name" }) },
            { "delete_track", "Deletes a track and its clips. Deleting a track the user made asks the user first.",
              arguments ({ { "track_id", text (trackId) } }, { "track_id" }) },
            { "add_midi_clip", "Adds an empty MIDI clip to an instrument or vocal track. Returns its id; fill it with set_notes.",
              arguments ({ { "track_id", text (trackId) },
                           { "start_beat", number ("Where it starts, in beats from the start of the song (0 = the first beat).") },
                           { "length_beats", number ("Its length in beats.") } },
                         { "track_id", "start_beat", "length_beats" }) },
            { "set_notes",
              "Replaces all the notes of a MIDI or vocal clip. The clip grows to fit the notes. On vocal tracks give every note a lyric, or use set_lyrics afterwards.",
              arguments ({ { "clip_id", text (clipId) },
                           { "notes", object ({ { "type", "array" }, { "items", noteSchema() }, { "description", "The clip's notes, all of them." } }) } },
                         { "clip_id", "notes" }) },
            { "set_lyrics",
              "Sings a lyric line on a vocal clip: one syllable per note in time order (Japanese is split into kana, English into words). With create_notes, missing notes are added after the last one.",
              arguments ({ { "clip_id", text (clipId) }, { "text", text ("The lyric line.") }, { "create_notes", flag ("Add notes for syllables beyond the last note.") } },
                         { "clip_id", "text" }) },
            { "set_language", "Sets the language a vocal track sings in.",
              arguments ({ { "track_id", text (trackId) }, { "language", oneOf ("Japanese or English.", { "ja", "en" }) } }, { "track_id", "language" }) },
            { "move_clip", "Moves a clip to another time, and optionally to another track.",
              arguments ({ { "clip_id", text (clipId) }, { "start_beat", number ("The new start, in beats from the start of the song.") },
                           { "track_id", text ("The track to move it to (optional).") } },
                         { "clip_id", "start_beat" }) },
            { "delete_clip", "Deletes a clip. Deleting a clip the user made asks the user first.",
              arguments ({ { "clip_id", text (clipId) } }, { "clip_id" }) },
            { "set_volume", "Sets a track's volume, or the master's (track_id \"master\").",
              arguments ({ { "track_id", text ("A track's id, or \"master\".") }, { "db", number ("Decibels, -60 to +6; 0 is unchanged.") } }, { "track_id", "db" }) },
            { "set_pan", "Sets a track's pan.",
              arguments ({ { "track_id", text (trackId) }, { "pan", number ("-1 (left) to 1 (right), 0 centre.") } }, { "track_id", "pan" }) },
            { "set_mute", "Mutes or unmutes a track.",
              arguments ({ { "track_id", text (trackId) }, { "on", flag ("true mutes.") } }, { "track_id", "on" }) },
            { "set_solo", "Solos or unsolos a track.",
              arguments ({ { "track_id", text (trackId) }, { "on", flag ("true solos.") } }, { "track_id", "on" }) },
            { "add_effect", "Adds one of Label's built-in effects to a track (or \"master\"). Returns its id.",
              arguments ({ { "track_id", text ("A track's id, or \"master\".") },
                           { "effect", oneOf ("The effect.", { "eq", "compressor", "limiter", "reverb", "delay", "filter", "pitch" }) } },
                         { "track_id", "effect" }) },
            { "get_effect", "Reads an effect's parameters (id, name, value, range, the value as shown).",
              arguments ({ { "effect_id", text ("The effect's id, from get_song.") } }, { "effect_id" }) },
            { "set_effect_param", "Sets one parameter of an effect.",
              arguments ({ { "effect_id", text ("The effect's id.") }, { "param", text ("The parameter's id, from get_effect.") },
                           { "value", number ("Within the parameter's range, from get_effect.") } },
                         { "effect_id", "param", "value" }) },
            { "remove_effect", "Removes an effect.",
              arguments ({ { "effect_id", text ("The effect's id.") } }, { "effect_id" }) },
            { "add_send", "Sends a track to a bus (a new one when bus_id is left out). Returns the send's and the bus's ids.",
              arguments ({ { "track_id", text (trackId) }, { "bus_id", text ("An existing bus track's id (optional).") },
                           { "db", number ("The send level in dB, default -6.") } },
                         { "track_id" }) },
            { "play", "Starts playback, from a beat if given.",
              arguments ({ { "from_beat", number ("Where to start, in beats from the start of the song (optional).") } }, {}) },
            { "stop", "Stops playback.", arguments ({}, {}) },
        };
    }

    // ---- Reading arguments ----------------------------------------------------------------------
    struct Failure
    {
        juce::String message;
        bool needsConfirmation = false;
    };

    [[noreturn]] void fail (const juce::String& message)    { throw Failure { message }; }

    juce::String needText (const juce::var& args, const char* name)
    {
        const auto& v = args[name];
        if (! v.isString() || v.toString().trim().isEmpty())
            fail (juce::String ("\"") + name + "\" is missing.");
        return v.toString().trim();
    }

    double needNumber (const juce::var& args, const char* name)
    {
        const auto& v = args[name];
        if (! (v.isDouble() || v.isInt() || v.isInt64()) || ! std::isfinite ((double) v))
            fail (juce::String ("\"") + name + "\" must be a number.");
        return (double) v;
    }

    double optionalNumber (const juce::var& args, const char* name, double fallback)
    {
        return args.hasProperty (name) && ! args[name].isVoid() ? needNumber (args, name) : fallback;
    }

    bool needFlag (const juce::var& args, const char* name)
    {
        const auto& v = args[name];
        if (! v.isBool() && ! v.isInt())
            fail (juce::String ("\"") + name + "\" must be true or false.");
        return (bool) v;
    }

    double inRange (double value, double low, double high, const char* name)
    {
        if (value < low || value > high)
            fail (juce::String ("\"") + name + "\" must be between " + juce::String (low) + " and " + juce::String (high) + ".");
        return value;
    }

    // ---- Reading the song ------------------------------------------------------------------------
    juce::var findTrack (const juce::var& song, const juce::String& id)
    {
        if (auto* tracks = song["tracks"].getArray())
            for (const auto& t : *tracks)
                if (t["id"].toString() == id)
                    return t;
        fail ("There is no track \"" + id + "\". Call get_song for the ids.");
    }

    juce::var findClip (const juce::var& song, const juce::String& id)
    {
        if (auto* tracks = song["tracks"].getArray())
            for (const auto& t : *tracks)
                if (auto* clips = t["clips"].getArray())
                    for (const auto& c : *clips)
                        if (c["id"].toString() == id)
                            return c;
        fail ("There is no clip \"" + id + "\". Call get_song for the ids.");
    }

    juce::var findEffect (const juce::var& song, const juce::String& id)
    {
        const auto inList = [&] (const juce::var& plugins) -> juce::var
        {
            if (auto* a = plugins.getArray())
                for (const auto& p : *a)
                    if (p["id"].toString() == id)
                        return p;
            return {};
        };

        if (auto found = inList (song["master"]["plugins"]); ! found.isVoid())
            return found;

        if (auto* tracks = song["tracks"].getArray())
            for (const auto& t : *tracks)
                if (auto found = inList (t["plugins"]); ! found.isVoid())
                    return found;

        fail ("There is no effect \"" + id + "\". Call get_song for the ids.");
    }

    double secondsPerBeat (const juce::var& song)
    {
        const auto bpm = (double) song["bpm"];
        return bpm > 0 ? 60.0 / bpm : 0.5;
    }

    double round3 (double v)    { return std::round (v * 1000.0) / 1000.0; }

    juce::var summariseClip (const juce::var& clip, double spb)
    {
        auto summary = object ({ { "id", clip["id"] }, { "kind", clip["kind"] }, { "name", clip["name"] },
                                 { "start_beat", round3 ((double) clip["start"] / spb) },
                                 { "length_beats", round3 ((double) clip["length"] / spb) } });

        if (auto* notes = clip["notes"].getArray())
        {
            summary.getDynamicObject()->setProperty ("notes", notes->size());
            juce::StringArray lyrics;
            for (const auto& n : *notes)
                if (n["lyric"].isString() && lyrics.size() < 64)
                    lyrics.add (n["lyric"].toString());
            if (! lyrics.isEmpty())
                summary.getDynamicObject()->setProperty ("lyrics", lyrics.joinIntoString (" "));
        }

        return summary;
    }

    juce::var summarisePlugins (const juce::var& plugins)
    {
        juce::Array<juce::var> out;
        if (auto* a = plugins.getArray())
            for (const auto& p : *a)
                out.add (object ({ { "id", p["id"] }, { "name", p["name"] }, { "enabled", p["enabled"] } }));
        return out;
    }

    juce::var summariseSong (const juce::var& song)
    {
        const auto spb = secondsPerBeat (song);
        juce::Array<juce::var> tracks;

        if (auto* all = song["tracks"].getArray())
        {
            for (const auto& t : *all)
            {
                juce::Array<juce::var> clips;
                if (auto* cs = t["clips"].getArray())
                    for (const auto& c : *cs)
                        clips.add (summariseClip (c, spb));

                juce::Array<juce::var> sends;
                if (auto* ss = t["sends"].getArray())
                    for (const auto& s : *ss)
                        sends.add (object ({ { "id", s["id"] }, { "bus_id", s["busId"] }, { "db", s["levelDb"] } }));

                auto track = object ({ { "id", t["id"] }, { "name", t["name"] }, { "kind", t["kind"] },
                                       { "volume_db", round3 ((double) t["volumeDb"]) }, { "pan", round3 ((double) t["pan"]) },
                                       { "mute", t["mute"] }, { "solo", t["solo"] },
                                       { "plugins", summarisePlugins (t["plugins"]) }, { "sends", sends }, { "clips", clips } });

                if (const auto& vocal = t["vocal"]; vocal.isObject())
                {
                    auto* o = track.getDynamicObject();
                    o->setProperty ("voice", vocal["voice"].isObject() ? vocal["voice"]["name"] : vocal["voice"]);
                    o->setProperty ("language", vocal["language"]);
                }

                tracks.add (track);
            }
        }

        const auto& sig = song["timeSignature"];
        return object ({ { "bpm", song["bpm"] }, { "time_signature", sig },
                         { "beats_per_bar", sig.size() > 0 ? sig[0] : juce::var (4) },
                         { "length_beats", round3 ((double) song["end"] / spb) },
                         { "master", object ({ { "volume_db", round3 ((double) song["master"]["volumeDb"]) },
                                               { "plugins", summarisePlugins (song["master"]["plugins"]) } }) },
                         { "tracks", tracks } });
    }
}

const std::vector<Tool>& tools()
{
    static const std::vector<Tool> all = makeTools();
    return all;
}

juce::String guidance()
{
    return
        "You are the assistant inside Label, a music studio (a DAW) where vocal tracks sing with the user's own "
        "voicebanks. You help the user compose, arrange and mix their song by using Label's tools; you can't "
        "do anything else on their computer.\n\n"
        "- Call get_song first to see the song and its ids, and again when you need ids of things you made.\n"
        "- Positions and lengths are in beats from the start of the song (beat 0 is the first beat); "
        "beats_per_bar comes from the time signature. Notes are in beats from their clip's start; pitch is "
        "the MIDI note number (60 = middle C).\n"
        "- Instrument tracks play built-in synth presets (keys, bass, lead, pad). There is no drum "
        "instrument yet: say so if asked for drums.\n"
        "- Vocal tracks sing their notes' lyrics: one syllable per note (Japanese in kana or romaji, "
        "English as words; \"+\" holds the previous sound). Keep sung melodies in a singable range, "
        "roughly C3-C5 for most voices.\n"
        "- Everything you do for one request is a single undo step for the user, so make complete, "
        "musical changes rather than asking permission for each small one. Don't delete the user's own "
        "tracks or clips unless they asked; Label asks them first.\n"
        "- When you are done, say briefly what you changed (track names, bars), in the user's language.";
}

juce::var describeTools()
{
    juce::Array<juce::var> out;
    for (const auto& t : tools())
        out.add (object ({ { "name", t.name }, { "description", t.description }, { "input_schema", t.input } }));
    return out;
}

ToolRunner::ToolRunner (Commands& c) : commands (c) {}

juce::var ToolRunner::call (const juce::var& command)
{
    auto reply = commands.send (command);
    if (! reply.isObject() || ! (bool) reply["ok"])
        fail (reply["error"].isString() ? reply["error"].toString() : juce::String ("Label couldn't do that."));
    return reply;
}

juce::var ToolRunner::state()
{
    return call (object ({ { "type", "project.state" } }))["state"];
}

juce::var ToolRunner::run (const juce::String& tool, const juce::var& args)
{
    try
    {
        auto result = runChecked (tool, args.isObject() ? args : object ({}));
        if (auto* o = result.getDynamicObject(); o != nullptr && ! o->hasProperty ("ok"))
            o->setProperty ("ok", true);
        return result;
    }
    catch (const Failure& f)
    {
        auto out = object ({ { "ok", false }, { "error", f.message } });
        if (f.needsConfirmation)
            out.getDynamicObject()->setProperty ("needsConfirmation", true);
        return out;
    }
}

juce::var ToolRunner::runChecked (const juce::String& tool, const juce::var& args)
{
    const auto ok = [] (std::initializer_list<Field> fields = {}) { return object (fields); };
    const auto mayDelete = [this] (const juce::String& id, const juce::String& what)
    {
        if (madeIds.contains (id) || (confirmDelete != nullptr && confirmDelete (what)))
            return;
        throw Failure { "The user didn't agree to delete " + what + ".", confirmDelete == nullptr };
    };

    if (tool == "get_song")
        return summariseSong (state());

    if (tool == "get_notes")
    {
        const auto song = state();
        const auto clip = findClip (song, needText (args, "clip_id"));
        const auto spb = secondsPerBeat (song);

        juce::Array<juce::var> notes;
        if (auto* ns = clip["notes"].getArray())
            for (const auto& n : *ns)
            {
                auto note = object ({ { "pitch", n["pitch"] }, { "start", round3 ((double) n["start"]) },
                                      { "length", round3 ((double) n["length"]) }, { "velocity", n["velocity"] } });
                if (n["lyric"].isString())
                    note.getDynamicObject()->setProperty ("lyric", n["lyric"]);
                notes.add (note);
            }

        return ok ({ { "clip_id", clip["id"] }, { "start_beat", round3 ((double) clip["start"] / spb) },
                     { "length_beats", round3 ((double) clip["length"] / spb) }, { "notes", notes } });
    }

    if (tool == "set_tempo")
    {
        call (object ({ { "type", "tempo.set" }, { "bpm", inRange (needNumber (args, "bpm"), 20, 400, "bpm") } }));
        return ok();
    }

    if (tool == "set_time_signature")
    {
        const auto n = (int) inRange (needNumber (args, "numerator"), 1, 32, "numerator");
        const auto d = (int) needNumber (args, "denominator");
        if (d != 2 && d != 4 && d != 8 && d != 16)
            fail ("\"denominator\" must be 2, 4, 8 or 16.");
        call (object ({ { "type", "timeSignature.set" }, { "numerator", n }, { "denominator", d } }));
        return ok();
    }

    if (tool == "add_track")
    {
        const auto kind = needText (args, "kind");
        if (kind != "instrument" && kind != "vocal" && kind != "bus")
            fail ("\"kind\" must be instrument, vocal or bus.");

        auto command = object ({ { "type", "track.add" }, { "kind", kind } });
        if (args["preset"].isString())
            command.getDynamicObject()->setProperty ("preset", args["preset"]);

        const auto id = call (command)["id"].toString();
        madeIds.add (id);

        if (args["name"].isString() && args["name"].toString().trim().isNotEmpty())
            call (object ({ { "type", "track.rename" }, { "id", id }, { "name", args["name"].toString().trim() } }));

        return ok ({ { "track_id", id } });
    }

    if (tool == "rename_track")
    {
        const auto id = findTrack (state(), needText (args, "track_id"))["id"];
        call (object ({ { "type", "track.rename" }, { "id", id }, { "name", needText (args, "name") } }));
        return ok();
    }

    if (tool == "delete_track")
    {
        const auto track = findTrack (state(), needText (args, "track_id"));
        mayDelete (track["id"].toString(), "the track \"" + track["name"].toString() + "\"");
        call (object ({ { "type", "track.delete" }, { "id", track["id"] } }));
        return ok();
    }

    if (tool == "add_midi_clip")
    {
        const auto song = state();
        const auto track = findTrack (song, needText (args, "track_id"));
        const auto spb = secondsPerBeat (song);
        const auto start = inRange (needNumber (args, "start_beat"), 0, 100000, "start_beat");
        const auto length = inRange (needNumber (args, "length_beats"), 0.25, 100000, "length_beats");

        const auto id = call (object ({ { "type", "clip.addMidi" }, { "trackId", track["id"] },
                                        { "start", start * spb }, { "length", length * spb } }))["id"].toString();
        madeIds.add (id);
        return ok ({ { "clip_id", id } });
    }

    if (tool == "set_notes")
    {
        const auto song = state();
        const auto clip = findClip (song, needText (args, "clip_id"));
        auto* given = args["notes"].getArray();
        if (given == nullptr)
            fail ("\"notes\" must be a list of notes.");

        juce::Array<juce::var> notes;
        auto end = 0.0;

        for (const auto& n : *given)
        {
            const auto pitch = (int) inRange (needNumber (n, "pitch"), 0, 127, "pitch");
            const auto start = inRange (needNumber (n, "start"), 0, 100000, "start");
            const auto length = inRange (needNumber (n, "length"), 0.01, 100000, "length");
            const auto velocity = (int) inRange (optionalNumber (n, "velocity", 100), 1, 127, "velocity");

            auto note = object ({ { "pitch", pitch }, { "start", start }, { "length", length }, { "velocity", velocity } });
            if (n["lyric"].isString())
                note.getDynamicObject()->setProperty ("lyric", n["lyric"]);
            notes.add (note);
            end = juce::jmax (end, start + length);
        }

        // The clip grows to hold its notes (it never shrinks here: the user's length stays).
        const auto spb = secondsPerBeat (song);
        auto command = object ({ { "type", "clip.setNotes" }, { "id", clip["id"] }, { "notes", notes }, { "action", "AI: Notes" } });
        if (end * spb > (double) clip["length"] + 1.0e-6)
            command.getDynamicObject()->setProperty ("length", end * spb);

        call (command);
        return ok ({ { "notes", notes.size() } });
    }

    if (tool == "set_lyrics")
    {
        const auto clip = findClip (state(), needText (args, "clip_id"));
        const auto reply = call (object ({ { "type", "clip.setLyrics" }, { "id", clip["id"] }, { "text", needText (args, "text") },
                                           { "from", 0 }, { "create", args["create_notes"].isBool() && (bool) args["create_notes"] } }));
        return ok ({ { "assigned", reply["assigned"] }, { "unused", reply["unused"] }, { "created", reply["created"] } });
    }

    if (tool == "set_language")
    {
        const auto language = needText (args, "language");
        if (language != "ja" && language != "en")
            fail ("\"language\" must be ja or en.");
        const auto id = findTrack (state(), needText (args, "track_id"))["id"];
        call (object ({ { "type", "vocal.setLanguage" }, { "trackId", id }, { "language", language } }));
        return ok();
    }

    if (tool == "move_clip")
    {
        const auto song = state();
        const auto clip = findClip (song, needText (args, "clip_id"));
        auto command = object ({ { "type", "clip.move" }, { "id", clip["id"] },
                                 { "start", inRange (needNumber (args, "start_beat"), 0, 100000, "start_beat") * secondsPerBeat (song) } });
        if (args["track_id"].isString())
            command.getDynamicObject()->setProperty ("trackId", findTrack (song, args["track_id"].toString())["id"]);
        call (command);
        return ok();
    }

    if (tool == "delete_clip")
    {
        const auto clip = findClip (state(), needText (args, "clip_id"));
        mayDelete (clip["id"].toString(), "the clip \"" + clip["name"].toString() + "\"");
        call (object ({ { "type", "clip.delete" }, { "id", clip["id"] } }));
        return ok();
    }

    if (tool == "set_volume")
    {
        const auto target = needText (args, "track_id");
        const auto db = inRange (needNumber (args, "db"), -60, 6, "db");

        if (target == "master")
            call (object ({ { "type", "master.setVolume" }, { "db", db } }));
        else
            call (object ({ { "type", "track.setVolume" }, { "id", findTrack (state(), target)["id"] }, { "db", db } }));
        return ok();
    }

    if (tool == "set_pan")
    {
        const auto id = findTrack (state(), needText (args, "track_id"))["id"];
        call (object ({ { "type", "track.setPan" }, { "id", id }, { "pan", inRange (needNumber (args, "pan"), -1, 1, "pan") } }));
        return ok();
    }

    if (tool == "set_mute" || tool == "set_solo")
    {
        const auto id = findTrack (state(), needText (args, "track_id"))["id"];
        call (object ({ { "type", tool == "set_mute" ? "track.setMute" : "track.setSolo" }, { "id", id }, { "on", needFlag (args, "on") } }));
        return ok();
    }

    if (tool == "add_effect")
    {
        const auto target = needText (args, "track_id");
        const auto targetId = target == "master" ? juce::var ("master") : findTrack (state(), target)["id"];
        const auto id = call (object ({ { "type", "plugin.add" }, { "target", targetId }, { "effect", needText (args, "effect") } }))["id"];
        return ok ({ { "effect_id", id } });
    }

    if (tool == "get_effect")
    {
        const auto effect = findEffect (state(), needText (args, "effect_id"));
        juce::Array<juce::var> params;
        if (auto* ps = effect["params"].getArray())
            for (const auto& p : *ps)
                params.add (object ({ { "id", p["id"] }, { "name", p["name"] }, { "value", p["value"] },
                                      { "min", p["min"] }, { "max", p["max"] }, { "shown", p["text"] } }));
        return ok ({ { "effect_id", effect["id"] }, { "name", effect["name"] }, { "enabled", effect["enabled"] }, { "params", params } });
    }

    if (tool == "set_effect_param")
    {
        const auto effect = findEffect (state(), needText (args, "effect_id"));
        const auto param = needText (args, "param");
        const auto value = needNumber (args, "value");

        auto known = false;
        if (auto* ps = effect["params"].getArray())
            for (const auto& p : *ps)
                if (p["id"].toString() == param)
                {
                    known = true;
                    inRange (value, (double) p["min"], (double) p["max"], "value");
                }

        if (! known)
            fail ("The effect has no parameter \"" + param + "\". Call get_effect for its parameters.");

        call (object ({ { "type", "plugin.setParam" }, { "id", effect["id"] }, { "param", param }, { "value", value } }));
        return ok();
    }

    if (tool == "remove_effect")
    {
        const auto effect = findEffect (state(), needText (args, "effect_id"));
        call (object ({ { "type", "plugin.remove" }, { "id", effect["id"] } }));
        return ok();
    }

    if (tool == "add_send")
    {
        const auto song = state();
        const auto id = findTrack (song, needText (args, "track_id"))["id"];
        auto command = object ({ { "type", "send.add" }, { "trackId", id }, { "db", inRange (optionalNumber (args, "db", -6.0), -60, 6, "db") } });

        if (args["bus_id"].isString())
            command.getDynamicObject()->setProperty ("busId", findTrack (song, args["bus_id"].toString())["id"]);
        else
            command.getDynamicObject()->setProperty ("newBus", true);

        const auto reply = call (command);
        if (! args["bus_id"].isString())
            madeIds.add (reply["busId"].toString());
        return ok ({ { "send_id", reply["id"] }, { "bus_id", reply["busId"] } });
    }

    if (tool == "play")
    {
        if (args.hasProperty ("from_beat"))
            call (object ({ { "type", "transport.seek" },
                            { "time", inRange (needNumber (args, "from_beat"), 0, 100000, "from_beat") * secondsPerBeat (state()) } }));
        call (object ({ { "type", "transport.play" } }));
        return ok();
    }

    if (tool == "stop")
    {
        call (object ({ { "type", "transport.stop" } }));
        return ok();
    }

    fail ("There is no tool \"" + tool + "\".");
}

} // namespace label::ai
