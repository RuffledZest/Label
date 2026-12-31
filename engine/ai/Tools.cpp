#include "ai/Tools.h"
#include "ai/Music.h"
#include "ai/SoundReport.h"
#include "ai/SongTime.h"

#include <algorithm>
#include <set>

#include <cmath>
#include <initializer_list>
#include <map>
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

    // Label's own sounds and effects, by the ids instruments::presets() and effects::list() have.
    // Written out here because LabelMCP has these tools without the audio engine; AiToolsTests checks
    // that nothing is missing. (The sampler is left out: it is silent until the user gives it a file.)
    juce::var sound (const char* description)
    {
        return oneOf (description, { "keys", "bass", "lead", "pad", "drums", "electric-piano", "organ", "clav", "sub-bass", "acid-bass", "wide-bass",
                                     "square-lead", "soft-lead", "supersaw", "warm-pad", "glass-pad", "air-pad", "pluck", "harp", "marimba",
                                     "strings", "brass", "flute", "bell", "music-box", "kit-boom", "kit-dance", "kit-lofi",
                                     "koto", "shamisen", "biwa", "shakuhachi", "shinobue", "kit-taiko" });
    }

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
              "Reads the song: tempo, time signature, and every track with its id, kind, mix settings, effects and clips (positions in beats). A track of kind \"folder\" holds the tracks whose in_folder is its id: they play through its volume, pan, mute and solo (a folder with vca true doesn't mix them: its volume moves each of its tracks' volumes by as many dB, and it has no pan). Call this first, and again after changes when you need ids.",
              arguments ({}, {}) },
            { "get_notes",
              "Reads a MIDI or vocal clip's notes (pitch, start and length in beats from the clip's start, velocity, lyric).",
              arguments ({ { "clip_id", text (clipId) } }, { "clip_id" }) },
            { "set_tempo",
              "Sets the tempo: the song's starting tempo, or with from_bar a tempo change at the start of that bar (it lasts until the next change). For a gradual speeding up or slowing down, set the tempo it ends at first, then the one it starts from with glide_to_next. Clips and notes keep their bars and beats. get_song lists the changes as tempo_changes.",
              arguments ({ { "bpm", number ("Beats per minute, 20-400.") },
                           { "from_bar", integer ("Optional: the bar the tempo starts at (bars count from 1; 1 or none = the song's starting tempo).") },
                           { "glide_to_next", flag ("Optional: true to glide gradually to the next tempo change, false to hold this tempo until it.") } },
                         { "bpm" }) },
            { "remove_tempo_change", "Removes the tempo change at the start of a bar: the tempo before it carries on.",
              arguments ({ { "at_bar", integer ("The bar the change starts at (2 or later).") } }, { "at_bar" }) },
            { "set_marker", "Names the start of a section (Intro, Verse, Chorus...): puts a marker at the start of a bar, or renames the one there. Markers show above the tracks and the user jumps between them.",
              arguments ({ { "name", text ("The section's name.") }, { "at_bar", integer ("The bar it starts at (bars count from 1).") } },
                         { "name", "at_bar" }) },
            { "edit_section",
              "Duplicates, deletes or moves a section: the stretch from a marker to the next one (the last marker's: to the end). Every track's clips, automation, tempo and markers in it go along, and what follows moves to make room or close the gap. Name the sections with set_marker first.",
              arguments ({ { "marker", text ("The section's marker, by name (as get_song lists them).") },
                           { "action", object ({ { "type", "string" }, { "enum", juce::Array<juce::var> { "duplicate", "delete", "move" } },
                                                 { "description", "duplicate: a copy right after it; delete; move: before the marker in 'before' (or to the end)." } }) },
                           { "before", text ("For move: the marker it goes before, by name. Leave out to move it to the end.") } },
                         { "marker", "action" }) },
            { "set_time_signature", "Sets the song's time signature.",
              arguments ({ { "numerator", integer ("Beats per bar, 1-32.") }, { "denominator", integer ("The beat's note value: 2, 4, 8 or 16.") } },
                         { "numerator", "denominator" }) },
            { "add_track",
              "Adds a track. An instrument track plays MIDI clips with a built-in sound; a vocal track sings MIDI clips with lyrics in the voice the user last chose (set_voice changes it); a bus takes sends from other tracks. Returns its id.",
              arguments ({ { "kind", oneOf ("What the track is.", { "instrument", "vocal", "bus" }) },
                           { "preset", sound ("Instrument tracks: the sound. drums and the kit- ones are drum kits, one drum per note.") },
                           { "name", text ("A name for the track.") } },
                         { "kind" }) },
            { "set_sound", "Gives an instrument track another sound, in place of the one it has: a built-in one, or one of the user's own instrument plugins (give sound or plugin_id). Its clips, effects and mix stay.",
              arguments ({ { "track_id", text (trackId) }, { "sound", sound ("The sound. drums and the kit- ones are drum kits, one drum per note.") },
                           { "plugin_id", text ("Instead of sound: an instrument plugin's id, from list_plugins.") } }, { "track_id" }) },
            { "rename_track", "Renames a track.",
              arguments ({ { "track_id", text (trackId) }, { "name", text ("The new name.") } }, { "track_id", "name" }) },
            { "delete_track", "Deletes a track and its clips. Deleting a track the user made asks the user first.",
              arguments ({ { "track_id", text (trackId) } }, { "track_id" }) },
            { "add_folder",
              "Adds a folder track. Its tracks play through its volume, pan, mute and solo, so one fader turns a whole section up or down. With track_ids, those tracks go into it in that order and it takes the first one's place; otherwise it goes at the end, empty. Folders can't hold folders or buses. Returns its id.",
              arguments ({ { "name", text ("A name for the folder, such as \"Drums\" or \"Backing vocals\".") },
                           { "track_ids", object ({ { "type", "array" }, { "items", text (trackId) }, { "description", "Tracks to put in it." } }) } },
                         {}) },
            { "move_track",
              "Moves a track or folder in the track list (the mixer follows). With before_track_id it goes in front of that track, joining its folder if it is in one; with into_folder_id it goes to the end of that folder; with neither it goes to the end of the song, outside any folder.",
              arguments ({ { "track_id", text (trackId) },
                           { "before_track_id", text ("The track it goes in front of, from get_song.") },
                           { "into_folder_id", text ("A folder's id, from get_song.") } },
                         { "track_id" }) },
            { "unpack_folder", "Moves a folder's tracks out to where the folder was and removes the folder (its own volume and pan go with it; the tracks and their clips stay).",
              arguments ({ { "folder_id", text ("The folder's id, from get_song.") } }, { "folder_id" }) },
            { "set_track_colour", "Sets a track's or folder's colour in the arrangement and the mixer.",
              arguments ({ { "track_id", text (trackId) }, { "colour", text ("#rrggbb, such as \"#4f9dde\".") } }, { "track_id", "colour" }) },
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
              "Sings a lyric line on a vocal clip: one syllable per note in time order. Japanese is split into kana. An English word goes on its first syllable's note and holds \"+\" on one more note for each further syllable, so \"amazing grace\" needs four notes: count syllables, not words. With create_notes, missing notes are added after the last one.",
              arguments ({ { "clip_id", text (clipId) }, { "text", text ("The lyric line.") }, { "create_notes", flag ("Add notes for syllables beyond the last note.") } },
                         { "clip_id", "text" }) },
            { "list_voices", "Lists the voices the user has added to Label, by name, for set_voice. kind is utau (recordings) or diffsinger (neural).",
              arguments ({}, {}) },
            { "set_voice", "Chooses the voice a vocal track sings with, from list_voices. Only voices the user has added: Label's users bring their own.",
              arguments ({ { "track_id", text (trackId) }, { "voice", text ("The voice's name, as list_voices gives it.") } },
                         { "track_id", "voice" }) },
            { "set_language", "Sets the language a vocal track sings in.",
              arguments ({ { "track_id", text (trackId) }, { "language", text ("ja, en, or another language its voice names, as list in get_song (vocal.voice.languages).") } }, { "track_id", "language" }) },
            { "move_clip", "Moves a clip to another time, and optionally to another track. With ripple on (get_song's ripple), the clips after it on its track move by as much: re-read get_song before the next move.",
              arguments ({ { "clip_id", text (clipId) }, { "start_beat", number ("The new start, in beats from the start of the song.") },
                           { "track_id", text ("The track to move it to (optional).") } },
                         { "clip_id", "start_beat" }) },
            { "delete_clip", "Deletes a clip. Deleting a clip the user made asks the user first. With ripple on (get_song's ripple), the clips after it on its track move up to close the gap.",
              arguments ({ { "clip_id", text (clipId) } }, { "clip_id" }) },
            { "set_volume", "Sets a track's volume, or the master's (track_id \"master\").",
              arguments ({ { "track_id", text ("A track's id, or \"master\".") }, { "db", number ("Decibels, -60 to +6; 0 is unchanged.") } }, { "track_id", "db" }) },
            { "set_pan", "Sets a track's pan.",
              arguments ({ { "track_id", text (trackId) }, { "pan", number ("-1 (left) to 1 (right), 0 centre.") } }, { "track_id", "pan" }) },
            { "set_mute", "Mutes or unmutes a track.",
              arguments ({ { "track_id", text (trackId) }, { "on", flag ("true mutes.") } }, { "track_id", "on" }) },
            { "set_solo", "Solos or unsolos a track.",
              arguments ({ { "track_id", text (trackId) }, { "on", flag ("true solos.") } }, { "track_id", "on" }) },
            { "list_plugins", "Lists the user's own third-party plugins (VST3, CLAP, Audio Units) that Label has found, with their ids: effects for add_effect, instruments for set_sound. Use one when the user names it or asks for their plugins; otherwise Label's own effects do.",
              arguments ({ { "find", text ("Optional: part of a plugin's or its maker's name.") } }, {}) },
            { "add_effect", "Adds an effect to a track (or \"master\"): one of Label's built-in ones, or one of the user's plugins. Give effect or plugin_id, not both. arpeggiator plays held chords one note at a time, and chords plays a whole chord of the song's key for each note; both on instrument tracks only. Returns its id.",
              arguments ({ { "track_id", text ("A track's id, or \"master\".") },
                           { "effect", oneOf ("The effect.", { "eq", "compressor", "limiter", "reverb", "delay", "filter", "pitch", "chorus", "phaser", "gate", "deesser", "saturation", "arpeggiator", "chords" }) },
                           { "plugin_id", text ("Instead of effect: a plugin's id, from list_plugins.") } },
                         { "track_id" }) },
            { "get_effect", "Reads an effect's parameters (id, name, value, range, the value as shown), a third-party plugin's or instrument's too. Those can have hundreds: 40 come at a time and matching says how many there are, so use find. automated ones follow a curve, which overrides what you set.",
              arguments ({ { "effect_id", text ("The effect's id, from get_song.") },
                           { "find", text ("Optional: words in the parameter's name, such as \"attack\" or \"band 2 gain\".") },
                           { "first", integer ("Optional: skip this many matches, for the next ones.") } }, { "effect_id" }) },
            { "set_effect_param", "Sets one parameter of an effect. Give shown, what it should read, whenever you know it: Label finds the value for it. A third-party plugin's own values run from 0 to 1 and don't say what they mean, so don't guess them. Returns what it reads now.",
              arguments ({ { "effect_id", text ("The effect's id.") }, { "param", text ("The parameter's id, from get_effect.") },
                           { "shown", text ("What it should read, with its unit as get_effect shows it: \"-12 dB\", \"1.2 kHz\", \"30 %\", \"Low Pass\".") },
                           { "value", number ("Instead of shown: a value within the parameter's range, from get_effect.") } },
                         { "effect_id", "param" }) },
            { "remove_effect", "Removes an effect.",
              arguments ({ { "effect_id", text ("The effect's id.") } }, { "effect_id" }) },
            { "add_send", "Sends a track to a bus (a new one when bus_id is left out). Returns the send's and the bus's ids.",
              arguments ({ { "track_id", text (trackId) }, { "bus_id", text ("An existing bus track's id (optional).") },
                           { "db", number ("The send level in dB, default -6.") } },
                         { "track_id" }) },
            { "set_output", "Makes a track, folder or bus play into a bus instead of the master, so several tracks can share the bus's effects and fader. Leave bus_id out for a new bus, or give \"master\" to go back. Returns the bus's id.",
              arguments ({ { "track_id", text (trackId) }, { "bus_id", text ("An existing bus track's id, or \"master\" (optional).") } }, { "track_id" }) },
            { "edit_notes",
              "Changes some notes of a clip without resending the rest: add new notes, change notes by their index (from get_notes: only the fields you give change; everything else about the note, its lyric and how it's sung included, stays), remove notes by index. Indexes are the clip's order before this call: read the clip again before another edit.",
              arguments ({ { "clip_id", text (clipId) },
                           { "add", object ({ { "type", "array" }, { "items", noteSchema() }, { "description", "Notes to add." } }) },
                           { "change", object ({ { "type", "array" }, { "description", "Notes to change: an index and the fields that change." },
                                                 { "items", object ({ { "type", "object" }, { "required", list ({ "index" }) }, { "additionalProperties", false },
                                                                      { "properties", object ({ { "index", integer ("The note's index from get_notes.") },
                                                                                                { "pitch", integer ("New MIDI pitch.") }, { "start", number ("New start, beats from the clip's start.") },
                                                                                                { "length", number ("New length in beats.") }, { "velocity", integer ("1-127.") },
                                                                                                { "lyric", text ("New lyric (vocal tracks).") } }) } }) } }) },
                           { "remove", object ({ { "type", "array" }, { "items", integer ("An index from get_notes.") }, { "description", "Indexes of notes to remove." } }) } },
                         { "clip_id" }) },
            { "transform_notes",
              "Changes many notes at once with exact maths, for fixes like \"up a third in key\", \"tighten the timing\", \"softer\", \"everything a bar later\", \"legato\". Aim it at clips, whole tracks or the user's selection, optionally only within a bar range. Pitch first (semitones, scale steps in a key, or snapping into the key), then time (shift, quantize), then velocity, then length. Every note keeps its lyric and how it's sung. Returns what changed in each clip.",
              arguments ({ { "clip_ids", object ({ { "type", "array" }, { "items", text (clipId) }, { "description", "These clips." } }) },
                           { "track_ids", object ({ { "type", "array" }, { "items", text (trackId) }, { "description", "Every MIDI clip on these tracks." } }) },
                           { "selection", flag ("The clips the user has selected.") },
                           { "from_bar", integer ("Only notes starting in this bar or later (bars count from 1).") },
                           { "to_bar", integer ("Only notes starting in this bar or earlier.") },
                           { "transpose_semitones", integer ("Move pitches by semitones (12 = an octave up).") },
                           { "scale_steps", integer ("Move pitches by steps of the key's scale (2 = up a third), staying in key.") },
                           { "key", text ("The key for scale_steps and keep_in_key, e.g. \"A minor\" or \"D harmonic minor\" (default: the song's key if the user chose one, else the key Label hears).") },
                           { "keep_in_key", flag ("Snap every pitch into the key's scale.") },
                           { "shift_beats", number ("Move notes later (negative: earlier) by beats.") },
                           { "quantize_grid", number ("Pull starts toward a grid, in beats (0.25 = 16ths in 4/4).") },
                           { "quantize_strength", number ("0-1, how far toward the grid (default 1).") },
                           { "quantize_swing", number ("0-1, swing with the quantize: every second grid line later, by up to a third of a step (1 = triplet feel; default 0).") },
                           { "velocity_scale", number ("Multiply velocities (0.8 = softer).") },
                           { "velocity_add", integer ("Add to velocities (negative: softer).") },
                           { "set_velocity", integer ("Every velocity to this (1-127).") },
                           { "length_scale", number ("Multiply lengths (0.5 = more staccato).") },
                           { "set_length", number ("Every length to this many beats.") },
                           { "legato", flag ("Each note lasts until the next one starts.") } },
                         {}) },
            { "analyze_clip",
              "What a clip holds musically: its key, chords by bar, pitch range, notes per bar, how tight to the grid it is, its velocities and lyrics. Use it before reworking a part.",
              arguments ({ { "clip_id", text (clipId) } }, { "clip_id" }) },
            { "set_lane",
              "Draws one controller lane of a MIDI clip on an instrument track: mod wheel \"cc1\", expression \"cc11\", sustain \"cc64\" (127 down, 0 up), any CC as \"ccN\" (0-127), or \"pitchBend\" (-8192 to 8191, 0 = centre). Points are [beat, value] pairs, beats from the clip's start like notes; each value holds until the next (MIDI sends steps: for a swell or a bend give a point every 16th or so, and end a bend back at 0). Replaces the whole lane; an empty list clears it. get_notes lists a clip's lanes.",
              arguments ({ { "clip_id", text (clipId) },
                           { "lane", text ("\"cc1\", \"cc11\", \"cc64\", any \"ccN\", or \"pitchBend\".") },
                           { "points", object ({ { "type", "array" }, { "description", "[beat, value] pairs." },
                                                 { "items", object ({ { "type", "array" }, { "items", object ({ { "type", "number" } }) },
                                                                      { "minItems", 2 }, { "maxItems", 2 } }) } }) } },
                         { "clip_id", "lane", "points" }) },
            { "choose_take",
              "A loop-recorded MIDI clip keeps each pass as a take (get_song shows a clip's takes as count and playing, numbered from 1, oldest first). play: make another take the clip's notes; delete: remove one take (asks the user first); keep_only: keep the playing take and drop the rest (asks the user first).",
              arguments ({ { "clip_id", text (clipId) },
                           { "action", oneOf ("What to do.", { "play", "delete", "keep_only" }) },
                           { "take", integer ("The take's number, from 1 (play and delete).") } },
                         { "clip_id", "action" }) },
            { "duplicate_bars",
              "Copies a range of bars (all MIDI and vocal tracks, or the ones given) onto new clips starting at another bar: for repeating a chorus or extending a section. The originals stay as they are.",
              arguments ({ { "from_bar", integer ("First bar to copy (bars count from 1).") }, { "to_bar", integer ("Last bar to copy.") },
                           { "to", integer ("The bar the copy starts at.") },
                           { "track_ids", object ({ { "type", "array" }, { "items", text (trackId) }, { "description", "Only these tracks." } }) } },
                         { "from_bar", "to_bar", "to" }) },
            { "measure_sound",
              "Measures how the song sounds: Label renders it, as an export would, and reads the figures (the user hears nothing; playback stops, and a long song takes a minute or more). Use it to judge a mix by numbers rather than by its fader values: before and after changing levels, EQ, compression or the master, and for any question about loudness. what \"mix\" is the whole song through the master; \"tracks\" gives each track and bus on its own, as loud as it is in the mix, to compare them; \"causes\" finds which tracks make it too loud (peak), boomy, muddy, nasal (honk), harsh or sharp: without is how many dB lower the mix is there without that track, negative when it gets louder because the track cancels others. lufs is loudness over the whole length (streaming services play songs at about -14; a master there or louder needs true_peak_db at -1 or lower). tone_db is how much of the sound each frequency range holds, in dB below all of it: compare tracks to find two that crowd the same range, or a mix before and after. In stereo, width is 0 (mono) to 1, correlation below 0 means the sides cancel, balance is -1 (left) to 1 (right). check lists likely faults. The same song can measure up to 1 dB differently from one render to the next (an effect or plugin with random movement): make nothing of a smaller difference.",
              arguments ({ { "what", oneOf ("The whole mix (default), each track and bus alone, or which tracks cause a problem.", { "mix", "tracks", "causes" }) },
                           { "track_ids", object ({ { "type", "array" }, { "items", text (trackId) }, { "description", "With what \"tracks\": only these (it is quicker)." } }) },
                           { "from_bar", integer ("Optional: the first bar to measure (bars count from 1), such as the chorus's.") },
                           { "to_bar", integer ("Optional: the last bar to measure (itself included).") } },
                         {}) },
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
        /** What the user is asked to agree to: { verb: "delete" or "unpack", what }. */
        juce::var confirm = {};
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

    /** The track a clip is on (void if there is none). */
    juce::var trackOfClip (const juce::var& song, const juce::String& id)
    {
        if (auto* tracks = song["tracks"].getArray())
            for (const auto& t : *tracks)
                if (auto* clips = t["clips"].getArray())
                    for (const auto& c : *clips)
                        if (c["id"].toString() == id)
                            return t;
        return {};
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

    /** A third-party plugin that isn't running has no controls to read or set. */
    void needWorking (const juce::var& effect)
    {
        const auto name = effect["name"].toString();
        if ((bool) effect["absent"])
            fail (name + " isn't on this computer, so its settings can't be reached.");
        if ((bool) effect["crashed"])
            fail (name + " has crashed. The user can reload it on its card in the mixer.");
    }

    double round3 (double v)    { return std::round (v * 1000.0) / 1000.0; }

    /** A clip's length in seconds when it holds `beats` beats from its start (on the tempo map). */
    double clipLengthFor (const juce::var& song, const juce::var& clip, double beats)
    {
        const SongTime time (song);
        return time.secondsIn (time.beatAt ((double) clip["start"]), beats);
    }

    juce::var summariseClip (const juce::var& clip, const SongTime& time)
    {
        auto summary = object ({ { "id", clip["id"] }, { "kind", clip["kind"] }, { "name", clip["name"] },
                                 { "start_beat", round3 (time.beatAt ((double) clip["start"])) },
                                 { "length_beats", round3 (time.beatsIn ((double) clip["start"], (double) clip["length"])) } });

        // One that repeats: its notes are one pass, "loop_length_beats" long.
        if (clip["loop"].isObject())
            summary.getDynamicObject()->setProperty ("loop_length_beats", round3 (clip["kind"].toString() == "midi"
                ? (double) clip["loop"]["length"] : time.beatsIn ((double) clip["start"], (double) clip["loop"]["length"])));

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

        // A vocal clip sung by its own voice rather than its track's.
        if (clip["voice"].isObject())
            summary.getDynamicObject()->setProperty ("voice", clip["voice"]["name"]);

        // Controller lanes with events (get_notes has their points), and loop-recorded takes.
        if (auto* lanes = clip["controllers"].getDynamicObject(); lanes != nullptr && ! lanes->getProperties().isEmpty())
        {
            juce::StringArray names;
            for (const auto& p : lanes->getProperties())
                names.add (p.name.toString());
            summary.getDynamicObject()->setProperty ("lanes", names.joinIntoString (" "));
        }
        // (A take folder's "takes" is a list of recordings, not this.)
        if (clip["kind"].toString() == "midi" && clip["takes"].getDynamicObject() != nullptr)
            summary.getDynamicObject()->setProperty ("takes", object ({ { "count", clip["takes"]["count"] },
                                                                        { "playing", (int) clip["takes"]["current"] + 1 } }));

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
        const SongTime time (song);
        juce::Array<juce::var> tracks;

        if (auto* all = song["tracks"].getArray())
        {
            for (const auto& t : *all)
            {
                juce::Array<juce::var> clips;
                if (auto* cs = t["clips"].getArray())
                    for (const auto& c : *cs)
                        clips.add (summariseClip (c, time));

                juce::Array<juce::var> sends;
                if (auto* ss = t["sends"].getArray())
                    for (const auto& s : *ss)
                        sends.add (object ({ { "id", s["id"] }, { "bus_id", s["busId"] }, { "db", s["levelDb"] } }));

                auto track = object ({ { "id", t["id"] }, { "name", t["name"] }, { "kind", t["kind"] },
                                       { "volume_db", round3 ((double) t["volumeDb"]) }, { "pan", round3 ((double) t["pan"]) },
                                       { "mute", t["mute"] }, { "solo", t["solo"] }, { "colour", t["colour"] },
                                       { "plugins", summarisePlugins (t["plugins"]) }, { "sends", sends }, { "clips", clips } });

                if (t.hasProperty ("outputId"))
                    track.getDynamicObject()->setProperty ("plays_into", t["outputId"]); // else the master, or its folder

                if (const auto& vocal = t["vocal"]; vocal.isObject())
                {
                    auto* o = track.getDynamicObject();
                    o->setProperty ("voice", vocal["voice"].isObject() ? vocal["voice"]["name"] : vocal["voice"]);
                    o->setProperty ("language", vocal["language"]);
                }

                // Folders (arranging step 4b): a folder's tracks play through its volume, pan,
                // mute and solo; a track in one names it.
                if (t["parent"].isString())
                    track.getDynamicObject()->setProperty ("in_folder", t["parent"]);

                // A VCA folder (mixing step 4): its volume moves its tracks' volumes; no pan.
                if ((bool) t["vca"])
                    track.getDynamicObject()->setProperty ("vca", true);

                tracks.add (track);
            }
        }

        // The tempo map, by bar: only when the tempo changes along the song.
        juce::Array<juce::var> tempoChanges;
        if (time.hasChanges())
            for (const auto& c : time.changes())
                if (c.beat > 0 || c.ramp)
                {
                    auto change = object ({ { "bar", time.barAt (c.beat + 1.0e-6) },
                                            { "beat", round3 (c.beat) }, { "bpm", round3 (c.bpm) } });
                    if (c.ramp)
                        change.getDynamicObject()->setProperty ("glides_to_next", true);
                    tempoChanges.add (change);
                }

        const auto& sig = song["timeSignature"];
        auto summary = object ({ { "bpm", round3 (time.startBpm()) }, { "time_signature", sig },
                         { "ripple", (bool) song["ripple"] },
                         { "beats_per_bar", sig.size() > 0 ? sig[0] : juce::var (4) },
                         { "length_beats", round3 (time.beatAt ((double) song["end"])) },
                         { "master", object ({ { "volume_db", round3 ((double) song["master"]["volumeDb"]) },
                                               { "plugins", summarisePlugins (song["master"]["plugins"]) } }) },
                         { "tracks", tracks } });
        if (! tempoChanges.isEmpty())
            summary.getDynamicObject()->setProperty ("tempo_changes", tempoChanges);

        // Time-signature changes by bar (arranging step 2): only when there are some.
        if (auto* meters = song["timeSignatures"].getArray(); meters != nullptr && meters->size() > 1)
        {
            juce::Array<juce::var> list;
            for (int i = 1; i < meters->size(); ++i)
                list.add (object ({ { "bar", (*meters)[i]["bar"] }, { "beats_per_bar", (*meters)[i]["numerator"] } }));
            summary.getDynamicObject()->setProperty ("time_signature_changes", list);
        }

        // The key the user chose (daw/SongKey): only when there is one.
        if (const auto& chosen = song["key"]; chosen.isObject())
            summary.getDynamicObject()->setProperty ("key", music::songKeyName ((int) chosen["root"], chosen["scale"].toString()));

        // Markers (arranging step 3), where sections start: only when there are some.
        if (auto* markerList = song["markers"].getArray(); markerList != nullptr && ! markerList->isEmpty())
        {
            juce::Array<juce::var> list;
            for (const auto& m : *markerList)
                list.add (object ({ { "name", m["name"] }, { "at", barOf ((double) m["beat"], time) } }));
            summary.getDynamicObject()->setProperty ("markers", list);
        }
        return summary;
    }
}

namespace
{
    void set (juce::var& o, const juce::Identifier& name, const juce::var& value)
    {
        if (auto* d = o.getDynamicObject())
            d->setProperty (name, value);
    }

    /** A clip's notes, each a full copy (lyric and how it's sung included), so a change to some
        fields keeps the rest exactly. */
    juce::Array<juce::var> copyNotes (const juce::var& clip)
    {
        juce::Array<juce::var> out;
        if (auto* ns = clip["notes"].getArray())
            for (const auto& n : *ns)
                out.add (n.getDynamicObject() != nullptr ? juce::var (n.getDynamicObject()->clone().release()) : n);
        return out;
    }

    double notesEnd (const juce::Array<juce::var>& notes)
    {
        double end = 0;
        for (const auto& n : notes)
            end = std::max (end, (double) n["start"] + (double) n["length"]);
        return end;
    }

    juce::String barsLabel (double startBeat, double lengthBeats, const SongTime& time)
    {
        const auto first = time.barAt (startBeat + 1.0e-6);
        const auto last = std::max (first, time.barAt (startBeat + lengthBeats - 1.0e-6));
        return first >= last ? "bar " + juce::String (first) : "bars " + juce::String (first) + "-" + juce::String (last);
    }

    bool hasCurves (const juce::var& clip)
    {
        if (auto* o = clip["curves"].getDynamicObject())
            for (const auto& p : o->getProperties())
                if (p.value.size() > 0)
                    return true;
        return false;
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
        "- Instrument tracks play a built-in sound: keys, bass, lead, pad, drums and the more particular ones "
        "add_track lists; set_sound changes it. On a drums track (or a kit- sound) each "
        "pitch is one drum: 36 kick, 37 rim, 38 snare, 39 clap, 40 tight snare, 42 closed hi-hat, 44 pedal "
        "hi-hat, 46 open hi-hat (the other two stop it), 41, 43, 45, 47, 48 and 50 toms from low to high, 49 "
        "crash, 51 ride; no other pitch sounds. Drum hits play to their end whatever the note's length, so "
        "short notes (0.25 beats) do. Accent with velocity. Keep each other part in its register: bass lines E1-G3 "
        "(MIDI 28-55, roots mostly E1-C3, octave jumps included), keys and pads C3-C6, leads C4-C6.\n"
        "- Vocal tracks sing their notes' lyrics: one syllable per note (Japanese in kana or romaji, "
        "English as words, a word of several syllables on its first note with \"+\" on one note for each "
        "further syllable; \"+\" also holds the previous sound). Keep sung melodies in a singable range, "
        "roughly C3-C5 for most voices.\n"
        "- You can't open links or hear audio: if the user shares one, say so instead of guessing what's "
        "in it, and ask them to describe it (key, tempo, feel) or play it into a track.\n"
        "- For how the song itself sounds, measure_sound gives you figures: use it before you mix or master, act on "
        "what it shows, and measure again to see that the change did what you meant. Say what the figures "
        "mean in plain words, and don't claim to have heard the song.\n"
        "- Don't write out copyrighted songs' melodies or lyrics, even when asked or sent a link; offer "
        "something original in that style instead. Traditional and public-domain songs (folk songs, "
        "nursery rhymes, classical pieces) are fine.\n"
        "- When you can't do what was asked, change nothing: say why, offer what you can do instead, and "
        "wait for the user to say yes before writing it.\n"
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

std::vector<ToolRunner::Voice> ToolRunner::usableVoices()
{
    const auto known = call (object ({ { "type", "vocal.voices" }, { "usable", true } }))["voices"];
    std::vector<Voice> voices;
    for (int i = 0; i < known.size(); ++i)
        voices.push_back ({ known[i]["name"].toString().trim(), known[i]["kind"].toString(), known[i]["path"].toString() });

    // Two of the same name: "Teto" and "Teto (2)", by folder, since Label's order changes with use.
    std::sort (voices.begin(), voices.end(), [] (const Voice& a, const Voice& b)
    {
        const auto byName = a.name.compareIgnoreCase (b.name);
        return byName != 0 ? byName < 0 : a.path < b.path;
    });

    juce::String before;
    int count = 0;
    for (auto& voice : voices)
    {
        count = voice.name.equalsIgnoreCase (before) ? count + 1 : 1;
        before = voice.name;
        if (count > 1)
            voice.name << " (" << count << ")";
    }
    return voices;
}

juce::var ToolRunner::state()
{
    return call (object ({ { "type", "project.state" } }))["state"];
}

juce::var ToolRunner::findPlugin (const juce::String& id, bool instrument)
{
    const auto known = call (object ({ { "type", "plugins.list" } }))["plugins"];
    if (auto* all = known.getArray())
        for (const auto& p : *all)
            if (p["id"].toString() == id)
            {
                if ((bool) p["instrument"] == instrument)
                    return p;
                fail (p["name"].toString() + (instrument ? " is an effect: use add_effect." : " is an instrument: use set_sound on an instrument track."));
            }

    fail ("There is no plugin \"" + id + "\". Call list_plugins for the ids.");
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
        if (f.confirm.isObject())
            out.getDynamicObject()->setProperty ("confirm", f.confirm);
        return out;
    }
}

bool ToolRunner::isSlow (const juce::String& tool)    { return tool == "measure_sound"; }

void ToolRunner::start (const juce::String& tool, const juce::var& args, std::function<void (juce::var)> done)
{
    if (! isSlow (tool))
        return done (run (tool, args));

    juce::var command;
    try
    {
        command = measureCommand (args.isObject() ? args : object ({}));
    }
    catch (const Failure& f)
    {
        return done (object ({ { "ok", false }, { "error", f.message } }));
    }

    commands.sendSlow (command, [done = std::move (done), mix = command["what"].toString() == "mix", causes = command["what"].toString() == "causes"] (juce::var reply)
    {
        if (! (bool) reply["ok"])
            return done (object ({ { "ok", false }, { "error", reply["error"] } }));

        if (causes)
            return done (object ({ { "ok", true }, { "causes", reply["causes"] } }));

        juce::Array<juce::var> sounds;
        if (const auto* files = reply["sounds"].getArray())
        {
            for (const auto& f : *files)
            {
                auto report = soundReport (f["analysis"], mix);
                if (! mix)
                {
                    report.getDynamicObject()->setProperty ("track_id", f["trackId"]);
                    report.getDynamicObject()->setProperty ("name", f["name"]);
                }
                sounds.add (report);
            }
        }

        if (mix)
            return done (object ({ { "ok", true }, { "mix", sounds.isEmpty() ? juce::var() : sounds[0] } }));
        done (object ({ { "ok", true }, { "tracks", sounds } }));
    });
}

juce::var ToolRunner::measureCommand (const juce::var& args)
{
    const auto song = state();
    const auto what = args.hasProperty ("what") ? needText (args, "what") : juce::String ("mix");
    if (what != "mix" && what != "tracks" && what != "causes")
        fail ("\"what\" must be \"mix\", \"tracks\" or \"causes\".");

    auto command = object ({ { "type", "project.measure" }, { "what", what } });
    auto* out = command.getDynamicObject();

    if (const auto* ids = args["track_ids"].getArray(); ids != nullptr && ! ids->isEmpty())
    {
        if (what != "tracks")
            fail ("\"track_ids\" goes with what \"tracks\".");
        for (const auto& id : *ids)
            findTrack (song, id.toString());
        out->setProperty ("trackIds", args["track_ids"]);
    }

    if (args.hasProperty ("from_bar") || args.hasProperty ("to_bar"))
    {
        const SongTime time (song);
        const auto from = (int) inRange (optionalNumber (args, "from_bar", 1), 1, 100000, "from_bar");
        out->setProperty ("from", time.secondsAt (time.beatOfBar (from)));
        if (args.hasProperty ("to_bar"))
        {
            const auto to = (int) inRange (needNumber (args, "to_bar"), 1, 100000, "to_bar");
            if (to < from)
                fail ("\"to_bar\" must not be before \"from_bar\".");
            out->setProperty ("to", time.secondsAt (time.beatOfBar (to + 1)));
        }
    }
    return command;
}

juce::var ToolRunner::runChecked (const juce::String& tool, const juce::var& args)
{
    if (isSlow (tool))
        fail ("\"" + tool + "\" takes a while, so it can't be one of several calls sent together. Call it by itself.");

    const auto ok = [] (std::initializer_list<Field> fields = {}) { return object (fields); };
    // The user's own work (not made this turn) changes only with their OK. verb: what the
    // question asks ("delete", or "unpack" for a folder whose tracks stay).
    const auto mayChange = [this] (const juce::String& id, const juce::String& what, const juce::String& verb)
    {
        if (madeIds.contains (id) || (confirmDelete != nullptr && confirmDelete (what)))
            return;
        throw Failure { "The user didn't agree to " + verb + " " + what + ".", confirmDelete == nullptr,
                        object ({ { "verb", verb }, { "what", what } }) };
    };
    const auto mayDelete = [&] (const juce::String& id, const juce::String& what) { mayChange (id, what, "delete"); };

    if (tool == "get_song")
        return summariseSong (state());

    if (tool == "get_notes")
    {
        const auto song = state();
        const auto clip = findClip (song, needText (args, "clip_id"));
        const SongTime time (song);

        juce::Array<juce::var> notes;
        if (auto* ns = clip["notes"].getArray())
            for (const auto& n : *ns)
            {
                auto note = object ({ { "index", notes.size() }, { "pitch", n["pitch"] }, { "start", round3 ((double) n["start"]) },
                                      { "length", round3 ((double) n["length"]) }, { "velocity", n["velocity"] } });
                if (n["lyric"].isString())
                    note.getDynamicObject()->setProperty ("lyric", n["lyric"]);
                notes.add (note);
            }

        auto result = ok ({ { "clip_id", clip["id"] }, { "start_beat", round3 (time.beatAt ((double) clip["start"])) },
                            { "length_beats", round3 (time.beatsIn ((double) clip["start"], (double) clip["length"])) }, { "notes", notes } });

        // Controller lanes as [beat, value] pairs, as set_lane takes them.
        if (auto* lanes = clip["controllers"].getDynamicObject(); lanes != nullptr && ! lanes->getProperties().isEmpty())
        {
            auto out = object ({});
            for (const auto& p : lanes->getProperties())
            {
                juce::Array<juce::var> pairs;
                if (auto* flat = p.value.getArray())
                    for (int i = 0; i + 1 < flat->size(); i += 2)
                        pairs.add (juce::Array<juce::var> { round3 ((double) (*flat)[i]), (*flat)[i + 1] });
                out.getDynamicObject()->setProperty (p.name, pairs);
            }
            result.getDynamicObject()->setProperty ("lanes", out);
        }
        return result;
    }

    if (tool == "set_tempo")
    {
        const auto bpm = inRange (needNumber (args, "bpm"), 20, 400, "bpm");
        const auto bar = args.hasProperty ("from_bar") ? (int) inRange (needNumber (args, "from_bar"), 1, 10000, "from_bar") : 1;

        // (glide_to_next left out: as it was.)
        const auto glide = [&] (int index)
        {
            if (args["glide_to_next"].isBool())
                call (object ({ { "type", "tempo.ramp" }, { "index", index }, { "ramp", (bool) args["glide_to_next"] } }));
        };

        if (bar > 1)
        {
            // A change at that bar: the one already there, or a new one.
            const SongTime time (state());
            const auto beat = time.beatOfBar (bar);
            const auto changes = time.changes();

            for (size_t i = 1; i < changes.size(); ++i)
                if (std::abs (changes[i].beat - beat) < 1.0e-6)
                {
                    call (object ({ { "type", "tempo.set" }, { "index", (int) i }, { "bpm", bpm } }));
                    glide ((int) i);
                    return ok ({ { "bar", bar } });
                }

            call (object ({ { "type", "tempo.add" }, { "beat", beat }, { "bpm", bpm } }));
            glide ((int) std::count_if (changes.begin(), changes.end(), [&] (const auto& c) { return c.beat < beat; }));
            return ok ({ { "bar", bar } });
        }

        call (object ({ { "type", "tempo.set" }, { "index", 0 }, { "bpm", bpm } }));
        glide (0);
        return ok();
    }

    if (tool == "set_marker")
    {
        const auto name = needText (args, "name");
        const auto bar = (int) inRange (needNumber (args, "at_bar"), 1, 10000, "at_bar");
        const auto song = state();
        const auto beat = SongTime (song).beatOfBar (bar);

        // The one already at that bar is renamed; otherwise a new one.
        if (auto* list = song["markers"].getArray())
            for (const auto& m : *list)
                if (std::abs ((double) m["beat"] - beat) < 1.0e-6)
                {
                    call (object ({ { "type", "marker.set" }, { "id", m["id"] }, { "name", name } }));
                    return ok ({ { "bar", bar }, { "renamed", m["name"] } });
                }

        call (object ({ { "type", "marker.add" }, { "beat", beat }, { "name", name } }));
        return ok ({ { "bar", bar } });
    }

    if (tool == "edit_section")
    {
        const auto song = state();
        const auto markerId = [&] (const juce::String& name)
        {
            if (auto* list = song["markers"].getArray())
                for (const auto& m : *list)
                    if (m["name"].toString().equalsIgnoreCase (name.trim()))
                        return m["id"].toString();
            fail ("No marker is called \"" + name + "\". get_song lists the markers.");
        };

        const auto id = markerId (needText (args, "marker"));
        const auto action = needText (args, "action");

        if (action == "duplicate")
            call (object ({ { "type", "section.duplicate" }, { "id", id } }));
        else if (action == "delete")
            call (object ({ { "type", "section.delete" }, { "id", id } }));
        else if (action == "move")
            call (object ({ { "type", "section.move" }, { "id", id },
                            { "before", args["before"].toString().isEmpty() ? juce::String() : markerId (args["before"].toString()) } }));
        else
            fail ("action is duplicate, delete or move.");

        return ok();
    }

    if (tool == "remove_tempo_change")
    {
        const auto bar = (int) inRange (needNumber (args, "at_bar"), 2, 10000, "at_bar");
        const SongTime time (state());
        const auto beat = time.beatOfBar (bar);
        const auto changes = time.changes();

        for (size_t i = 1; i < changes.size(); ++i)
            if (std::abs (changes[i].beat - beat) < 1.0e-6)
            {
                call (object ({ { "type", "tempo.remove" }, { "index", (int) i } }));
                return ok();
            }

        fail ("There is no tempo change at the start of bar " + juce::String (bar) + ". get_song lists them as tempo_changes.");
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

    if (tool == "set_sound")
    {
        const auto id = findTrack (state(), needText (args, "track_id"))["id"];
        if (args["plugin_id"].isString())
            call (object ({ { "type", "track.setInstrument" }, { "id", id }, { "plugin", findPlugin (args["plugin_id"].toString(), true)["id"] } }));
        else
            call (object ({ { "type", "track.setInstrument" }, { "id", id }, { "preset", needText (args, "sound") } }));
        return ok();
    }

    if (tool == "rename_track")
    {
        const auto id = findTrack (state(), needText (args, "track_id"))["id"];
        call (object ({ { "type", "track.rename" }, { "id", id }, { "name", needText (args, "name") } }));
        return ok();
    }

    if (tool == "delete_track")
    {
        const auto song = state();
        const auto track = findTrack (song, needText (args, "track_id"));
        juce::String what = "the track \"" + track["name"].toString() + "\"";

        // A folder goes with its tracks: say which.
        if (track["kind"].toString() == "folder")
        {
            juce::StringArray inside;
            if (auto* all = song["tracks"].getArray())
                for (const auto& t : *all)
                    if (t["parent"] == track["id"])
                        inside.add ("\"" + t["name"].toString() + "\"");

            what = "the folder \"" + track["name"].toString() + "\""
                 + (inside.isEmpty() ? juce::String() : " and the tracks in it (" + inside.joinIntoString (", ") + ")");
        }

        mayDelete (track["id"].toString(), what);
        call (object ({ { "type", "track.delete" }, { "id", track["id"] } }));
        return ok();
    }

    // Folders and track order (arranging step 4).
    const auto needFolder = [] (const juce::var& song, const juce::String& id)
    {
        const auto folder = findTrack (song, id);
        if (folder["kind"].toString() != "folder")
            fail ("\"" + folder["name"].toString() + "\" isn't a folder. Folders have kind \"folder\" in get_song.");
        return folder;
    };

    if (tool == "add_folder")
    {
        const auto song = state();
        juce::Array<juce::var> ids;

        // null counts as not given (some providers send null for unused optional fields).
        if (args.hasProperty ("track_ids") && ! args["track_ids"].isVoid())
        {
            auto* list = args["track_ids"].getArray();
            if (list == nullptr)
                fail ("\"track_ids\" is a list of track ids.");
            for (const auto& id : *list)
            {
                const auto track = findTrack (song, id.toString());
                if (track["kind"].toString() == "folder")
                    fail ("A folder can't go inside another folder.");
                ids.addIfNotAlreadyThere (track["id"]);
            }
        }

        auto command = object ({ { "type", "track.add" }, { "kind", "folder" } });
        if (! ids.isEmpty())
            command.getDynamicObject()->setProperty ("tracks", ids);

        const auto id = call (command)["id"].toString();
        madeIds.add (id);

        if (args["name"].isString() && args["name"].toString().trim().isNotEmpty())
            call (object ({ { "type", "track.rename" }, { "id", id }, { "name", args["name"].toString().trim() } }));

        return ok ({ { "folder_id", id } });
    }

    if (tool == "move_track")
    {
        const auto song = state();
        const auto track = findTrack (song, needText (args, "track_id"));
        const auto before = args["before_track_id"].toString().trim();
        const auto into = args["into_folder_id"].toString().trim();

        if (before.isNotEmpty() && into.isNotEmpty())
            fail ("Give before_track_id or into_folder_id, not both.");

        auto command = object ({ { "type", "track.move" }, { "id", track["id"] }, { "before", "" } });
        if (before.isNotEmpty())
            command.getDynamicObject()->setProperty ("before", findTrack (song, before)["id"]);
        if (into.isNotEmpty())
            command.getDynamicObject()->setProperty ("into", needFolder (song, into)["id"]);

        call (command);
        return ok();
    }

    if (tool == "unpack_folder")
    {
        const auto folder = needFolder (state(), needText (args, "folder_id"));
        // The tracks stay; only the folder (and its fader) goes: ask first if it's the user's.
        mayChange (folder["id"].toString(), "the folder \"" + folder["name"].toString() + "\" (its tracks stay)", "unpack");
        call (object ({ { "type", "folder.unpack" }, { "id", folder["id"] } }));
        return ok();
    }

    if (tool == "set_track_colour")
    {
        const auto track = findTrack (state(), needText (args, "track_id"));
        call (object ({ { "type", "track.setColour" }, { "id", track["id"] }, { "colour", needText (args, "colour") } }));
        return ok();
    }

    if (tool == "add_midi_clip")
    {
        const auto song = state();
        const auto track = findTrack (song, needText (args, "track_id"));
        const SongTime time (song);
        const auto start = inRange (needNumber (args, "start_beat"), 0, 100000, "start_beat");
        const auto length = inRange (needNumber (args, "length_beats"), 0.25, 100000, "length_beats");

        const auto id = call (object ({ { "type", "clip.addMidi" }, { "trackId", track["id"] },
                                        { "start", time.secondsAt (start) }, { "length", time.secondsIn (start, length) } }))["id"].toString();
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
        auto command = object ({ { "type", "clip.setNotes" }, { "id", clip["id"] }, { "notes", notes }, { "action", "AI: Notes" } });
        if (const auto length = clipLengthFor (song, clip, end); length > (double) clip["length"] + 1.0e-6)
            command.getDynamicObject()->setProperty ("length", length);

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

    if (tool == "list_voices")
    {
        // Names only: where a voice is on the user's disk is not the agent's business.
        juce::Array<juce::var> voices;
        for (const auto& voice : usableVoices())
            voices.add (object ({ { "name", voice.name }, { "kind", voice.kind } }));
        return ok ({ { "voices", voices } });
    }

    if (tool == "set_voice")
    {
        const auto track = findTrack (state(), needText (args, "track_id"));
        if (track["kind"].toString() != "vocal")
            fail ("\"" + track["name"].toString() + "\" isn't a vocal track: only those sing.");

        const auto name = needText (args, "voice").trim();
        const auto voices = usableVoices();
        if (voices.empty())
            fail ("The user has no voices in Label yet. Ask them to choose one on the vocal track (Choose voice...).");

        juce::StringArray names;
        for (const auto& voice : voices)
        {
            names.add (voice.name);
            if (! voice.name.equalsIgnoreCase (name))
                continue;

            // Not Label's own words when it fails: they name the folder.
            const auto reply = commands.send (object ({ { "type", "vocal.setVoice" }, { "trackId", track["id"] }, { "path", voice.path } }));
            if (! (bool) reply["ok"])
                fail ("Label couldn't load the voice \"" + voice.name + "\". Ask the user to choose it on the track, where Label says why.");
            return ok ({ { "voice", voice.name }, { "kind", voice.kind } });
        }

        fail ("There's no voice called \"" + name + "\". The user's voices: " + names.joinIntoString (", ") + ".");
    }

    if (tool == "set_language")
    {
        const auto language = needText (args, "language");
        const auto song = state();
        const auto track = findTrack (song, needText (args, "track_id"));
        const auto* named = track["vocal"]["voice"]["languages"].getArray();
        if (language != "ja" && language != "en" && (named == nullptr || ! named->contains (language)))
            fail ("\"language\" must be ja, en or one the track's voice names" + (named != nullptr && ! named->isEmpty() ? ": " + juce::JSON::toString (*named, true) : juce::String()) + ".");
        const auto id = track["id"];
        call (object ({ { "type", "vocal.setLanguage" }, { "trackId", id }, { "language", language } }));
        return ok();
    }

    if (tool == "move_clip")
    {
        const auto song = state();
        const auto clip = findClip (song, needText (args, "clip_id"));
        auto command = object ({ { "type", "clip.move" }, { "id", clip["id"] },
                                 { "start", SongTime (song).secondsAt (inRange (needNumber (args, "start_beat"), 0, 100000, "start_beat")) } });
        if (args["track_id"].isString())
            command.getDynamicObject()->setProperty ("trackId", findTrack (song, args["track_id"].toString())["id"]);
        call (command);
        return ok();
    }

    if (tool == "set_lane")
    {
        const auto song = state();
        const auto clip = findClip (song, needText (args, "clip_id"));
        if (clip["kind"].toString() != "midi")
            fail ("Only MIDI clips have controller lanes.");
        if (auto* tracks = song["tracks"].getArray())
            for (const auto& t : *tracks)
                if (auto* clips = t["clips"].getArray())
                    for (const auto& c : *clips)
                        if (c["id"] == clip["id"] && t["kind"].toString() == "vocal")
                            fail ("Vocal clips have no controller lanes (their expression is in how each note is sung).");

        const auto lane = needText (args, "lane");
        const auto bend = lane == "pitchBend";
        juce::Array<juce::var> flat;
        if (! args["points"].isArray())
            fail ("\"points\" must be a list of [beat, value] pairs.");
        for (const auto& p : *args["points"].getArray())
        {
            if (! p.isArray() || p.size() != 2 || ! (p[0].isDouble() || p[0].isInt() || p[0].isInt64()) || ! (p[1].isDouble() || p[1].isInt() || p[1].isInt64()))
                fail ("Each point must be [beat, value] (two numbers).");
            const auto pair = object ({ { "beat", p[0] }, { "value", p[1] } });
            flat.add (inRange (needNumber (pair, "beat"), 0, 100000, "beat"));
            flat.add (juce::roundToInt (bend ? inRange (needNumber (pair, "value"), -8192, 8191, "value")
                                             : inRange (needNumber (pair, "value"), 0, 127, "value")));
        }

        call (object ({ { "type", "clip.setControllers" }, { "id", clip["id"] }, { "lane", lane }, { "points", flat } }));
        return ok();
    }

    if (tool == "choose_take")
    {
        const auto clip = findClip (state(), needText (args, "clip_id"));
        if (clip["kind"].toString() != "midi" || clip["takes"].getDynamicObject() == nullptr)
            fail ("That clip has no takes (only a MIDI clip recorded with looping on has them).");

        const auto action = needText (args, "action");
        const auto count = (int) clip["takes"]["count"];
        const auto take = [&] { return (int) inRange (needNumber (args, "take"), 1, count, "take") - 1; };
        const auto what = [&] (const juce::String& takes) { return takes + " of the clip \"" + clip["name"].toString() + "\""; };

        if (action == "play")
            call (object ({ { "type", "clip.selectTake" }, { "id", clip["id"] }, { "take", take() } }));
        else if (action == "delete")
        {
            const auto index = take();
            mayDelete (clip["id"].toString() + "/take", what ("take " + juce::String (index + 1)));
            call (object ({ { "type", "clip.deleteTake" }, { "id", clip["id"] }, { "take", index } }));
        }
        else if (action == "keep_only")
        {
            mayDelete (clip["id"].toString() + "/takes", what ("every take but the playing one"));
            call (object ({ { "type", "clip.keepTake" }, { "id", clip["id"] } }));
        }
        else
            fail ("\"action\" must be play, delete or keep_only.");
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

    if (tool == "list_plugins")
    {
        const auto wanted = args["find"].toString().trim();
        juce::Array<juce::var> plugins;
        int matching = 0;
        const auto known = call (object ({ { "type", "plugins.list" } }))["plugins"];
        if (auto* all = known.getArray())
            for (const auto& p : *all)
                if (wanted.isEmpty() || (p["vendor"].toString() + " " + p["name"].toString()).containsIgnoreCase (wanted))
                    if (++matching <= 100)
                        plugins.add (object ({ { "plugin_id", p["id"] }, { "name", p["name"] }, { "maker", p["vendor"] },
                                               { "kind", (bool) p["instrument"] ? "instrument" : "effect" } }));
        if (matching == 0 && wanted.isEmpty())
            fail ("Label hasn't found any plugins yet. The user can scan for them in File > Plugins.");
        return ok ({ { "matching", matching }, { "plugins", plugins } });
    }

    if (tool == "add_effect")
    {
        const auto target = needText (args, "track_id");
        const auto targetId = target == "master" ? juce::var ("master") : findTrack (state(), target)["id"];
        auto command = object ({ { "type", "plugin.add" }, { "target", targetId } });
        if (args["plugin_id"].isString())
            command.getDynamicObject()->setProperty ("plugin", findPlugin (args["plugin_id"].toString(), false)["id"]);
        else
            command.getDynamicObject()->setProperty ("effect", needText (args, "effect"));
        const auto id = call (command)["id"];
        return ok ({ { "effect_id", id } });
    }

    if (tool == "get_effect")
    {
        const auto effect = findEffect (state(), needText (args, "effect_id"));
        needWorking (effect);
        auto command = object ({ { "type", "plugin.params" }, { "id", effect["id"] } });
        if (args["find"].toString().trim().isNotEmpty())
            command.getDynamicObject()->setProperty ("find", args["find"].toString().trim());
        if (args.hasProperty ("first"))
            command.getDynamicObject()->setProperty ("first", needNumber (args, "first"));
        const auto reply = call (command);

        juce::Array<juce::var> params;
        if (auto* ps = reply["params"].getArray())
            for (const auto& p : *ps)
            {
                auto param = object ({ { "id", p["id"] }, { "name", p["name"] }, { "value", round3 ((double) p["value"]) },
                                       { "min", p["min"] }, { "max", p["max"] }, { "shown", p["text"] } });
                if ((bool) p["automated"])
                    param.getDynamicObject()->setProperty ("automated", true);
                params.add (param);
            }
        return ok ({ { "effect_id", effect["id"] }, { "name", effect["name"] }, { "enabled", effect["enabled"] },
                     { "matching", reply["matching"] }, { "params", params } });
    }

    if (tool == "set_effect_param")
    {
        const auto effect = findEffect (state(), needText (args, "effect_id"));
        const auto param = needText (args, "param");
        needWorking (effect);

        if (args["shown"].toString().trim().isNotEmpty())
        {
            const auto reply = call (object ({ { "type", "plugin.setShown" }, { "id", effect["id"] }, { "param", param }, { "shown", args["shown"].toString().trim() } }));
            auto done = ok ({ { "shown", reply["shown"] } });
            if ((bool) reply["automated"])
                done.getDynamicObject()->setProperty ("note", "This parameter follows an automation curve, which overrides it while the song plays.");
            return done;
        }

        const auto value = needNumber (args, "value");

        // A third-party plugin's parameters aren't in the song's state (it can have hundreds).
        if ((bool) effect["external"])
        {
            call (object ({ { "type", "plugin.setParam" }, { "id", effect["id"] }, { "param", param }, { "value", inRange (value, 0, 1, "value") } }));
            return ok();
        }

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

    if (tool == "set_output")
    {
        const auto song = state();
        auto command = object ({ { "type", "track.setOutput" }, { "id", findTrack (song, needText (args, "track_id"))["id"] } });
        const auto bus = args["bus_id"].toString();

        if (bus.isEmpty())
            command.getDynamicObject()->setProperty ("newBus", true);
        else if (bus != "master")
            command.getDynamicObject()->setProperty ("busId", findTrack (song, bus)["id"]);

        const auto reply = call (command);
        if (bus.isEmpty())
            madeIds.add (reply["busId"].toString());
        return bus == "master" ? ok() : ok ({ { "bus_id", reply["busId"] } });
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

    if (tool == "edit_notes")
    {
        const auto song = state();
        const auto clip = findClip (song, needText (args, "clip_id"));
        auto notes = copyNotes (clip);
        const auto count = notes.size();
        std::set<int> removed;
        int changed = 0, added = 0;

        if (auto* changes = args["change"].getArray())
            for (const auto& ch : *changes)
            {
                const auto i = (int) needNumber (ch, "index");
                if (i < 0 || i >= count)
                    fail ("There is no note " + juce::String (i) + " (the clip has " + juce::String (count) + "). Read it again with get_notes.");
                auto& n = notes.getReference (i);
                if (ch.hasProperty ("pitch"))    set (n, "pitch", (int) inRange (needNumber (ch, "pitch"), 0, 127, "pitch"));
                if (ch.hasProperty ("start"))    set (n, "start", inRange (needNumber (ch, "start"), 0, 100000, "start"));
                if (ch.hasProperty ("length"))   set (n, "length", inRange (needNumber (ch, "length"), 0.01, 100000, "length"));
                if (ch.hasProperty ("velocity")) set (n, "velocity", (int) inRange (needNumber (ch, "velocity"), 1, 127, "velocity"));
                if (ch["lyric"].isString())      set (n, "lyric", ch["lyric"]);
                ++changed;
            }

        if (auto* rm = args["remove"].getArray())
            for (const auto& r : *rm)
            {
                const auto i = (int) r;
                if (i < 0 || i >= count)
                    fail ("There is no note " + juce::String (i) + " to remove. Read the clip again with get_notes.");
                removed.insert (i);
            }

        juce::Array<juce::var> result;
        for (int i = 0; i < count; ++i)
            if (removed.count (i) == 0)
                result.add (notes[i]);

        if (auto* add = args["add"].getArray())
            for (const auto& n : *add)
            {
                auto note = object ({ { "pitch", (int) inRange (needNumber (n, "pitch"), 0, 127, "pitch") },
                                      { "start", inRange (needNumber (n, "start"), 0, 100000, "start") },
                                      { "length", inRange (needNumber (n, "length"), 0.01, 100000, "length") },
                                      { "velocity", (int) inRange (optionalNumber (n, "velocity", 100), 1, 127, "velocity") } });
                if (n["lyric"].isString())
                    set (note, "lyric", n["lyric"]);
                result.add (note);
                ++added;
            }

        auto command = object ({ { "type", "clip.setNotes" }, { "id", clip["id"] }, { "notes", result }, { "action", "AI: Notes" } });
        if (const auto length = clipLengthFor (song, clip, notesEnd (result)); length > (double) clip["length"] + 1.0e-6)
            set (command, "length", length);
        call (command);

        return ok ({ { "changed", changed }, { "added", added }, { "removed", (int) removed.size() }, { "notes", result.size() } });
    }

    if (tool == "transform_notes")
        return transform (args);

    if (tool == "analyze_clip")
    {
        const auto song = state();
        const auto clip = findClip (song, needText (args, "clip_id"));
        const SongTime time (song);
        const auto notes = copyNotes (clip);
        if (notes.isEmpty())
            return ok ({ { "clip_id", clip["id"] }, { "notes", 0 }, { "empty", true } });

        std::vector<music::Note> mine;
        int low = 127, high = 0, vmin = 127, vmax = 0;
        double vsum = 0;
        juce::StringArray lyrics;
        for (const auto& n : notes)
        {
            mine.push_back ({ (int) n["pitch"], (double) n["start"], (double) n["length"], (int) n["velocity"] });
            low = std::min (low, (int) n["pitch"]);  high = std::max (high, (int) n["pitch"]);
            vmin = std::min (vmin, (int) n["velocity"]);  vmax = std::max (vmax, (int) n["velocity"]);
            vsum += (double) n["velocity"];
            if (n["lyric"].isString())
                lyrics.add (n["lyric"].toString());
        }

        const auto clipStart = time.beatAt ((double) clip["start"]), clipBeats = time.beatsIn ((double) clip["start"], (double) clip["length"]);
        // Bar by bar on the song's time signatures, in beats from the clip's start (as its notes are).
        const auto firstBar = time.barAt (clipStart + 1.0e-6);
        const auto lastBar = std::max (firstBar, time.barAt (clipStart + clipBeats - 1.0e-6));
        juce::Array<juce::var> chords, density;
        for (int bar = firstBar; bar <= std::min (lastBar, firstBar + 63); ++bar)
        {
            const auto from = std::max (0.0, time.beatOfBar (bar) - clipStart), to = time.beatOfBar (bar + 1) - clipStart;
            int inBar = 0;
            for (const auto& n : mine)
                if (n.start >= from && n.start < to)
                    ++inBar;
            const auto chord = music::chordIn (mine, from, to);
            chords.add (barOf (clipStart + from, time) + ": " + (chord.isNotEmpty() ? chord : juce::String ("-")));
            density.add (inBar);
        }

        // The finest common grid most notes sit on, and how far off it they are.
        juce::String grid = "free (no common grid)";
        double offMs = 0;
        for (const auto& [beats, name] : std::vector<std::pair<double, const char*>> { { 1.0, "quarter notes" }, { 0.5, "8ths" }, { 1.0 / 3.0, "8th triplets" },
                                                                                       { 0.25, "16ths" }, { 0.125, "32nds" } })
        {
            int on = 0;
            double off = 0;
            for (const auto& n : mine)
            {
                const auto d = std::abs (n.start - std::round (n.start / beats) * beats);
                if (d < 0.03) ++on;
                off += d;
            }
            if (on >= (int) mine.size() * 0.8)
            {
                grid = name;
                offMs = off / (double) mine.size() * time.secondsPerBeatAt (clipStart) * 1000.0;
                break;
            }
        }

        // On a drum track each pitch is a drum: it has no key, chords or range to report.
        const auto drums = playsDrums (trackOfClip (song, clip["id"].toString()));
        const auto key = music::detectKey (mine);
        return ok ({ { "clip_id", clip["id"] }, { "notes", notes.size() }, { "bars", barsLabel (clipStart, clipBeats, time) },
                     { "drums", drums ? juce::var (true) : juce::var() },
                     { "range", drums ? juce::var() : juce::var (music::noteName (low) + "-" + music::noteName (high)) },
                     { "key", drums ? juce::var() : juce::var (key.name() + (key.confidence < 0.2 ? " (unsure)" : "")) },
                     { "song_key", music::detectKey (songNotes (song, true)).name() },
                     { "chords_by_bar", drums ? juce::var() : juce::var (chords) }, { "notes_per_bar", density },
                     { "grid", grid }, { "average_off_grid_ms", round3 (offMs) },
                     { "velocity", object ({ { "min", vmin }, { "max", vmax }, { "average", round3 (vsum / notes.size()) } }) },
                     { "lyrics", lyrics.isEmpty() ? juce::var() : juce::var (lyrics.joinIntoString (" ")) } });
    }

    if (tool == "duplicate_bars")
    {
        const auto song = state();
        const SongTime time (song);
        const auto from = (int) inRange (needNumber (args, "from_bar"), 1, 10000, "from_bar");
        const auto to = (int) inRange (needNumber (args, "to_bar"), from, 10000, "to_bar");
        const auto dest = (int) inRange (needNumber (args, "to"), 1, 10000, "to");
        const auto rangeStart = time.beatOfBar (from), rangeEnd = time.beatOfBar (to + 1);
        const auto destStart = time.beatOfBar (dest);

        juce::StringArray only;
        if (auto* ids = args["track_ids"].getArray())
            for (const auto& id : *ids)
                only.add (findTrack (song, id.toString())["id"].toString());

        juce::Array<juce::var> made;
        if (auto* tracks = song["tracks"].getArray())
            for (const auto& t : *tracks)
            {
                if (! only.isEmpty() && ! only.contains (t["id"].toString()))
                    continue;
                if (t["kind"].toString() != "instrument" && t["kind"].toString() != "vocal")
                    continue;

                // The notes starting in the range, from every MIDI clip, in beats from the range's start;
                // and the controller lanes there (CCs, pitch bend), each starting with the value in
                // effect at the range's start.
                juce::Array<juce::var> copied;
                std::map<juce::String, std::map<double, double>> lanes;          // lane -> beat -> value
                std::map<juce::String, std::pair<double, double>> lanesBefore;   // lane -> latest before the range
                if (auto* clips = t["clips"].getArray())
                    for (const auto& c : *clips)
                    {
                        if ((bool) c["muted"])
                            continue; // not heard, so not in the copy
                        for (const auto& pass : passesOf (c, time))
                        {
                            if (auto* object = c["controllers"].getDynamicObject())
                                for (const auto& [lane, flat] : object->getProperties())
                                    if (auto* values = flat.getArray())
                                        for (int i = 0; i + 1 < values->size(); i += 2)
                                        {
                                            const auto own = (double) (*values)[i];
                                            if (own < pass.from - 1.0e-9 || own >= pass.to - 1.0e-9)
                                                continue;
                                            const auto beat = pass.shift + own;
                                            const auto value = (double) (*values)[i + 1];
                                            if (beat >= rangeStart - 1.0e-9 && beat < rangeEnd - 1.0e-9)
                                                lanes[lane.toString()][std::round ((beat - rangeStart) * 1.0e6) / 1.0e6] = value;
                                            else if (beat < rangeStart - 1.0e-9)
                                            {
                                                auto found = lanesBefore.find (lane.toString());
                                                if (found == lanesBefore.end() || beat >= found->second.first)
                                                    lanesBefore[lane.toString()] = { beat, value };
                                            }
                                        }
                            for (auto n : copyNotes (c))
                            {
                                const auto own = (double) n["start"];
                                const auto start = pass.shift + own;
                                if (own >= pass.from - 1.0e-9 && own < pass.to - 1.0e-9 && start >= rangeStart - 1.0e-9 && start < rangeEnd - 1.0e-9)
                                {
                                    set (n, "start", start - rangeStart);
                                    set (n, "length", std::min (std::min ((double) n["length"], pass.to - own), rangeEnd - start));
                                    copied.add (n);
                                }
                            }
                        }
                    }

                if (copied.isEmpty())
                    continue;

                const auto id = call (object ({ { "type", "clip.addMidi" }, { "trackId", t["id"] }, { "start", time.secondsAt (destStart) },
                                                { "length", time.secondsIn (destStart, rangeEnd - rangeStart) } }))["id"].toString();
                madeIds.add (id);
                call (object ({ { "type", "clip.setNotes" }, { "id", id }, { "notes", copied }, { "action", "AI: Duplicate" } }));

                for (const auto& [lane, before] : lanesBefore)
                    if (lanes[lane].count (0.0) == 0)
                        lanes[lane][0.0] = before.second;
                for (const auto& [lane, events] : lanes)
                {
                    juce::Array<juce::var> flat;
                    for (const auto& [beat, value] : events)
                    {
                        flat.add (beat);
                        flat.add (value);
                    }
                    call (object ({ { "type", "clip.setControllers" }, { "id", id }, { "lane", lane }, { "points", flat }, { "action", "AI: Duplicate" } }));
                }
                made.add (object ({ { "track", t["name"] }, { "clip_id", id }, { "notes", copied.size() } }));
            }

        if (made.isEmpty())
            fail ("Nothing to copy: no notes start in bars " + juce::String (from) + "-" + juce::String (to) + ".");

        return ok ({ { "copied", made }, { "at", barOf (destStart, time) } });
    }

    if (tool == "play")
    {
        if (args.hasProperty ("from_beat"))
            call (object ({ { "type", "transport.seek" },
                            { "time", SongTime (state()).secondsAt (inRange (needNumber (args, "from_beat"), 0, 100000, "from_beat")) } }));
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

juce::var ToolRunner::transform (const juce::var& args)
{
    const auto song = state();
    const SongTime time (song);

    // ---- What it's aimed at ----------------------------------------------------------------------
    juce::Array<juce::var> clips;
    const auto addClip = [&] (const juce::var& c)
    {
        for (const auto& known : clips)
            if (known["id"] == c["id"])
                return;
        if (c["kind"].toString() == "midi")
            clips.add (c);
    };

    if (auto* ids = args["clip_ids"].getArray())
        for (const auto& id : *ids)
            addClip (findClip (song, id.toString()));
    if (auto* ids = args["track_ids"].getArray())
        for (const auto& id : *ids)
            if (auto* cs = findTrack (song, id.toString())["clips"].getArray())
                for (const auto& c : *cs)
                    addClip (c);
    if (args["selection"].isBool() && (bool) args["selection"])
    {
        if (focus.selectedClips.isEmpty() && focus.editorClip.isEmpty())
            fail ("Nothing is selected in Label. Name the clips or tracks instead.");
        for (const auto& id : focus.selectedClips)
            addClip (findClip (song, id));
        if (focus.selectedClips.isEmpty())
            addClip (findClip (song, focus.editorClip));
    }

    if (clips.isEmpty())
        fail ("Say which notes: clip_ids, track_ids or selection (MIDI and vocal clips), with from_bar/to_bar if only part of them.");

    const auto fromBeat = args.hasProperty ("from_bar") ? time.beatOfBar ((int) inRange (needNumber (args, "from_bar"), 1, 10000, "from_bar")) : -1.0e9;
    const auto toBeat = args.hasProperty ("to_bar") ? time.beatOfBar ((int) inRange (needNumber (args, "to_bar"), 1, 10000, "to_bar") + 1) : 1.0e9;

    // ---- What it does ------------------------------------------------------------------------------
    const auto semitones = (int) inRange (optionalNumber (args, "transpose_semitones", 0), -48, 48, "transpose_semitones");
    const auto steps = (int) inRange (optionalNumber (args, "scale_steps", 0), -28, 28, "scale_steps");
    const auto keepInKey = args["keep_in_key"].isBool() && (bool) args["keep_in_key"];
    const auto shift = inRange (optionalNumber (args, "shift_beats", 0), -10000, 10000, "shift_beats");
    const auto grid = inRange (optionalNumber (args, "quantize_grid", 0), 0, 16, "quantize_grid");
    const auto strength = inRange (optionalNumber (args, "quantize_strength", 1), 0, 1, "quantize_strength");
    const auto swing = inRange (optionalNumber (args, "quantize_swing", 0), 0, 1, "quantize_swing");
    const auto velScale = inRange (optionalNumber (args, "velocity_scale", 1), 0, 4, "velocity_scale");
    const auto velAdd = (int) inRange (optionalNumber (args, "velocity_add", 0), -127, 127, "velocity_add");
    const auto setVel = (int) inRange (optionalNumber (args, "set_velocity", 0), 0, 127, "set_velocity");
    const auto lenScale = inRange (optionalNumber (args, "length_scale", 1), 0.01, 16, "length_scale");
    const auto setLen = inRange (optionalNumber (args, "set_length", 0), 0, 1000, "set_length");
    const auto legato = args["legato"].isBool() && (bool) args["legato"];

    const auto anything = semitones != 0 || steps != 0 || keepInKey || std::abs (shift) > 1.0e-9 || grid > 0 || std::abs (velScale - 1) > 1.0e-9
                       || velAdd != 0 || setVel > 0 || std::abs (lenScale - 1) > 1.0e-9 || setLen > 0 || legato;
    if (! anything)
        fail ("Say what to change: transpose_semitones, scale_steps, keep_in_key, shift_beats, quantize_grid, velocity_..., set_velocity, length_scale, set_length or legato.");

    music::Key key;
    juce::String keyNote;
    if (steps != 0 || keepInKey)
    {
        if (args["key"].isString())
        {
            if (! music::parseKey (args["key"].toString(), key))
                fail ("\"" + args["key"].toString() + "\" isn't a key Label knows (say e.g. \"A minor\" or \"Eb major\").");
        }
        else if (const auto& chosen = song["key"];
                 chosen.isObject() && music::parseKey (music::songKeyName ((int) chosen["root"], chosen["scale"].toString()), key))
        {
            // The key the user chose for the song (daw/SongKey) comes before the one Label hears.
        }
        else
        {
            key = music::detectKey (songNotes (song, true));
            if (key.confidence <= 0)
                fail ("Label can't tell the key yet (no notes). Give \"key\".");
            keyNote = key.confidence < 0.2 ? " (Label wasn't sure of the key: give \"key\" if this isn't it)" : "";
        }
    }

    // ---- Each clip ---------------------------------------------------------------------------------
    juce::Array<juce::var> report;
    juce::StringArray warnings;
    int total = 0;

    for (const auto& clip : clips)
    {
        auto notes = copyNotes (clip);
        const auto clipStart = time.beatAt ((double) clip["start"]);
        int changed = 0, clamped = 0;
        std::vector<int> inRangeIdx;

        for (int i = 0; i < notes.size(); ++i)
        {
            const auto songBeat = clipStart + (double) notes[i]["start"];
            if (songBeat >= fromBeat - 1.0e-9 && songBeat < toBeat - 1.0e-9)
                inRangeIdx.push_back (i);
        }

        for (const auto i : inRangeIdx)
        {
            auto& n = notes.getReference (i);
            const auto before = juce::JSON::toString (n, true);

            auto pitch = (int) n["pitch"] + semitones;
            if (steps != 0) pitch = music::moveByScaleSteps (pitch, steps, key);
            if (keepInKey) pitch = music::snapToScale (pitch, key);
            set (n, "pitch", juce::jlimit (0, 127, pitch));

            auto start = (double) n["start"] + shift;
            if (grid > 0)
            {
                // On the song's grid. Swing counts steps from the start of the bar the note lands in.
                const auto line = std::round ((clipStart + start) / grid) * grid;
                start = music::quantize (clipStart + start, grid, strength, swing, time.beatOfBar (time.barAt (line + 1.0e-6))) - clipStart;
            }
            if (start < 0)
            {
                start = 0;
                ++clamped;
            }
            set (n, "start", start);

            auto velocity = setVel > 0 ? setVel : (int) std::round ((double) n["velocity"] * velScale) + velAdd;
            set (n, "velocity", juce::jlimit (1, 127, velocity));

            auto length = setLen > 0 ? setLen : (double) n["length"] * lenScale;
            set (n, "length", std::max (0.01, length));

            if (juce::JSON::toString (n, true) != before)
                ++changed;
        }

        if (legato)
        {
            // Each note in range lasts until the next note (in time) starts.
            std::vector<int> order (inRangeIdx);
            std::sort (order.begin(), order.end(), [&] (int a, int b) { return (double) notes[a]["start"] < (double) notes[b]["start"]; });
            for (size_t k = 0; k + 1 < order.size(); ++k)
            {
                const auto gap = (double) notes[order[k + 1]]["start"] - (double) notes[order[k]]["start"];
                if (gap > 1.0e-6 && std::abs ((double) notes[order[k]]["length"] - gap) > 1.0e-6)
                {
                    set (notes.getReference (order[k]), "length", gap);
                    ++changed;
                }
            }
        }

        if (changed == 0)
            continue;

        auto command = object ({ { "type", "clip.setNotes" }, { "id", clip["id"] }, { "notes", notes }, { "action", "AI: Transform" } });
        if (const auto length = clipLengthFor (song, clip, notesEnd (notes)); length > (double) clip["length"] + 1.0e-6)
            set (command, "length", length);
        call (command);

        total += changed;
        report.add (object ({ { "clip_id", clip["id"] }, { "clip", clip["name"] }, { "notes_changed", changed }, { "notes_in_range", (int) inRangeIdx.size() } }));
        if (clamped > 0)
            warnings.add (juce::String (clamped) + " note(s) in \"" + clip["name"].toString() + "\" would have moved before the clip's start; they start at its start instead.");
        if ((std::abs (shift) > 1.0e-9 || grid > 0 || legato || setLen > 0 || std::abs (lenScale - 1) > 1.0e-9) && hasCurves (clip))
            warnings.add ("\"" + clip["name"].toString() + "\" has drawn curves (pitch, volume...); they stay where they were.");
    }

    auto result = object ({ { "notes_changed", total }, { "clips", report } });
    if (steps != 0 || keepInKey)
        set (result, "key", key.name() + keyNote);
    if (! warnings.isEmpty())
        set (result, "warnings", warnings.joinIntoString (" "));
    if (total == 0)
        set (result, "note", "Nothing changed: no notes in range, or they already were that way.");
    return result;
}

} // namespace label::ai
