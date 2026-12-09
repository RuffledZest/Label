# Vocal Pro: plan (9 Dec 2026)

The second stage after M7 (owner, 8 Dec; `docs/plan-m7.md` "Decided"): the singing side of Label
grows from "it sings" to what a Synthesizer V or OpenUtau user expects day to day. The list is the
owner's: phoneme editing and timing, a whole-song lyrics panel, voice changes mid-track, UST/USTX
import, MIDI import with tempo changes, DiffSinger auditions, native English, and our own ONNX
Runtime build now that its source is back.

## What's there today

- **Phonemes are automatic only.** The UTAU phonemizer (`engine/vocal/utau/Phonemizer`) picks a
  bank sound per note (VCV, then CV, prefix.map by pitch, borrowed starts); the Vocal Editor shows
  them under the notes (state `phonemes`: alias and lead per note). DiffSinger gets its phonemes
  from the voice's dictionary and their lengths from its duration model
  (`engine/vocal/diffsinger/Inputs`). Nothing can be changed by hand.
- **Lyrics** go in per note (double-click, Tab) or per line (Lyrics… in the piano roll, which also
  adds notes for extra syllables). There's no view of the whole song's words.
- **One voice per track.** A voice is a folder path on the track (`project.json` v7).
- **English** is sung by Japanese voices with Japanese sounds (`engine/vocal/english`, CMU
  dictionary, built in M4). English voicebanks (ARPAsing, VCCV, CVVC) and English DiffSinger voices
  aren't supported yet.
- **Imports:** audio only in Label. The Label Vocal plugin reads MIDI files with lyrics
  (`vocal::readMidiFile`), at one tempo. No UST/USTX.
- **One tempo per song** (`project.bpm`); a tempo map exists only inside the plugin
  (`engine/vocal/core/TempoMap.h`, learned from the host).
- **Auditions** (hearing a note while dragging it) work for UTAU voices; DiffSinger voices are
  skipped, because a DiffSinger render takes seconds.
- **ONNX Runtime** is Microsoft's NuGet package 1.32.0 (helper only, telemetry off). The source
  repo was gone from GitHub from ~17 Nov and is back since ~7 Dec (`onnx/onnx#8842`). Its tag
  `v1.32.0` points to `fab30a4`, the commit our package's DLL says it was built from. It shows 64
  stars (the old repo had thousands), so it looks restored rather than simply reopened, and there's
  no statement from Microsoft yet.

## Steps (recommended order)

1. **Phoneme editing and timing.** The biggest gap for someone used to Synthesizer V.
   - A phoneme strip under the notes in the Vocal Editor: each sound as a block you can drag.
   - UTAU: pick another sound for a note from the bank's list (a per-note override, kept with the
     note); drag where the consonant starts (the note's lead) and how long it overlaps the sound
     before. Stored as offsets on top of the oto values, so changing the bank's oto still works.
   - DiffSinger: change a note's phonemes (from the voice's phoneme set) and drag their lengths;
     Label then uses the user's lengths instead of the duration model's for those notes.
   - Undo, copy/paste and save carry the overrides; `project.json` gets a migration.
   - Done when: a word sung wrong by the phonemizer can be fixed by hand on Teto (UTAU) and Adachi
     Rei (DiffSinger), saved, reopened and exported the same; golden-audio tests for both.
2. **Whole-song lyrics panel.** A side panel with the song's words, one line per phrase, in order
   across clips. Edit a line and the notes under it change (same rules as Lyrics…: extra syllables
   add notes, fewer leave notes as "-"); click a line to jump there. Japanese, romaji and English.
   - Done when: a verse can be rewritten from the panel alone, one undo step per edit.
3. **Native English.**
   - UTAU English banks: an ARPAsing phonemizer (CMU phonemes straight to the bank's aliases;
     Label already has the CMU dictionary), then VCCV/CVVC if a bank to test with is found.
   - English DiffSinger voices: English words to the voice's phonemes through the same dictionary.
   - Done when: an English bank and an English DiffSinger voice sing a line with no Japanese accent,
     with golden tests. Test voices: see "Decided" (2).
4. **Voice changes mid-track.** A clip can choose its own voice (default: the track's); the clip
   shows which. Today a track's notes become phrases wherever there's a gap
   (`splitPhrases`), across clips, and a track renders with one singer (`TrackRenderer::setScore`):
   phrases will also split where the voice changes, and each phrase carries its singer. Works for
   UTAU and DiffSinger mixed on one track.
   - Done when: a duet-style part (two voices, one track) plays, exports and reopens.
5. **DiffSinger auditions.** While dragging a note, play it fast: a one-note render at the lowest
   quality in the voice helper, cached per pitch and lyric; if it takes too long (more than about
   300 ms) play a soft tone at the note's pitch instead, so dragging never waits.
6. **Tempo changes along the song** (brought forward from the next stage, owner 9 Dec). The song
   gets a tempo map (Tracktion's tempo sequence) instead of one `project.bpm`: add, move and delete
   tempo changes on a lane under the ruler; the ruler, grid, snapping and the transport's BPM
   readout follow it. Vocal rendering already converts beats to seconds through
   `vocal::TempoMap` (the plugin's), so the app feeds it the song's map. `project.json` gets a
   migration (one tempo becomes a one-entry map).
   - Done when: a song with tempo changes plays, records, exports and reopens with vocals, MIDI and
     automation on the beat; golden-audio test for a vocal phrase across a tempo change.
7. **Imports: MIDI, UST, USTX.** File → Import… for all three into a new vocal track.
   MIDI: notes, lyrics (where the file has them) and tempo. UST (UTAU's own, Shift-JIS) and USTX
   (OpenUtau's, YAML): notes, lyrics, tempo, and the voice if it's on this PC. Read from the formats
   as documented and as files show them; no code copied. Tempo changes go into step 6's tempo map.
   - Done when: a UST and a USTX made in UTAU/OpenUtau (with tempo changes) sound right in Label.
8. **Our own ONNX Runtime build** (decided: build it): from the source at the `v1.32.0` tag, with
   telemetry compiled out (`--no_telemetry`), for Windows first. Same outputs as the package on our
   DiffSinger golden tests; the package stays as the fallback. A long build: only with the PC free.
9. **Done-when for Vocal Pro:** a song imported from a USTX, with Japanese and English voices,
   hand-fixed phonemes and a rewritten verse, exported; measurements and the full test suites.

## Decided (owner, 9 Dec 2026)

The owner took all four recommendations.

1. **Tempo changes along the song come into Vocal Pro** (step 6), just before the imports.
2. **English test voices: Claude suggests, the owner OKs.** Downloaded only when step 3 starts,
   after reading each voice's own terms file; kept on this PC, never committed or bundled; golden
   tests that need them stay local, like Teto and Adachi Rei's. Suggested (9 Dec):
   - UTAU ARPAsing: **Milk English** (its terms allow redistribution with credit; mirrored on
     GitHub), or **Lem** (commercial use allowed; has an English DiffSinger voice too).
   - DiffSinger English: **CHiAKi** (free, commercial use allowed, strong English among 28
     languages; no re-hosting), or Lem's DiffSinger voice.
3. **Build our own ONNX Runtime** from the `v1.32.0` tag (step 8); the NuGet package stays as the
   fallback. Watch for Microsoft's word on the restored repo; if the tag ever changes, stop and ask.
4. **Voice changes per clip.**

## Not in Vocal Pro

Pitch smart handles, vocal modes and AI retakes, GPU rendering, audio to notes (stage 5, "AI next"),
note groups reused across the song. Tension and breathiness wait for a DiffSinger voice with a
variance model to test them.
