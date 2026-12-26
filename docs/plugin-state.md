# Label Vocal's saved state

What the Label Vocal plugin (engine/plugin, M7) gives a host to keep in its project, and how each
version opens. The same rule as project.json: every change to the format ships a migration, and a
plugin never loses what a newer one wrote.

## Version 2 (M7 step 2, 7 Dec 2026)

UTF-8 JSON:

```json
{
  "format": "Label Vocal",
  "version": 2,
  "voice": "C:\\Voices\\Teto",
  "language": "ja",
  "notes": [
    { "pitch": 69, "start": 0, "length": 1, "velocity": 100, "lyric": "さ" },
    { "pitch": 71, "start": 1, "length": 1, "velocity": 100, "lyric": "く", "vibratoDepth": 0.5 }
  ],
  "curves": { "pitch": [0, 0, 2, 150] },
  "expression": 1,
  "tempo": [0, 120, 16, 90],
  "window": [1100, 680]
}
```

- `voice`: the voice's folder (UTAU voicebank or DiffSinger voice). Label never ships or downloads
  voices; a project opened on a machine without that folder says so and stays silent.
- `language`: `"ja"` or `"en"`.
- `speaker`: the colour a DiffSinger voice with several sings in (its speaker's name). Absent: the
  voice's first. Optional since version 2; older versions keep it and sing in the first.
- `notes`, `curves`, `expression`: exactly as a vocal clip in project.json (`vocal::writeJson`,
  engine/vocal/core/VocalScore.h). Beats from the song's start, so the part follows the host's
  tempo. A note's `vibratoDepth`, `vibratoRate`, `vibratoDelay` and `glide` are absent when
  automatic. Curves are flat `[beat, value, ...]` arrays; only drawn curves are written.
- `tempo` (since step 3, 7 Dec 2026; optional, so still version 2): the host's tempo as the plugin
  heard it, flat `[beat, bpm, ...]` changes, the first at beat 0. Plugin formats give a plugin the
  tempo at each block only, never the host's whole tempo map, so Label Vocal learns the map while the
  song plays (vocal::TempoMap) and places its notes with it; saved, a reopened song is placed right
  before it plays. Absent (a step 2 state): 120 bpm until the host plays. It's the host's, not the
  user's: learning it doesn't mark the host's project unsaved.

- `window` (since step 4, 7 Dec 2026; optional, so still version 2): the plugin window's size,
  `[width, height]` in pixels, once it has been opened. Not the song: resizing the window doesn't
  mark the host's project unsaved. Absent: the default size.

The plugin's undo list (Ctrl+Z in its window) isn't saved: plugins' undo lists never are, and a
host that replaces the state (opening a project, its own undo) clears it.

Reading is lenient: a note or point that isn't valid is skipped, values are clamped to the ranges
Label uses, notes are sorted. Data that isn't Label Vocal's (another `format`, or neither JSON nor
a version 1 ValueTree) is ignored and the plugin keeps what it had.

**Newer versions.** A state with a higher `version` is read for what this plugin knows; every other
property is kept as it was and written back on save, and the window says the state came from a
newer Label Vocal.

## Version 1 (M7 step 1, never released)

A `juce::ValueTree` of type `LabelVocal` with `version` 1, `voice` and `language`. That plugin sang
a fixed test phrase (さ く ら, A4 B4 C5, one beat each from the song's start), so a version 1 state
opens as version 2 with those three notes.

## How hosts wrap it

Hosts store the bytes as they are, except that JUCE-based hosts hosting the VST3 wrap them in XML
(`VST3PluginState` / `IComponent`, base64). Label's CLAP hosting keeps them as they are. The JSON
is read up to its last closing brace, in case a wrapper keeps bytes of its own after it.
