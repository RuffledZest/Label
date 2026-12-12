# Vocal Pro: plan (9 Dec 2026)

The second stage after M7 (`docs/plan-m7.md` "Decided"): the singing side of Label
grows from "it sings" to what a Synthesizer V or OpenUtau user expects day to day: phoneme editing and timing, a whole-song lyrics panel, voice changes mid-track, UST/USTX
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
6. **Tempo changes along the song** (brought forward from the next stage, 9 Dec). The song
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

## Decisions (9 Dec 2026)

1. **Tempo changes along the song are part of Vocal Pro** (step 6), before the imports.
2. **English test voices** are chosen when step 3 starts, after checking each voice's terms. They
   are never committed or bundled; golden tests that need them run locally only. Candidates:
   - UTAU ARPAsing: **Milk English** (its terms allow redistribution with credit; mirrored on
     GitHub), or **Lem** (commercial use allowed; has an English DiffSinger voice too).
   - DiffSinger English: **CHiAKi** (free, commercial use allowed, strong English among 28
     languages; no re-hosting), or Lem's DiffSinger voice.
3. **Build our own ONNX Runtime** from the `v1.32.0` tag (step 8); the NuGet package stays as the
   fallback. If the upstream tag changes, the build is re-checked before use.
4. **Voice changes per clip.**

## Progress

- **Step 1, UTAU part (9 Dec 2026):** the Sounds lane in the Vocal Editor. Each note's sounds are
  shown where they start; a sound can be picked from the voice's list, its start dragged earlier or
  later (the recording's lead is stretched or squeezed, so the vowel stays on the note) and its
  crossfade with the sound before changed. Edits are offsets on top of the automatic timing, kept
  per sound (an English word has several) with the lyric they were made for; a note with a new lyric
  sings automatically. Saved in `project.json` notes (`sounds`, `soundsFor`: an optional field, so
  no version change) and in the Label Vocal plugin's state. Tests: `tests/unit/SoundEditTests.cpp`,
  `tests/ui/sounds.test.ts`, `tests/e2e/sounds-test.mjs`.
- **Step 1, DiffSinger part (9 Dec 2026):** the same lane for DiffSinger voices. Each phoneme is
  its own block under the note it leads into; dragging one moves where it starts (the phoneme
  before it ends there; each keeps at least a frame), applied after the duration model's timing.
  Clicking one spells its whole word from the voice's phoneme set (an editor lists them and names
  any the voice doesn't have); a word spelled by hand is sung that way if the voice knows every
  phoneme. The edits travel to the voice helper with each note (`sounds`, an optional field of
  the request, so helper protocol version 1 stays). No crossfades for DiffSinger. Tests:
  `DiffSingerInputsTests` (spelling, shownOn, timing edits), `tests/ui/sounds.test.ts`, and the
  e2e suite's DiffSinger part with a real voice (`LABEL_TEST_DS_VOICE`).
- **Step 1 done-when** (fixing a word by hand on Teto and Adachi Rei DS, saved, reopened, exported
  the same, golden tests): the synthetic test voice covers UTAU in the unit and e2e tests; a
  listening check with Teto and Adachi Rei DS is still to do.
- **Step 2 (9 Dec 2026):** the Lyric sheet, a panel beside the Vocal Editor's grid (toggle "Lyric
  sheet" in its bar; it stays open while the editor moves between clips). One line per phrase,
  in time order across the track's clips: a phrase ends at a rest note or a gap of a beat
  (`ui/src/vocal/lyricLines.ts`); each line shows its bar, and lines in other clips are dimmed.
  Japanese lines join their kana (a held note shows as ー), English ones are words. Choosing a
  line selects its notes and scrolls to them; clicking one also moves the playhead there; a line
  in another clip opens that clip. Enter (or leaving the line) applies it as one undo step
  (`track.setLyricLine`, Session and the plugin): a syllable per note; notes left over hold the last
  one ("+"); syllables left over split the line's last note evenly (so a phrase never runs into the
  next one; Lyrics… still adds notes after the clip). Escape cancels. Kana, romaji (sung as kana)
  and English. Tests: `vocal::planLyricLine` (VocalScoreTests), `tests/ui/lyricLines.test.ts`,
  `tests/e2e/lyrics-sheet-test.mjs`, and the plugin's window in `plugin-editor-test.mjs`.
  Known limit: an English line written back drops "+" notes that hold a word's vowel mid-line
  (the line is re-split by syllables, so such a melisma moves to the end of the line).
- **Step 4 (10 Dec 2026):** a voice per clip. A vocal clip can sing with its own voice instead of
  its track's: the Vocal Editor's bar has a Voice menu (the track's voice, the voices already in
  the song, or "Choose voice folder…"), and a clip with its own voice shows its name on the
  timeline. Each change is one undo step (`clip.setVoice`). The renderer takes the track's notes as
  parts, one per voice (`TrackRenderer::Part`): each part is split into phrases on its own, so a
  phrase never mixes voices, and parts that overlap are heard together. UTAU and DiffSinger voices
  mix on one track (each at its own quality: DiffSinger drafts while editing). The sound picker
  and auditions use the clip's voice. Saved as the clip's `voice` in `project.json` (an optional
  field, kept as written like the track's; no version change), with a warning on opening if the
  folder is gone. The lyrics language stays per track. Not in the Label Vocal plugin (it has one
  part). Tests: `tests/unit/ClipVoiceTests.cpp`, the mixed UTAU + DiffSinger case in
  `DiffSingerVoiceTests`, `tests/ui/voices.test.ts`, `tests/e2e/clip-voice-test.mjs`.
- **Step 3 (10 Dec 2026):** native English. Test voices (chosen as "Decided" (2) says, terms read first, never
  committed): Milk English (ARPAsing UTAU, by Xepheris) and CHiAKi v1.8.1 (DiffSinger).
  - English UTAU banks recorded in ARPAsing (`engine/vocal/english/Arpasing`): English lyrics are
    sung with the bank's own joins ("- s", "s ih", "ih ng", "ng n", "n aw", "aw -") instead of the
    nearest Japanese sounds. Each vowel starts on its note; the consonants between two vowels are
    sung at the end of the note before, each where its consonant starts; joins the bank lacks are
    left out. A bank counts as ARPAsing when it has at least 4 common joins with ARPAbet's
    two-letter vowels; Japanese banks keep `toJapanese` (`english::forBank` picks). Milk has 357
    of 360 consonant-vowel joins; vowel-vowel (51/225) and consonant pairs (231/552) are thinner.
  - English DiffSinger voices: a word the voice's dictionary lacks is spelled from the CMU
    dictionary (CHiAKi's English dictionary lists only phonemes, as many do). The word-to-ARPAbet
    code moved to `english/Pronounce` so the voice helper has it too.
  - DiffSinger voices whose model folders use files beside them ("../files/dur.onnx", CHiAKi)
    load; nothing outside the voice's folder is read.
  - Levelling (decided after a listening comparison): every voiced UTAU sound is brought towards
    -16 dBFS (at most 12 dB down, 9 dB up), as UTAU resamplers do. Milk's recordings vary by about
    19 dB (Teto's by about 4): its loud syllables jumped out and clipped. The target is 3 dB under
    Teto's typical level: levelling to her level made quieter voices export at full scale. Teto
    is about 4 dB quieter overall; `tests/golden/sakura.wav` was re-recorded.
  - Tests: `tests/unit/ArpasingTests.cpp` (with golden audio from a synthetic English test voice,
    `tests/golden/english-arpasing.wav`), the CMU spelling in `DiffSingerInputsTests`, sibling
    folders in `DiffSingerVoiceTests`, levelling in `VocalTests`.
  - CHiAKi singing English, measured on a plugin bounce of the Amazing Grace demo: 31 of 32 notes
    within 50 cents (median 9), no clipping; the helper peaks at about 1.5 GB in a Debug build. Its
    local golden check (`LABEL_DS_GOLDEN`, "(en)" in the file name) allows twice the voice's own
    render-to-render pitch variation (CHiAKi about 30 cents, Adachi Rei DS 5-9; at least 15).
  - Found later (10 Dec), fixed on the step 5 branch: Milk broke up on "of" in Auld Lang Syne.
    Harvest called most of a quiet, breathy "p ah" vowel unvoiced, and it was sung as noise; the
    analysis now keeps the pitch of a periodic frame Harvest left unvoiced (`repairVoicing`).
  - Seen once, not explained yet: the first plugin bounce with CHiAKi after a restart came out
    silent: the plugin gives up after two minutes without a finished phrase, and the first load
    of a large voice (about 500 MB of models, scanned by the antivirus on first read) may take
    longer. Later bounces took 43 s.

- **Step 5 (10 Dec 2026):** DiffSinger auditions. A note placed or dragged on a DiffSinger track is
  sung by the voice helper at the new lowest quality (`RenderQuality::audition`: 4 acoustic and 2
  pitch steps), sent straight to the helper rather than queued behind phrases (it waits for at most
  the phrase being sung). What it sang is kept (`VocalEngine::findAudition`, the 128 most recent,
  by voice, pitch, lyric and length), so a note heard once plays at once. If it isn't ready after
  300 ms, a soft tone at the note's pitch plays instead; the voice, when it comes, is kept but not
  played over the tone. Measured on the laptop (Debug build): one note in about 450-490 ms with
  CHiAKi and Adachi Rei DS, so the first drag over a pitch hears the tone and later ones the voice.
  The same in the Label Vocal plugin. `vocal::singerFor` is now the one place that turns a voice
  folder into a singer (vocal tracks, the plugin, both auditions), so auditions on English tracks
  sing the word's sounds (they sent the raw word before). Tests: stand-in slow and quick singers
  in `VocalTrackTests`; the audition timing in the opt-in real-voice helper test.

- **Step 6 (10-11 Dec 2026):** tempo changes along the song.
  - Engine and song file (part 1): `daw/Tempo` reads and edits Tracktion's tempo sequence: the
    first tempo at beat 0, then jumps to new tempos at later beats (no ramps). Adding, moving,
    retiming and removing a change keep clips and automation on their beats. Commands `tempo.set`
    (with an `index`), `tempo.add`, `tempo.move`, `tempo.remove`, one undo step each; the state
    sends `tempos`. `project.json` version 8 keeps the list; version 7's one tempo is migrated.
  - UI (part 2): a tempo lane under the ruler, one flag per tempo. Double-click it to add a change
    (type the tempo, Enter); drag a flag to move it (snaps; Alt for free); double-click or Enter to
    retype its tempo; Up/Down nudge it, Left/Right move it a grid step, Delete removes it; the +
    in the lane's header adds one at the playhead. The ruler's bars, the grid lines (one repeating
    pattern per tempo, `gridMask`), snapping, the song end's arrow keys, clip notes in the
    arrangement, the piano roll, the takes editor's ruler and the Lyric sheet all work on the map
    (`ui/src/arrange/time.ts`). The transport's BPM box shows the tempo at the playhead (it
    follows playback) and edits that part of the song.
  - Fixed on the way: in x/8 time signatures the piano roll placed notes as if a beat were a
    quarter note, while Tracktion's beat is the time signature's note: notes were drawn twice as
    far apart as they play. The piano roll now uses the song's beats (the plugin keeps its host's
    quarter notes).
  - Tests: `TempoTests` (editing rules, clips and a vocal phrase across a change, golden audio
    `tests/golden/tempo-change.wav`, save/open and migration), `tests/ui/songTime.test.ts` (the
    timeline maths), `tests/e2e/tempo-test.mjs` (the lane, ruler and readout, the piano roll's
    playhead on a note across a change, an export with every note on its beat, an automation
    point kept on its beat, undo, save and reopen).
  - Not done: the AI assistant's tools still count bars at the first tempo (the model is told);
    recording across a change records in time like any take (nothing tempo-specific to check).
    (The AI tools follow the tempo map since 12 Dec: `engine/ai/SongTime.h`.)

- **Step 7 (12 Dec 2026):** imports: MIDI, UST, USTX.
  - `vocal/core/ScoreImport` reads each format into quarter-note beats with its tempo changes and
    time signature: UST (`[#SETTING]` Tempo, VoiceDir, ProjectName; per note Length, Lyric,
    NoteNum, Intensity as velocity, a note's Tempo as a tempo change, VBR as vibrato; rests left
    out); USTX (YAML: resolution, `tempos`, the first of `time_signatures`, tracks with singer,
    phonemizer and name, voice parts at their positions, notes with tone, lyric and vibrato; audio
    parts left out with a warning); MIDI (tempo and time-signature events, track names; a track
    with lyric events becomes a vocal part, one without an instrument part, drums on channel 10
    are left out with a warning). Lyrics as Label sings them: "a か" -> "か", OpenUtau's "+~"/"+*"
    -> "+". Language from the lyrics (kana or romaji: Japanese) or USTX's phonemizer (ARPAsing,
    English: English). `readMidiTrack` is shared with the Label Vocal plugin's MIDI import.
  - File → Import… (and dropping files) takes .mid, .midi, .ust and .ustx besides audio. One undo
    step per file: a track per part (vocal or instrument, named from the file), one clip from the
    bar of its first note, the voice the file names if it's on this PC (a full path; else by
    folder or voice name, also in another version, "Rei ver3.1.1" for "Rei ver3.5.0", in the
    folders of the song's voices, the last voice used and the file's own folder, which finds a
    voicebank's sample songs), and the language. A song with no clips yet takes the file's tempo
    map and time signature; a song with clips keeps its own and says so.
  - Checked with the two sample USTs that come with Adachi Rei's UTAU voicebank (UTAU-made,
    Shift-JIS, `%VOICE%` paths to an older version): both import with her voice and sing.
  - Not imported: UTAU's older pitch bends (Mode1, PitchBend) and envelopes, OpenUtau's pitch
    curves and expressions; Label's automatic pitch sings instead. Candidates for later.
  - UTAU's Mode2 pitch bends (12 Dec 2026) come in as the clip's pitch curve. There's no official
    description of PBS/PBW/PBY/PBM; their meaning was read from OpenUtau's UST reader (MIT),
    whose comments document it: PBS is the first point (ms from the note's start; tenths of a
    semitone from the note), PBW the ms between points, PBY each later point's tenths of a
    semitone, PBM each segment's shape (s straight, r easing out, j easing in, empty both); a
    note right after another starts at that note's pitch. Label's own code builds the absolute
    line (a later note's bend over an earlier one's, held to the note's end), samples it every
    10 ms as cents from the flat line of the note sounding, and turns the track's automatic
    pitch off so the bends sing as drawn (a warning says how to turn it back up). Adachi Rei's
    "Chatsumi" sample (108 bends on 116 notes) imports with 853 curve points and sings in tune:
    sung pitch at 60 notes' middles, by harmonic sum, median 2 cents from the note.
  - Tests: `ScoreImportTests` (each format, lyrics, language, vibrato, warnings, errors),
    `tests/e2e/song-import-test.mjs` (UST, USTX into a song with clips, MIDI in 6/8, one undo
    step, it sings, a broken file).

- **Step 8 (12 Dec 2026):** our own ONNX Runtime build, Windows.
  - `tools/onnx/build-onnxruntime-windows.ps1` fetches the `v1.32.0` tag (shallow, with
    submodules), refuses to build unless it is commit `fab30a4` (the one Microsoft's DLL names),
    builds the shared library only (`--build_shared_lib --no_telemetry --targets onnxruntime`,
    Release, `--parallel 2` for a 16 GB PC) and packs the headers, the DLL and import library,
    `LICENSE`, `ThirdPartyNotices.txt`, `BUILD-INFO.txt` and `SHA256SUMS.txt` into one folder.
    1.32 turns telemetry on by default in builds from source (its 1DS backend), so
    `--no_telemetry` matters.
  - `cmake --preset windows -DLABEL_ORT_BUILD=<that folder>` uses it; empty (the default, and CI)
    keeps Microsoft's NuGet package. The helper's code is the same for both.
  - Checked on the test PC: with telemetry off, ONNX Runtime's Windows environment uses its no-op
    telemetry class. In the running voice helper, Microsoft's package registers the
    "Microsoft.ML.ONNXRuntime" telemetry provider ({3a26b1ff-7484-7484-7484-15261f42614d}) and ours
    doesn't (`logman query providers -pid`, sampled through a render); both register ONNX
    Runtime's local logging provider ({929dd115-...}), which records only for a trace session
    someone starts. The DiffSinger golden check (Adachi Rei DS, reference recorded with the
    package) passes with ours: phoneme timing identical, pitch 11.9 cents from the reference
    (33.6 allowed), loudness 0.63 dB; and with CHiAKi in English: timing identical, pitch 29.9
    cents (52.3 allowed), loudness -0.26 dB.
  - The library took about 30 minutes to configure and build with two parallel projects (its
    test programs then build too unless `--targets` limits it). A second run reconfigured and rebuilt everything and
    was stopped when the PC ran low on memory; the packed library is the first build's.
  - The first library was built before `--targets onnxruntime` was added and packed by hand, so the
    script as committed hasn't run end to end yet. A clean run of it (12 Dec, new work and output
    folders, `-Parallel 1`, nothing else running) fetched the source, configured, and built
    abseil, protobuf and onnx in about 25 minutes. It was then stopped by Claude Code's low-memory
    guard while compiling ONNX Runtime's precompiled header (`cmake_pch.cxx`). Sampled every 20
    seconds, free RAM never fell below 3.9 GB of 15.6 (commit 52% of its limit), so the trigger was
    a short spike between samples, not a steady shortage. To finish it, run the script in a
    terminal outside Claude Code (or start Claude Code with
    `CLAUDE_CODE_DISABLE_BG_SHELL_PRESSURE_REAP=1`); MSBuild picks up where it stopped in the same
    work folder (`%LOCALAPPDATA%\Label-dev\ort-clean`).
  - **The clean run finished (12 Dec, 22:19-23:22).** Started as its own process (outside Claude
    Code's shells), in the same work folder, `-Parallel 1`, other apps closed: it reconfigured, got
    past the precompiled header, built `onnxruntime.dll` and packed it with `BUILD-INFO.txt`
    (`--no_telemetry`; the build's own settings show `use_telemetry=False`) and `SHA256SUMS.txt`.
    So the committed script runs end to end. Label configured with it
    (`-DLABEL_ORT_BUILD=...\onnxruntime-1.32.0-label-clean`) passes the full unit suite (303 cases,
    "ONNX Runtime's telemetry switched off" included) and both DiffSinger golden checks: Adachi Rei
    DS timing identical, pitch 10.1 cents from the reference (21.4 allowed), loudness 0.23 dB;
    CHiAKi in English timing identical, pitch 31.1 cents (64.1 allowed), loudness -0.67 dB.
  - Left: Linux and macOS scripts; deciding when releases switch to it.

- **Step 9, the done-when (12 Dec 2026):** `tests/e2e/vocal-pro-test.mjs` runs it end to end: an
  OpenUtau file (USTX) with a Japanese and an English part and a tempo change at bar 3 imports as
  two vocal tracks with the voices it names (the synthetic test voices: `LabelTests
  --make-test-voice-en` now writes the English one for the end-to-end suites too); both sing with
  nothing missing; one sound is changed by hand in the Sounds lane's terms (the second さ sung with
  し's sound); a line is rewritten through the Lyric sheet's command (`track.setLyricLine`); the
  song exports; Save As and reopening keep the tempo map, voices, languages, the rewritten line
  and the hand-picked sound. 16 checks.
  - Measured on the test PC (Debug build, synthetic voices): import to sung 2.9 s, export 1.3 s.
    With real voices (the first two lines of 故郷 by Adachi Rei's UTAU bank, then the first line
    of Auld Lang Syne by Milk English, from one USTX found by singer name): 20 + 15 notes,
    nothing missing, import to sung 10.8 s, export 2.7 s (Debug build).

## Not in Vocal Pro

Pitch smart handles, vocal modes and AI retakes, GPU rendering, audio to notes (stage 5, "AI next"),
note groups reused across the song. Tension and breathiness wait for a DiffSinger voice with a
variance model to test them.
