#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** project.json: Label's on-disk project format.

    Label edits a Tracktion Edit in memory, but never saves Tracktion's own file
    format. Instead this file writes and reads a small, documented JSON schema
    that we control, so:
      - project files stay readable and diff-friendly,
      - a Tracktion update can never silently change the file format,
      - every change to the schema gets an explicit version bump + migration.

    Times are seconds (double). Audio sources inside the bundle are stored
    relative to it ("audio/kick.wav"); anything else is stored absolute.

    Version history:
      1  Tempo + time signature, master volume, audio tracks with clips.
      2  Tracks have a "kind" ("audio" | "instrument", was "type") and "plugins"
         ({ type, name, enabled, state }; state is the plugin's own opaque settings).
         Clips have a "kind": "audio" as before, or "midi" with "notes"
         ({ pitch, start, length in beats from the clip start, velocity }).
      3  Tracks can be of kind "bus" (with "bus": its bus number 0..31, no clips), and
         every track has "sends" ({ bus, levelDb }: post-fader sends to that bus).
      4  Tracks can be of kind "vocal": MIDI clips whose notes have a "lyric", and
         "voice": the voicebank folder (absolute path; voicebanks live outside songs).

      5  The Vocal Editor: note expression, clip curves, a track's auto-pitch strength.
      6  Vocal tracks' lyrics language ("ja" | "en").
         Optional since 6 (absent = the default, no bump needed): "playback": { end (seconds;
         absent = automatic, 4 s after the last clip), loop (default true), metronome,
         countIn (a bar of clicks before recording; absent = off) }.
      7  Audio tracks can have "takeFolders": { name, start, end, nextTake (the next "Take N"), takes: [{ id, name, source,
         start, end, offset, gainDb }], comp: [{ start, end, take (a take id, -1 = silent) }] }.
         The clips that play a folder aren't in "clips"; they are rebuilt from the comp.
         Optional since 7: "playback": { range: { start, end } (the ruler range: loops,
         loop recording, punch), punch (default false) }.
         Optional since 7: a track's "automation": { mode ("read" | "touch" | "latch" | "write"),
         lanes: [{ target ("volume" | "pan" | "send" with "bus" | "plugin" with "plugin", an
         index into the track's "plugins", and "param", the parameter's id), shown (the lane is
         open), points: [seconds, value, curve, ...] }] }. Values are the parameter's own (volume
         and send level: fader position 0..1). An automated parameter's "volumeDb", "pan",
         "levelDb" or plugin "state" value is the one the user set, not the curve's.
         The master can have "automation": { lanes } the same way (targets "volume", "pan",
         "plugin": an index into the master's "plugins"; no mode: the master's lanes are drawn).
         Optional since 7: a vocal note's "sounds" and "soundsFor" (sound edits, vocal::writeSoundEdits),
         and a vocal MIDI clip's "voice": the voice folder that clip sings with instead of its
         track's (kept as written, like the track's "voice"). Beside either "voice", "speaker": the
         colour a DiffSinger voice with several sings in (absent = its first).
      8  The tempo map: "tempo": { "changes": [{ beat, bpm }, ...], timeSignature }, the first
         change at beat 0 (the song's starting tempo), then jumps to a new tempo at later beats.
         It replaces "tempo": { "bpm" } (migrated to a one-entry list). The bump keeps older
         builds, which would play the whole song at one tempo, from opening newer songs.
      9  Audio clips' fades and reverse (arranging step 1): "fadeIn", "fadeOut" (seconds, the
         user's own; absent = 0), "fadeInCurve", "fadeOutCurve" ("linear" | "convex" | "concave"
         | "s"; absent = linear), "reversed" (absent = false). Nothing to convert; the bump keeps
         older builds, which would play them without fades and forwards, from opening newer songs.
     10  Time-signature changes along the song: "tempo": { "meters": [{ beat, numerator }, ...] },
         each on a bar line of the one before (the first, at beat 0, stays "timeSignature"). The
         beat (the bottom number) is the song's own throughout. Absent = none. The bump keeps
         older builds, which would count every bar in the first signature, from opening newer songs.
         Optional since 10: "markers": [{ id, beat, name, colour }] (arranging step 3; absent = none;
         colour absent = the default). Older builds open these songs and play them the same; they
         only leave the markers out.
     11  Folder tracks (arranging step 4b): "tracks" can hold { "kind": "folder", name, colour, mute,
         solo, volumeDb, pan, "collapsed" (absent = false) }, and a track in a folder has
         "folder": the index in "tracks" of its folder entry, which comes before it. Absent = at
         the top level. The bump keeps older builds, which would play a folder's tracks without its
         fader, mute and solo, from opening newer songs.
         Optional since 11: "playback": { "ripple": true } (arranging step 5; absent = off).
         Optional since 11: a folder entry's "automation": { lanes } (as a track's, targets
         "volume" and "pan" only, no mode: drawn and played like the master's; absent = none).
         Optional since 11: a track's "trimDb" (input trim, -24..24; absent = 0) and "invert"
         (phase; absent = false), a send's "pre": true (pre-fader; absent = post-fader), and lanes
         with "target": "trim" (mixing step 1).
         Optional since 11: a lane's "param" can name a third-party plugin's parameter by the
         plugin's own id, "native:<id>" (mixing step 7: plugins in helpers have lanes; older
         builds drop those lanes, as they had none for such plugins).
         Optional since 11: a plugin entry's "key", the index in "tracks" of the track whose sound
         drives its sidechain input (mixing step 3; absent = none).
         Optional since 11: a folder entry's "vca": true (mixing step 4; absent = a summing folder).
         A VCA folder's "volumeDb" is its VCA fader, it has no "pan", and its one lane is
         "volume". Older builds open it as a summing folder at the same level: the mix sounds
         the same unless the folder's tracks send to buses (their sends then don't follow it).
         Optional since 11: a track's "freeze": { file (in the bundle's freeze/ folder, like a
         clip's "source"), start (seconds) } (mixing step 8, daw/Freeze; absent = plays live).
         The track plays the file in place of its clips, instrument, input stage and effects,
         which are kept as they were. Older builds open it and play the track live: the same
         sound, unless one of its plugins is missing.
         (A track playing its kept sound because a plugin is missing, daw/KeptSound, isn't saved as
         frozen: that is only so on this computer.)
     12  Audio clips that follow the song's tempo (time and pitch, step 2; daw/ClipTempo):
         "followTempo": true and "bpm", the clip's own tempo (the one its file was played at).
         Absent = plays as recorded. "length" and "offset" stay the clip's seconds on the
         timeline as saved. The bump keeps older builds, which would play such clips at the
         file's own speed (off the song's beats), from opening newer songs.
 13  Stretch and pitch per audio clip (time and pitch, step 3; daw/ClipStretch): "speed",
         seconds of its file per second on the timeline (absent = 1; never with "followTempo",
         whose speed comes from the tempo), "pitch" in semitones, fractions as cents (absent =
         0), "stretchQuality": "faster" (absent = "best"). "length" and "offset" stay the
         clip's seconds on the timeline as saved. A take in "takeFolders" has the same three
         (a stretched or pitched clip that a recording folded into takes keeps how it played).
         The bump keeps older builds, which would play such clips at the file's own speed and
         pitch, from opening newer songs.
     14  Warp markers on an audio clip (time and pitch, step 5; daw/WarpMarkers): "warp":
         [[source, at], ...] in seconds, in order (absent = none).
     15  Pitch edits on an audio clip (time and pitch, step 6; daw/PitchEdits): "pitchEdits":
         [[start, end, semitones], ...] in seconds of the recording, in order (absent = none);
         "source" stays the recording, never its corrected copy.
     16  A pitch edit may flatten drift: [start, end, semitones, drift] (drift 0-1; three
         values = none, as in 15).
         Optional since 16: "key": { root (0 = C ... 11 = B), scale } (daw/SongKey; absent = none).
         Older builds open these songs and play them the same; they only leave the key out.
         Optional since 16: a track's, folder's or the master's "midiControls": [{ target (and
         bus, or plugin and param, as a lane's), channel, controller }] (daw/MidiControl; absent =
         none). Older builds only leave them out.
     17  A clip that repeats (daw/ClipLoop): "loop": { start, length, phase }, the part of its
         content that goes round and how far into it the clip starts, in beats for MIDI clips and
         audio that follows the tempo, else in seconds at the clip's speed (absent = plays once).
         Its "offset" is the phase in seconds. The bump keeps older builds, which would play the
         first pass and then silence, from opening newer songs.
     18  A tempo change may glide to the next one's tempo ("ramp"; absent = a jump).
     19  How panning changes loudness: "panLaw", absent = as loud in the centre and 3 dB louder on
         a side (equal power). "linear" = 6 dB louder on a side, what every song before 19 has:
         older songs that pan anything keep it, so they sound the same.
         Optional since 19: a vocal track's "language" may be any its voice names ("zh"), not only
         "ja" and "en". Builds that know only those two sing it as Japanese.
     20  Label's own instruments hear MIDI's Volume and Expression (dsp/PlayedLevel): "playedLevel",
         absent = heard. "ignored" = not heard, what every song before 20 has: older songs with such
         a lane on any clip keep it, so they sound the same.

    Adding an optional field with a sensible default does not need a version
    bump. Renaming, removing or changing the meaning of a field does: bump
    currentVersion and add a step to migrate() in ProjectFormat.cpp.
*/
namespace label::format
{

namespace te = tracktion::engine;

constexpr int currentVersion = 20;
constexpr const char* formatName = "label-project";

/** Serialises the edit into a project.json object. */
juce::var write (te::Edit&, const juce::File& bundleDir);

/** Rebuilds the edit from a project.json object. The edit should be empty
    (no tracks). Older versions are migrated first; newer ones are refused.
    Problems that don't stop the project opening (e.g. a missing audio file)
    are added to warnings. */
juce::Result read (const juce::var& project, te::Edit&, const juce::File& bundleDir, juce::StringArray& warnings);

/** Upgrades an older project.json object to currentVersion in place. */
juce::Result migrate (juce::var& project);

} // namespace label::format
