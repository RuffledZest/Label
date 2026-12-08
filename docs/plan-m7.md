# M7 Plugin and macOS: plan (6 Dec 2026)

The last milestone of version one (M0-M7; the repo goes public after it). From architecture.md:
"vocal engine as a VST3/CLAP plugin for other DAWs. Also macOS: CoreAudio, signing, DMG (moved
from M5)." Two parts that don't depend on each other: the **plugin** (built and tested on the
Windows PC) and **macOS** (needs a Mac).

Same rules as every milestone: each step ends with something to try, lands with tests, and is
pushed on its own branch for the owner to merge. Nothing downloads a voice.

## Progress

- **Step 1 built (7 Dec 2026), waiting for the owner's review.** "Label Vocal" builds as VST3 and
  CLAP when configured with `-DLABEL_BUILD_PLUGIN=ON` (off by default; turning it on fetches
  clap-juce-extensions and adds the plugin targets, nothing else rebuilds). It is the same vocal
  engine as a vocal track in Label (TrackRenderer, UTAU, DiffSinger client) without Tracktion:
  `engine/plugin/LabelVocalProcessor`. Its window (`LabelVocalEditor`, a placeholder until step 4)
  chooses a voice folder and shows rendering; it sings a fixed test phrase, さ く ら on the first
  three beats, placed by the host's beat position (ppq) and tempo. State v1: voice, language.
  Bouncing offline, a block waits for its phrases (not on the message thread); live it never waits.
  Tests: `tests/unit/LabelVocalPluginTests.cpp` load the VST3 (JUCE's hosting) and the CLAP (Label's)
  as a DAW would: sings on the beats, state round trip, a 90 bpm bounce complete on its first pass.
  Opt-in WAV with a real voice: `LABEL_DIAGNOSE_PLUGIN_VOICE=<folder>` (`LABEL_DIAGNOSE_PLUGIN_OUT`).
- **Step 2 built (7 Dec 2026), waiting for the owner's review.** The plugin keeps its own part:
  notes, lyrics, note expression, curves, auto-pitch strength, voice and language, saved in the
  host's project as state version 2, JSON in the same shape as a vocal clip in project.json
  (docs/plugin-state.md; `vocal::Score` in engine/vocal/core/VocalScore, Tracktion-free, which Label's
  vocal tracks now share the curve names and ranges with). Version 1 (step 1) opens with the phrase
  it sang; a newer version's unknown properties are kept and written back. Until the editor (step 4),
  notes come from a MIDI file (Import MIDI... or drop one on the window: the track with lyric events,
  UTF-8 or Shift-JIS) and a typed lyric line (Japanese kana/romaji or English). English lyrics sing as
  in Label. Tests: tests/unit/VocalScoreTests.cpp (JSON both ways, lenient reading, reads what
  project.json writes, MIDI lyrics, lyric lines) and LabelVocalPluginTests (empty plugin silent; notes
  and curves from state; v1 migration; newer state kept; saved and reopened renders bit-identically).
  Fixed on the way: a new plugin that had never placed its score made an offline bounce wait; and a
  bounce now waits for a score at most once (a minute), then plays what is ready, instead of a minute
  on every block. Demo MIDI files with lyrics: `tools/demos/make-plugin-midi.mjs` (the melodies of
  make-demo-songs.mjs, now shared in tools/demos/songs.mjs).
- **Step 3 built (7 Dec 2026), waiting for the owner's review** (branch pc/m7-plugin-sync).
  - *In time with the host.* Each block plays the rendered audio at the time of the host's beat
    (ppq), so jumps and loops land on the beat; a block that runs past the host's loop end plays the
    rest from the loop start (most hosts don't split blocks there). Tempo maps: VST3 and CLAP tell a
    plugin only the tempo at each block, so Label Vocal learns the host's map while it plays
    (`vocal::TempoMap`, engine/vocal/core/TempoMap.h) and places its notes with it: a change heard
    between two blocks goes on the likeliest beat between them, what's heard from a beat on replaces
    what was known after it (the user may have edited the host's tempo). A phrase inside one tempo
    only moves; one across a newly heard change is rendered again. The map is saved in the state
    (`"tempo"`, optional, still version 2; docs/plugin-state.md). Bouncing, a block that hears a new
    tempo waits for the notes to be placed with it and rendered, so a first bounce is right.
    Limits: a song's first live play over a tempo change it hasn't heard sings the phrase across it
    late (re-rendered from there on); a host ramping its tempo is heard as many small steps.
  - *Label tells plugins it is bouncing.* Plugins in helpers: `setOffline` request (protocol version
    3, also on `load` so a restarted helper keeps it), and an offline block waits up to two minutes
    for the helper (was 5 s; Label Vocal itself waits up to a minute for its phrases). CLAP:
    `clap.render` in engine/clap/ClapFormat (main-thread: Tracktion calls setNonRealtime from its
    render thread, so it's handed to the message thread and waited for, up to 2 s).
  - Tests: tests/unit/TempoMapTests.cpp; LabelVocalPluginTests: a tempo change (same audio as the
    song at the new tempo from the first block that heard it, tempo saved), a loop ending inside a
    block, jumps, and Label Vocal bounced complete on its first pass through Label's CLAP hosting
    (told on the message thread and from a render thread) and in helpers (VST3 and CLAP). Each
    change was checked by breaking it: the matching test fails. Unit 186/186, e2e vst3/export/m2 51/51.
- **Step 4 built (7-8 Dec 2026), waiting for the owner's review** (branch pc/m7-plugin-editor).
  The plugin's window is Label's own UI: a WebView (WebView2) in the editor
  (`engine/plugin/LabelVocalEditor`) loads the same React bundle as Label, built into the plugin
  (EmbeddedUI + LabelUIData), and the page starts `ui/src/plugin/PluginApp` instead of `App`
  (initialisation data `mode: "plugin"`). PluginApp is a bar (the voice, as Label's track header
  shows it; Import MIDI...; undo/redo) over Label's Vocal Editor (`PartEditor`, the piano roll's
  editor with an `EditorHost` of kind "plugin": the host's tempo map for the axis, no clip end, the
  ruler doesn't seek, nothing to close). The bridge is `engine/plugin/PluginBridge`: the same wire
  format as Label's (client.ts unchanged), answering the Vocal Editor's own commands
  (clip.setNotes/setCurve/setLyrics, track.audition, vocal.setVoice/setLanguage/setExpression/
  setVocodersFolder, edit.undo/redo) on the plugin's one part, plus `plugin.state` and
  `vocal.importMidi`; events plugin.state, transport.tick (the host's playhead), app.notice;
  the rendered view at /vocal/part/<n>.bin.
  - *Engine changes:* the plugin keeps its own undo list (`engine/plugin/UndoHistory.h`; hosts
    can't take plugin steps; cleared when the host replaces the state); auditions sing while the
    host is stopped (it never called renderAudition before); the host's playhead and time signature
    reach the window; DiffSinger's vocoders folder is Label Vocal's own setting
    (`%APPDATA%\Label\Label Vocal.xml`), else Label's (`Preferences.xml`, only read: Label keeps it
    open and would write over a change); the voice helper is
    found next to the plugin file (`voicehost::helperExecutable`, `currentApplicationFile`) and
    shipped there (inside the VST3 bundle, beside the .clap); the lyric line logic Label's piano
    roll has (onto chosen notes, from a note, making new notes) is now `vocal::applyLyrics` with a
    `LyricTarget`, shared; the window's size is saved (`"window"`, still version 2). The WebView's
    data lives in `%LOCALAPPDATA%\Label\PluginWebView` (never next to the host's program); it exists
    only while the window is open. No WebView2: the window says so.
  - *Found on the way, Label:* a range export refused a song without clips ("nothing to export"),
    though a plugin that plays by itself sounds there; a range now gives the length.
  - Tests: tests/unit/UndoHistoryTests.cpp, VocalScoreTests (lyric targets), tests/ui/tempo.test.ts,
    and tests/e2e/plugin-editor-test.mjs: Label hosts Label Vocal (VST3, in a helper), opens its
    window and drives the plugin's page through its own DevTools port (debug builds,
    `LABEL_PLUGIN_CDP_PORT`, given by cdp.mjs): plugin mode, a note clicked into the grid, a lyric
    typed in, a lyric line that adds notes, Ctrl+Z/Ctrl+Y, rendering, the view and phonemes, the
    host's playhead while Label plays, saved and reopened (notes, lyrics, voice; empty undo list),
    bounced (sings). A screenshot of the window lands in tests/e2e/.work/plugin-editor/window.png.
  - Known limits: the host's playhead can't be moved from the plugin's ruler (VST3 has no way; CLAP's
    is a draft); while the window has keyboard focus, the host's own shortcuts (Space) don't reach
    the host; DiffSinger voices don't audition (as in Label). Not tried in another DAW yet (step 5,
    REAPER asked first).
- **Fixed 8 Dec 2026 (branch pc/analysis-cache-crash): the bug below.** Cause: when the last user of
  the VocalEngine closed (the bounce test ending after its plugin gave up waiting, Label quitting, a
  song closing, a plugin removed), `~VocalEngine` waited at most 10 s for its render threads and then
  freed the analysis cache. A render still analysing sounds (placing a phrase analyses every sound
  it hasn't seen, and didn't check for cancel) went on using it: heap-use-after-free in
  `AnalysisCache::get`, freed by `~VocalEngine`. AddressSanitizer showed exactly that on the first
  run of `tools/vocal-stress` `teardown` (Teto VCV, Amazing Grace, closed 3 s in). Fix: renders check
  for cancel between sounds while placing them, and the engine waits for every render without a time
  limit (closing takes up to ~2.5 s under AddressSanitizer). Checked: teardown at 0.5, 3, 8, 20, 45 and
  62 s into a render, no problem; unit tests 215/215 (golden audio unchanged); e2e vocal, English,
  DiffSinger, plugin editor, engine and crash suites 159/159; the plugin bounce sings in 13 s on a
  quiet PC. Seen on the way, not changed: with all 16 CPU threads busy (a burner at normal priority;
  render threads run at low priority), the Debug plugin bounce can still give up after its 60 s
  (offlineWaitMs) and come out silent. That was 3 runs out of 3 before the fix and 1 out of 3 after
  (cancelled renders no longer use up the CPU). A host bouncing on a busy PC could hit it.
  **Fixed 8 Dec (branch pc/bounce-busy-pc):** a bounce now waits as long as phrases keep finishing,
  however slowly (`TrackRenderer::waitWhileRendering`), and gives up only after two minutes in which
  none finished (a stuck render). Render threads stay at low priority, so a busy PC makes a bounce
  slower, not silent.
- **Open bug (7 Dec), Label's UTAU engine, not the plugin:** rendering Amazing Grace in English with
  Teto's VCV bank crashed 3 times out of 3 in `AnalysisCache::get` (an access violation inside its map)
  while the PC was heavily loaded (another session's agents running), about 30 s into rendering;
  with the PC quieter it rendered in ~14 s, 0 crashes in 3 runs, and with the debug heap checked
  every second it didn't crash either. Memory was fine (95 MB, 20 GB commit free), so it looks like a
  timing-dependent race between render threads. Label's vocal tracks run the same code. Reproduce:
  `node tools/demos/make-plugin-midi.mjs <dir>`, then the opt-in plugin bounce with
  `LABEL_DIAGNOSE_PLUGIN_MIDI=<dir>/Amazing Grace (76 bpm, English).mid`, `..._BPM=76`, `..._LANGUAGE=en`,
  Teto 連続音, while the machine is busy. Next: an AddressSanitizer build of LabelTests (heavy; when
  the owner is away).
  Read through on 7 Dec (step 3 session), no fix yet: AnalysisCache itself looks right (every map
  and list access is under its lock; eviction skips unfinished analyses, and at ~95 MB it never runs
  against the 512 MB limit; the key's file calls use a private copy of the path). WORLD keeps its
  random state per call. So the map is more likely the victim than the cause: memory damaged by
  something else on another render thread (an overrun, or a juce::String/File shared between threads
  and converted to Windows text, the M4 lesson). A lighter first step than ASan, no rebuild: Windows'
  full page heap for LabelTests.exe (gflags from the Windows SDK's Debugging Tools, not installed),
  which stops at the bad write itself; still slow and memory-hungry, so also when the owner is away.
- **Found on the way, for step 3:** Label as a host doesn't tell plugins it is bouncing when they run
  in helpers (the helper protocol has no "offline" flag), and its CLAP hosting doesn't offer CLAP's
  render extension. Both matter for any plugin that renders ahead, not only Label Vocal.
- **Step 5 built (7 Dec 2026), waiting for the owner's review** (branch pc/m7-plugin-daw-test). The
  plugin's done-when, in REAPER 7.86 (a portable copy in `%LOCALAPPDATA%\Label-dev\reaper`, installed
  for this with the owner's OK; it goes once step 5 is accepted). `tests/e2e/reaper-test.mjs` does
  the whole check without a person: REAPER starts with its own settings file (Dummy Audio, so no
  sound device is touched; plugin folders pointing only at the build), a Lua driver inside REAPER
  (`tests/e2e/reaper-driver.lua`, driven by `reaper.mjs`) adds Label Vocal to a track, the test
  drives the plugin's window (Label's Vocal Editor) through its DevTools port to choose the voice and
  import Sakura with its lyrics (`tools/demos/midi.mjs`, shared with make-plugin-midi.mjs), REAPER
  plays it live (track meter, the window's playhead, the tempo learned), saves (File: Save), quits,
  opens it again (song, lyrics, voice, tempo back), and renders it from its command line
  (`-renderproject`, a fresh REAPER bouncing while the plugin still has to sing). The bounce is
  checked note by note: `tests/e2e/audio-check.mjs` measures each note's pitch by harmonic sum
  (YIN, tried first, read Teto's "i" vowels and some notes an octave off; a spectrum checked by
  hand showed Teto on pitch). Checked by breaking it: notes a semitone off or a beat late fail.
  Options: LABEL_REAPER_VOICES, LABEL_REAPER_FORMATS, LABEL_REAPER_OUT (copies the bounces).
  - *Found and fixed in the plugin (and Label):* quitting the host, or removing the plugin, while a
    DiffSinger phrase rendered froze the host until the phrase was done (~24 s in REAPER): the
    engine waited for its render threads, which waited for the voice helper. Now
    `VoiceHost::shutdown` (first thing in `~VocalEngine`) gives up on the helper at once (quit:
    1.1 s). And every phrase was sent to the helper at once, which sings one at a time, so phrases
    replaced before they were sung (an edit, or the plugin placing its notes again as a reopened
    song settles) were still sung: a reopened song waited ~100 s for its first phrase, and REAPER's
    command-line bounce came out with silent phrases. Now `VoiceHost::requestInTurn` sends one
    phrase at a time, in order, and one cancelled while it waits is never sent. Label's DiffSinger
    tracks gain the same: edits no longer queue stale renders. Unit tests for both (each fails
    when its fix is taken out).
  - *Result (7 Dec):* all checks pass for Teto (重音テト単独音) and Adachi Rei DS v111.1, VST3 and
    CLAP. Teto: renders in ~6 s, bounce 8 s, 50/50 notes on pitch. Adachi Rei DS: renders in ~58 s
    (full quality, the plugin's only quality), REAPER's command-line bounce ~100 s (it renders the
    song again in a fresh REAPER), 43-47/50 notes measured on pitch: the misses read an octave off,
    but the spectrum shows the fundamental at the note (DiffSinger's vibrato smears the upper
    harmonics the measure adds up). The bounces and projects are in
    `Downloads\LabelOutputFiles\Label Vocal in REAPER (7 Dec)`.
  - *Not bugs, for the record:* REAPER marks a song changed when a plugin window is closed (ReaEQ
    too: REAPER stores window positions); its dialogs show buttons as panes, so `reaper.mjs` finds
    them by name.

## Part A: "Label Vocal", the vocal engine as a plugin

**What it is.** An instrument plugin (VST3 and CLAP; AU too on macOS) that sings in another DAW
(FL Studio, REAPER, Ableton, Logic...) with the same voices, render cache and Vocal Editor as Label:
UTAU voicebanks and DiffSinger voices.

**The main question: where do the notes and lyrics live?** A singing plugin can't sing straight
from the host's MIDI as it plays: it renders whole phrases ahead of time (a DiffSinger phrase takes
seconds), and DAWs have no standard way to send lyrics. Two ways it is done:

1. **The plugin has its own Vocal Editor (recommended).** Its window is Label's piano roll with
   lyrics, phonemes, pitch pen and lanes. The notes are kept inside the plugin and saved with the
   host's project; the plugin plays them in time with the host's timeline (it follows the host's
   playhead and tempo). This is how Synthesizer V's and VOCALOID's plugins work. Notes can also be
   brought in by dragging a MIDI file onto the editor.
2. **The plugin sings the host's MIDI notes,** lyrics typed into the plugin and handed out to the
   notes in order. Simpler to explain, but a note moved in the host changes which lyric it gets,
   and nothing can render ahead until the notes have been played once.

**Steps:**

1. **The plugin target.** `engine/plugin`: a JUCE instrument plugin, "Label Vocal", built as VST3 and,
   through free-audio's `clap-juce-extensions` (MIT; JUCE 8 can't build CLAP plugins by itself),
   as CLAP. It loads a voice and sings a fixed test phrase in time with the host. Tested inside
   Label itself (which hosts VST3 and CLAP) and in JUCE's AudioPluginHost.
2. **Its state.** The notes, lyrics, curves and voice saved in the host's project, versioned like
   project.json (every format change ships a migration), restored on reopening.
3. **In time with the host.** Phrases placed by the host's playhead (beats and tempo, including
   tempo changes, loops and jumps). When the host bounces offline, the plugin waits for its phrases
   (allowed offline, never during live playback).
4. **The editor in the plugin window.** Label's UI in a "plugin" mode: only the Vocal Editor, the
   same bridge with the commands it needs. The voice helper and plugin helpers are found next to the
   plugin file.
5. **Done when (plugin):** Teto (UTAU) and Adachi Rei DS sing a song in another DAW on Windows,
   saved, reopened, bounced.

## Part B: macOS

6. **Label builds and runs on a Mac.** CoreAudio, the WebView (WKWebView), plugin hosting (AU,
   VST3, CLAP), the helpers inside the app bundle (`Contents/Helpers`), recording and crash recovery.
   Nothing can be tested for macOS from the Windows PC, so this needs a Mac: the owner's friend
   (may join the repo as a collaborator; independent, no tasks can be given) or GitHub's macOS
   machines (each minute counts ten times against the free allowance).
7. **The plugin on macOS,** as AU, VST3 and CLAP.
8. **A DMG,** and signing (below).

**Found by the first Mac build (8 Dec, #42), still open:** JUCE never collects (`waitpid`) a plugin
helper that has ended, on macOS and Linux, so each leaves a process-table entry until Label quits
(harmless; fixing it means the helper sending its pid). The unit tests end with
`juce_Timer.cpp:99` (a timer outliving JUCE's message system at exit) on macOS and Linux.

**DiffSinger on Macs:** Microsoft's ONNX Runtime package has a library for Apple Silicon Macs only
(osx-arm64). On Intel Macs DiffSinger voices wouldn't sing (UTAU would) unless another build is
found. Our own build, once the source is back on GitHub, could cover Intel Macs too.

## Decided (owner, 6-7 Dec 2026)

- **The plugin has its own Vocal Editor** (way 1 above), as Synthesizer V's and VOCALOID's plugins
  do. An instrument plugin, "Label Vocal": VST3 and CLAP on Windows, AU too on macOS.
- **The plugin comes first;** macOS is best effort.
- **No Apple Developer Program for now:** Mac users allow Label by hand; the Mac guide says how.
- **Mac builds:** the owner's friend, as a contributor to the repo, independent (no tasks given).
  The repo gets a Mac guide that a person or their Claude can follow alone: build, what to try,
  what to check, how to report or contribute.
- **Before the plugin, two UI fixes** the owner found (the plugin reuses this UI): a loop range made
  on the ruler can't be removed or undone; an empty instrument or vocal track gives no hint how to
  get to the piano roll (a "+ click to add a MIDI clip" placeholder). Then a UX pass over the other
  features, listed for the owner to pick from.

- **The AI assistant with MCP tools moves into version one** (owner, 7 Dec: "keep it in the version
  one, I don't think we should move it past the M7"). It gets its own plan after the plugin.
- **The UX pass: all nine items** (owner, 8 Dec, from a screenshot tour of the app): mixer faders in
  line (a shared subgrid), the status bar's figure called latency, DiffSinger on the start screen,
  new clips named after their track, Count-in/Punch as words, zoom buttons (−, Fit, +) and Z for the
  whole song, each plugin once in + Track/+ Effect (VST3 when both formats are installed), a
  shortcut sheet (? or F1, File menu, status bar), the voice in the Vocal Editor's Track panel.
- **After M7, in this order** (owner, 8 Dec; "Pro" in docs/feature-spec.md, minus what's built):
  1. Release 1.0: a Windows installer and release builds, the privacy page, CI on once public.
  2. Vocal Pro: phoneme editing and timing, a whole-song lyrics panel, voice changes mid-track,
     UST/USTX import, MIDI import with tempo changes, DiffSinger auditions, native English, our own
     ONNX Runtime build when its source is back.
  3. Arranging and editing: tempo/time-signature changes along the song, folder tracks and groups,
     crossfades, slip/ripple editing, clip gain, time-stretch and pitch-shift, MIDI CC lanes,
     groove quantize.
  4. Mixer and sounds: sidechain, pre/post sends, LUFS meters, de-esser/gate/saturation/chorus,
     vocal pitch correction, the instrument browser, a drum machine.
  5. AI next: audio analysis for the assistant (tempo, key, chords, melody, stems), audio to notes.
  macOS goes on alongside, with the owner's friend.
- **Left to Claude's recommendation** (owner, 7 Dec): the test DAW, Intel Macs, the order.
  - Test DAW on Windows: **REAPER** (hosts VST3 and CLAP, small, its evaluation is free and keeps
    working). No DAW is installed on the PC; installing it is asked first, when the plugin is ready.
  - Intel Macs: UTAU only, DiffSinger on Apple Silicon, until an ONNX Runtime build for Intel Macs
    exists.
  - Order: the two UI fixes (done 7 Dec, PR #26), then the plugin (steps 1-5), the Mac guide, then
    the AI assistant; the UX pass in between, as the owner picks.

## What the owner decides (as first asked)

1. **Where the plugin's notes live:** its own Vocal Editor (1, recommended) or the host's MIDI (2).
2. **Which DAW(s) to test the plugin in** on Windows (whatever you use or would like it to work in).
3. **Signing on macOS:** Apple's Developer Program ($99 a year) lets Label be signed and notarized,
   so it opens normally. Without it, every user has to allow it by hand in System Settings
   (macOS 15 made that harder). Unsigned builds are fine for testing with your friend; the question
   is for the public release.
4. **How Mac builds happen:** your friend's MacBook, GitHub's macOS machines (sparing, per the CI
   budget), or both.
5. **Intel Macs:** is "UTAU only on Intel Macs, DiffSinger on Apple Silicon" acceptable for version
   one?

Part A can start as soon as question 1 is answered; Part B waits for 3-5 and a Mac.
