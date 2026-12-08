# Label — open-source DAW + vocal synthesizer

## What this is
Label is one native desktop app: a full DAW (Logic Pro / FL Studio class) where
"Vocal" is a track type. Vocal tracks sing user-supplied UTAU voicebanks (v1)
and DiffSinger models (later). No voices are bundled; users bring their own.
Licence: AGPLv3.

The owner is building this as software he will use every day, not a demo.
Professional quality is the bar: stable, fast, no lost work.

Read docs/context.md first: it records every decision made during planning
and why. Then docs/feature-spec.md and docs/architecture.md.

## On a Mac, or new to the repo as a contributor?
Read docs/mac-guide.md first. macOS is the open part of M7 and is done by independent
contributors (no tasks are assigned): the guide has the rules for working in this repo (branches,
PRs, no CI runs), how to build on a Mac, what is known not to work yet, and what is most useful
to try or fix. The rest of this file is the owner's running status, written for his Windows PC
sessions; its "Rules learned" notes apply everywhere.

## Decisions (final)
- Name: Label (working name; keep it in ONE place — a single config/constants
  file — so renaming later is a find-and-replace, not a refactor)
- Project bundle extension: `.label` (folder bundle, see architecture.md)
- Engine: C++20, CMake, JUCE 8 (AGPLv3) + Tracktion Engine (GPLv3) as DAW core
- UI: React + TypeScript + Vite, rendered in a JUCE 8 WebView
- Bridge: typed message protocol between React and C++ (commands in,
  state diffs + meters out); shared TypeScript types generated or hand-kept
  in one file
- Voice engines: UTAU via our own WORLD-vocoder resampler; DiffSinger via
  ONNX Runtime (milestone M6)
- Platforms: Windows first (MSVC, WASAPI, then ASIO); macOS and Linux must
  keep compiling from day one

## Rules
- Clean-room: never decompile, disassemble or copy code/assets from Logic,
  Synthesizer V, VOCALOID, Piapro Studio or any closed tool. Use public
  documentation and open-source code with compatible licences only; credit
  every dependency in THIRD_PARTY.md.
- Never bundle or download voicebanks; the app only loads what the user points it to.
- Audio thread: no allocation, no locks, no file I/O, no UI calls.
- Vocal rendering runs on worker threads into a render cache; the audio
  thread only plays cached buffers. The UI never blocks on synthesis.
- Autosave + crash recovery are v1 requirements, not polish (user research:
  lost sessions are the #1 complaint about existing tools).
- project.json carries a format version; every format change ships a migration.
- Every feature lands with tests. Vocal renders get golden-audio tests so
  updates can't silently change or break output.
- Keep the build green on all three OSes (CI once M1 lands).

## Working with the owner
- He knows HTML/CSS/JS/TS/React well and owns the UI; C++ experience is
  mostly DSA-style. Explain C++ design choices in plain terms in PR/commit
  descriptions and when asking for decisions.
- Stop and show results at the end of each milestone before starting the next.
- Ask before adding a dependency with a licence other than MIT/BSD/Apache/
  GPL-compatible.

## Current milestone
M0 Skeleton: done (Oct 2026).

M1 DAW playback: done and accepted by the owner (Oct 2026). Tracktion Engine
owns audio (follows the Windows default output live); Session handles every
UI command; project.json (engine/daw/ProjectFormat.h) is the versioned save
format; autosave + crash recovery via engine/daw/Recovery.h; arrange view in
ui/src/arrange. Drag-and-drop file paths need patches/juce (applied at
configure). Tests: ctest --preset windows (unit), node tests/e2e/run-all.mjs
(64 end-to-end checks).

Since then (owner-reviewed M1): clipboard + File/Edit menus + open by
drop/command line; audio settings panel (driver, device, rate, buffer;
never leaves the user silent); C++ unit tests (tests/unit, doctest, 14 cases
incl. a bit-identical render after save/reopen) and GitHub Actions CI
(manual only since 21 Oct to save the free minutes: gh workflow run CI -f platforms=linux; see .github/workflows/ci.yml).

M2 MIDI and mixer: built overnight 17 Oct 2026, waiting for the owner's review.
Instrument tracks (4OSC presets in engine/daw/Instruments) and MIDI clips; piano
roll (ui/src/pianoroll); export to WAV/FLAC in the background (engine/daw/Exporter);
mixer with built-in effects (engine/daw/Effects, Label's own limiter in
engine/dsp/Limiter); VST3 hosting (engine/daw/PluginLibrary, PluginWindows; test
plugins in tests/fixtures); buses and post-fader sends (engine/daw/Sends).
project.json is version 3. Done-when check: tests/e2e/m2-beat-test.mjs (drums,
bass and a VST3 synth exported as a 24-bit WAV). The owner's list of things to
try is docs/TESTING-NEXT.md.

Known gaps: VST3 plugins ran in Label's process until M5 step 5 (now each runs in its own
helper; scanning still runs in Label). No drum
instrument yet: drums are audio clips.

M2 reviewed by the owner (17 Oct 2026); fixes from the review landed: multi-clip
selection (Ctrl/Shift-click, drag a box) with group move/copy/paste/delete, paste
that doesn't pile up, magnetic clip edges, quantize that does something, longer MIDI
clips. Owner said to go ahead with M3.

M3 First singing: built 17 Oct 2026, waiting for the owner's review. Vocal track
kind; UTAU voicebanks (engine/vocal/utau: Shift-JIS text, oto.ini, prefix.map),
Japanese CV/VCV phonemizer and kana/romaji lyrics, a WORLD-based renderer
(resampler + wavtool in one pass, WORLD at external/World built optimised in
cmake/world), per-phrase render cache on worker threads (engine/vocal/core),
VocalPlugin as the track's sound source, daw/Vocals.h. project.json is version 4.
UI: + Track → Vocal Track, voice row in the track header, lyrics in the piano roll
(double-click a note, or Lyrics… for a line). Tests sing with a generated voicebank
(tests/unit/TestVoice; LabelTests --make-test-voice <dir> for e2e); golden audio in
tests/golden. Done-when check: tests/e2e/m3-song-test.mjs. The owner needs to download
Kasane Teto himself (we never download voices). M3 accepted by the owner (17 Oct 2026, Teto
singing).

M4 Vocal Editor: built 17 Oct 2026, waiting for the owner's review. The piano roll of a vocal
track: rendered pitch line + waveform (TrackRenderer::getView, served as /vocal/<track>/<n>.bin,
ui/src/vocal/view.ts), phonemes above notes, pitch pen (curves stored relative to the automatic
line), Volume/Gender/Tension/Breath lanes (engine/vocal/utau/Synthesizer.cpp shapeFrame), per-note
vibrato/glide and per-track auto-pitch strength (inspector), sung audition while dragging
(TrackRenderer::audition, own thread), lyrics that create notes, expand-to-window, editor playhead
+ ruler seek, vocal waveforms on arrange clips. Curves live on the MIDI clip in beats
(daw/Vocals.h). project.json is version 5. Done-when check: tests/e2e/m4-editor-test.mjs; curve
maths in tests/ui. Label writes a crash backtrace to %LOCALAPPDATA%\Label\Crashes. Rule learned:
never call JUCE file methods on a juce::File shared across threads (toWideCharPointer writes into
the shared string); use a private copy (privateCopy in Synthesizer.cpp).
English lyrics (owner asked, 17 Oct): a vocal track's language can be English; words are looked
up in the CMU Pronouncing Dictionary (external/cmudict, embedded via cmake/cmudict) and sung with
the voicebank's Japanese sounds (engine/vocal/english, applied in vocals::updateRenderer).
project.json is version 6. Demo songs: tools/demos/make-demo-songs.mjs (public-domain songs only).

M4 review (18 Oct 2026, owner listened to the demos): fixed the hoarse/static sound (WORLD D4C's
voicing test now runs on consonants only, AnalysisCache::analyse in Synthesizer.cpp; measure voices with tests/unit/VoiceDiagnosis.cpp,
LABEL_DIAGNOSE_VOICE=<bank>), clearer English (consonant-only finals/clusters,
VocalNote::consonantOnly), song end marker + loop + metronome + time signature (daw/SongEnd.h,
ui/src/arrange/SongEnd.tsx; project.json "playback"), start panel for empty songs. Rebuilt demos in
Downloads\LabelOutputFiles\M4 review fixes. Waiting for the owner's review. Native English needs
English voicebanks (ARPAsing, Pro) or DiffSinger (M6).
M4 accepted by the owner (19 Oct 2026) after one more fix: a sound whose preutterance is shortened
skips the start of its recording (place() in Synthesizer.cpp), so "amazing" no longer sings
"ama-is-ing". Demos: Downloads\LabelOutputFiles\Amazing fix (19 Oct).
M5 Pro DAW (plan: docs/plan-m5.md). Step 1 Recording built 19 Oct 2026, waiting for the owner's
review: engine/daw/Recording (inputs, arming, monitoring, crash-safe takes: a journal while
recording + WAV header repair in recovery), Session (transport.record, track.setArm/setInput/
setMonitor, live take waveforms in the tick), DawEngine input device (only an input chosen in
settings opens at launch), ui/src/arrange/LiveTake.tsx. Tests: tests/unit/RecordingTests.cpp
(Tracktion's EnginePlayer feeds a simulated input), tests/e2e/record-test.mjs (needs a microphone).
Rules learned: never let JUCE read a crash-cut WAV before recording::repairWav (its reader parses
the audio as chunks and can crash); Tracktion's relative paths for recorded files are one folder
off (Project's filePathResolver handles both); with no input open Tracktion still lists
placeholder inputs that record silence (recording::hasOpenInput). Step 1 accepted by the owner
(19 Oct 2026).
Step 2 Takes and comping built 19 Oct 2026, waiting for the owner's review: the ruler range
(songend::rangeOf, loop/punch; ui/src/arrange/Range.tsx), loop recording (a take per pass) and
punch, take folders (engine/daw/Takes: Label's own model, kept on the track state and played as
ordinary crossfaded clips rebuilt from the comp; Session folds new recordings in after Tracktion's
callback), the Takes editor (ui/src/takes). project.json is version 7. Tests:
tests/unit/TakesTests.cpp, tests/ui/comp.test.ts, tests/e2e/takes-test.mjs. Rules learned:
Tracktion's take/comp classes need its project database (not usable here); Tracktion refuses to
loop and punch at once and lists a loop recording's first file twice in its takes.
Step 3 Automation built 19 Oct 2026, waiting for the owner's review: lanes under tracks (A key;
ui/src/automation, curve maths ported from Tracktion and checked against it), engine/daw/Automation
(lanes keyed "<plugin id>/<param id>", per-track read/touch/latch/write via Tracktion's
AutomationRecordManager; Session::setParameter hands it the gesture while playing), mixer strips
show the mode and follow curves. project.json: optional "automation" per track (still version 7).
Tests: tests/unit/AutomationTests.cpp, tests/ui/automation.test.ts, tests/e2e/automation-test.mjs.
Rules learned: Tracktion writes curve-driven values back into plugin state during playback, so save
the user's value (automation::stableStateOf) or every Play marks the song unsaved; a plugin's state
property for a parameter can't be guessed from its id or value (find it with automation::propertyOf).
Step 4 Export built 19 Oct 2026, waiting for the owner's review: range, stems, loudness targets and
a loudness report (engine/daw/Exporter over Tracktion's RenderSpecification/RenderQueue and
analyseAudioFile; ui/src/settings/ExportDialog.tsx, loudness.ts). Rules learned: muted tracks feed no
buses in Label (DawEngine's behaviour) except tracks a stem render mutes (Exporter::sendsWhileMuted);
the unit-test engine must mirror the app's EngineBehaviour or tests miss what users hit; menus are
portals (a list inside the mixer or track headers got clipped).
Step 6 ASIO built 19 Oct 2026, waiting for the owner's review: JUCE_ASIO (headers shipped with JUCE,
GPLv3 option), DawEngine (single-device drivers, all inputs open, main output pair routed through
Tracktion's default wave output), Audio Settings UI. Tests: tests/e2e/asio-test.mjs (the laptop has
Realtek ASIO), settings-test output pairs.
Imports copy files on a worker thread (Session::importFiles, Project::prepareImport/placeImport). Rule learned: e2e tests that touch audio settings must
put back exactly what they found (they're the owner's real settings).
Test sweep (20-21 Oct): every open item in docs/TESTING-NEXT.md that a test can check now has one.
Fixes it found: a recorded automation pass bent the curve after it (automation::PassKeeper puts a
point back on the earlier curve); a stuck driver (Realtek ASIO) opened without sound and left the
user silent (DawEngine::deviceIsRunning, also at launch); switching outputs stopped playback
(DawEngine::resumePlayback); Teto's VCV bank has no "- さ" phrase starts, so phrase starts were
silent (Phonemizer borrows "a さ" from its consonant, Unit::borrowed). Rules learned: Tracktion
clears a parameter's recording flag before it writes a latch pass (wait for the record manager);
Tracktion stops the transport when the device restarts, up to ~1.5 s later. Microphone suites
skip with `run-all.mjs --no-mic` (the owner may be using the mic).
Teto VCV review (21 Oct): English clusters ("blind", "sweet") borrow from the consonant-only note's
vowel and skip the measured lead-in vowel (SoundAnalysis::leadInEndMs); D4C's voicing test only
stands where the recording isn't periodic (it cracked "り"/"うぃ" vowels). Per-frame view of a bank's
sounds: LABEL_DIAGNOSE_SOUNDS="i り|a うぃ" with LABEL_DIAGNOSE_VOICE. Rebuilt phrases in
Downloads\LabelOutputFiles\Teto VCV fixes (21 Oct). Rule learned: a VCV oto's consonant area runs
into the sung vowel, and its overlap ends before the lead-in vowel does; don't trust either as a
phonetic boundary.
MP3 export (21 Oct, owner asked): LAME 3.100 built by cmake/lame (tarball fetched at configure,
SHA-256 checked) as libmp3lame, copied next to Label.exe and LabelTests.exe (label_ship_lame) and
loaded at runtime by Tracktion (TRACKTION_ENABLE_LIBLAME); JUCE_USE_MP3AUDIOFORMAT reads MP3s.
Exporter::Settings::mp3Kbps; Export dialog Format → MP3. Version one = M0-M7; repo public after it.
Step 5 Plugin crash isolation built 21 Oct 2026, waiting for the owner's review: engine/isolation
(IsolatedPlugin via Tracktion's PluginManager::createPluginInstance hook; LabelPluginHost, one per
plugin, shipped next to the app by label_ship_plugin_host; shared memory, one block behind; Reload;
"Run inside Label" keyed by isolation::switchKey in Preferences "pluginsInsideLabel"). Tests:
PluginHostTests (crash + restart), vst3-test.mjs (kills helpers). A helper's crash backtrace goes to
%APPDATA%\Label\Crashes\plugin-helper-*.txt. Rules learned: release a plugin before preparing it
again (else it keeps old-size buffers and overruns them); never reset counts shared with the helper
(Tracktion prepares a plugin while another graph plays it); destroy dead helpers off the message
thread (JUCE's goodbye waits seconds); Tracktion rewrites an in-process plugin's identifier and path;
a target's POST_BUILD copy doesn't run when only a dependency changed (stale helper: use a copy target).
Step 5 finished 23 Oct 2026: scanning in a helper on a background thread (isolation::HelperScanner
replaces Tracktion's scanner, which would start a second Label; blocklisted files shown in the
Plugins dialog with Try Again), MIDI out through shared memory (Protocol version 2). Test plugins
that crash/hang on scan: tests/fixtures/misbehaving (built without a VST3 manifest, else the build
runs them). Rules learned: juce::ChildProcess's destructor doesn't kill the process, so a helper hung
on its message thread must end itself (HostMain's handleConnectionLost); a crashing debug helper takes
~5 s to die (the crash report's backtrace loads symbols), so don't use short timeouts to tell a crash
from a hang.
Step 7 CLAP built 23 Oct 2026, waiting for the owner's review: engine/clap/ClapFormat (a JUCE
AudioPluginFormat, registered by isolation::install, so CLAP runs in helpers, scans, saves and
switches "inside Label" like VST3), CLAP 1.2.10 headers via cmake/clap (MIT). Test .clap:
tests/fixtures/clap (gain, synth, octave note effect). Checked with Surge XT's CLAP. Rule learned: a
plugin window on Windows needs its own native child window (juce::HWNDComponent); attached straight
to JUCE's window it is painted over (blank window). e2e drives Label on port 9339 (LABEL_CDP_PORT),
not 9222, which the owner's Chrome may hold; cdp.mjs refuses pages without Label's bridge.

Step 8 Linux (30 Nov-5 Dec): runs and passes every test under WSL (tools/wsl/linux-e2e.ps1);
a stalled output device is reopened (DawEngine::checkForStall). AppImage: tools/package/
linux-appimage.sh after the linux-release preset; WebKitGTK, GTK and ALSA come from the system;
built on Ubuntu 24.04 it needs glibc 2.38+. Rule learned: export CMAKE_BUILD_PARALLEL_LEVEL=1
before configuring in the capped VM (JUCE builds juceaide with ninja's default jobs; it filled
the VM). macOS not started.
First real-desktop test (friend, Linux Mint 22.2, 5 Dec): blank white window. JUCE 8 dlopened
GTK/WebKitGTK by -dev-only names; patches/juce/0003 uses the runtime names (as JUCE 9 does), and
MainComponent shows what's missing instead of white. Label logs its sound output, watchdog
reopens and "window loaded" with juce::Logger (DBG is gone in release builds). Rule learned:
test an AppImage on a Linux without -dev packages before it leaves (WSL distro LabelClean).
Second test: works; on ALSA's sound-server bridges Label now opens 2 channels at 48 kHz unless
the user picked a rate (DawEngine::fitToSoundServer; JUCE opened all 64 the bridge offers), logs
dropouts, saves and quits (daw/Log.h), and Ctrl+C/SIGTERM keep unsaved work for recovery.
Preferences on Linux: ~/.config/Label (JUCE's default was ~/Label).
M5 closed 6 Dec 2026 (owner: no promise of another round with the Linux friend, move on):
summary and carried-over items at the end of docs/plan-m5.md; macOS moved to M7 (owner, 5 Dec).
M6 DiffSinger: plan in docs/plan-m6.md (CPU first, a helper process, our own ORT build without
telemetry; research in docs/design-diffsinger.md on PR #9). Owner said go (5-6 Dec). Step 4 built
6 Dec 2026 first (light on memory; the ORT build waits for a time the owner is away): notes to model
inputs in engine/vocal/diffsinger/Inputs (phonemes from the voice's dictionary, timing fitted to the
notes, the padded frame grid with DiffSinger's round-half-even(total/frame + 0.5) rule, word and
note inputs, lanes onto frames). Tests only so far (tests/unit/DiffSingerInputsTests.cpp); not in
the app until step 5. Choices for the owner listed under step 4 in docs/plan-m6.md.
Step 3 built 6 Dec 2026: DiffSinger voice folders load (engine/vocal/diffsinger/Voice, YAML via
rapidyaml in cmake/rapidyaml as the self-contained label_yaml library), vocoders found in the
"vocodersFolder" setting, track header shows Needs vocoder… / DiffSinger · Can't sing yet. No
project.json change (the voice is still a folder path; its kind is read from the folder). Rule
learned: a library linked into LabelTests/LabelApp must not pass compile definitions or include
folders on (PUBLIC), or every file of those targets recompiles, JUCE and Tracktion included.
Step 2 built 6 Dec 2026: LabelVoiceHost (engine/voicehost: console helper, no window, shipped by
label_ship_voice_host) and VoiceHost (owned by VocalEngine; starts on first request, any thread,
crash/hang -> message + fresh helper). Messages over the pipe only, no shared memory (no audio-thread
traffic; 8 MB round trip ~46 ms). Requests: hello, echo, load/unload, crash/hang for tests; step 5
adds sing. Tests: tests/unit/VoiceHostTests.cpp.
Step 1 changed (owner, 6 Dec 2026): ONNX Runtime's source repo has been 404 on GitHub since ~17 Nov,
so for now cmake/onnxruntime uses Microsoft's official NuGet build 1.32.0 (pinned), linked only into
LabelVoiceHost (delay-loaded on Windows), telemetry off (ORT_DISABLE_TELEMETRY set by Label and the
helper, ORT_API_MANUAL_INIT, DisableTelemetryEvents). Measured: no network from the helper; on
Windows 4 ETW start-up events (hardware/version info) that nothing can stop with Microsoft's build.
Swap to our own --no_telemetry build when the source returns. engine/voicehost/Onnx runs models
(run/forget/onnx requests); test model tests/fixtures/onnx/add-mul.onnx.
Step 5 built 6 Dec 2026: DiffSinger voices SING. engine/voicehost/Singer (the model chain, "sing"
request), engine/vocal/core/PhraseSinger (render cache takes a UTAU bank or a DiffSinger voice);
failed phrases are silent, shown as "Couldn't sing", retried after 10 s. Heard with Adachi Rei DS
v111.1 (Downloads\Voicebanks\足立レイ DS v111.1; opt-in tests LABEL_DIAGNOSE_DS=<voice>). Not
yet: DS auditions, per-model caches in the helper.
Step 6 built 6 Dec 2026: RenderQuality draft (6/4 steps) while editing, full (20/10) on export
(quality not in the cache key; export waits for full, drafts play meanwhile, full stays after);
variance model stage (unheard: no voice with one); Volume lane = gain without an energy curve;
lanes a DS voice can't use are hidden ("lanes" in its state); Auto pitch = pitch model expr.
Step 7 / M6 BUILT 6 Dec 2026, waiting for the owner's review (summary at the top of docs/plan-m6.md
Progress): done-when met (M3 song sung by Adachi Rei DS, owner listened: clean); measured draft
2.7 s / full ~6.3 s per 4.3 s phrase, helper ~1 GB with the voice; DiffSinger golden checks use
tolerances (timing exact, pitch <15 cents avg, loudness <2 dB; LABEL_DS_GOLDEN) because the models'
RandomNormal ops can't be seeded. M6 accepted by the owner (6 Dec 2026, PR #24 merged).
M7 Plugin + macOS: plan and the owner's decisions in docs/plan-m7.md ("Decided"): the plugin has its
own Vocal Editor and comes first; macOS best effort (no Apple Developer Program; a Mac guide for the
owner's friend, an independent contributor); the AI assistant with MCP tools moved INTO version one,
after the plugin; test DAW REAPER (not installed: ask before installing). UI fixes merged 7 Dec
(PR #26: ruler range × + undo, tests/e2e/range-test.mjs; empty-track ghost clip,
tests/e2e/empty-track-test.mjs).
Plugin step 1 built 7 Dec 2026, waiting for the owner's review (branch pc/m7-plugin): "Label Vocal"
(engine/plugin) builds as VST3 and CLAP with -DLABEL_BUILD_PLUGIN=ON (off by default; only adds its
targets, nothing else rebuilds). Same vocal engine as a vocal track (TrackRenderer) without Tracktion;
sings a fixed test phrase on the host's beats (ppq + tempo); a bounce waits for phrases. Tests:
tests/unit/LabelVocalPluginTests.cpp (skip when the plugin isn't built). Rule learned: JUCE's VST3
hosting wraps a plugin's state in XML (VST3PluginState/IComponent, base64). Step 2 built 7 Dec (branch
pc/m7-plugin-state): notes/lyrics/curves/voice in the plugin's state, version 2 JSON shaped like a
project.json vocal clip (docs/plugin-state.md, vocal::Score in engine/vocal/core/VocalScore), MIDI
import with lyric events and a typed lyric line in the placeholder window. Both merged (#27, #28).
Step 3 built 7 Dec 2026, waiting for the owner's review (branch pc/m7-plugin-sync): Label Vocal plays
each block at the host's beat (loops wrap inside a block, jumps) and learns the host's tempo map as it
plays (vocal::TempoMap; saved as "tempo" in its state, still version 2); Label tells plugins it is
bouncing: helper protocol version 3 (setOffline; offline blocks wait up to 2 min) and CLAP's render
extension in engine/clap/ClapFormat. Rule learned: plugin formats give the tempo at each block only,
never the host's tempo map; a block that crosses a tempo change plays at the tempo it started with.
Step 4 built 7-8 Dec 2026, waiting for the owner's review (branch pc/m7-plugin-editor): the plugin's
window is Label's UI in a WebView2 (engine/plugin/LabelVocalEditor, UI zip built in), started in
"plugin" mode (ui/src/plugin/PluginApp: voice bar + PartEditor, the piano roll with an EditorHost
"plugin": host's tempo map, no clip end, no seek); engine/plugin/PluginBridge answers the Vocal
Editor's commands on the plugin's part (+ plugin.state, vocal.importMidi); the plugin's own undo
list (UndoHistory.h), auditions, host playhead, voice helper next to the plugin file, vocoders folder
setting, "window" size in its state. e2e: tests/e2e/plugin-editor-test.mjs (Label hosts Label Vocal;
the plugin page on LABEL_PLUGIN_CDP_PORT). Rules learned: setResizeLimits resizes the empty editor
first (read the saved size before it, save only resizes after construction); a range export needs no
clips. Merged (#30).
Step 5 built 7 Dec 2026, waiting for the owner's review (branch pc/m7-plugin-daw-test): the plugin's
done-when in REAPER (portable copy in %LOCALAPPDATA%\Label-dev\reaper, removed once accepted):
tests/e2e/reaper-test.mjs (reaper.mjs + reaper-driver.lua drive REAPER; audio-check.mjs checks each
note's pitch in the bounce), Teto and Adachi Rei DS, VST3 and CLAP: live, saved, reopened,
command-line bounce. Fixed on the way: a host quitting mid-DiffSinger-phrase froze ~24 s
(VoiceHost::shutdown first in ~VocalEngine); every phrase went to the helper at once, so replaced
phrases were still sung (VoiceHost::requestInTurn: one at a time, cancelled ones never sent).
Rules learned: REAPER with -cfgfile keeps every setting and cache in that file's folder; its
dialogs show buttons as panes (find them by name); YIN misreads real voices (use harmonic sum).
Next: the AI assistant (docs/plan-ai.md, decided 7 Dec: engine-side loop, Anthropic +
OpenAI-compatible, LabelMCP over stdio).
AI assistant (7 Dec 2026, progress in docs/plan-ai.md): steps 1-2 merged (#32: engine/ai/Tools,
Provider, Keys; Session beginTurn/endTurn = one undo step per AI request). Steps 3-4 = PR #33
(engine/ai/Agent + ui/src/assistant chat panel; LabelMCP + engine/ai/AgentPipe.h, off until the
user allows agents). Music harness part 1 = PR #34, stacked on #33 (engine/ai/Music, Harness:
song context with every request; edit_notes, transform_notes, analyze_clip, duplicate_bars;
prompt caching; tests/ai-evals). Rules learned: never type a key in an e2e test unless the form
shows the local stand-in's address (tests/e2e/mock-ai.mjs); keys live under <protocol>@<host:port>;
the shell's grid column must stay minmax(0, 1fr) (a wide transport bar pushed Save off-screen);
JUCE reads non-ASCII char* literals as Latin-1 (use fromUTF8 or ASCII); run-all ends a suite after
10 min (20 for ai-evals-test) so one stuck suite can't hang the run.
Harness part 2 (#36), Sonnet eval 42/42 (#37), tough cases (#38) merged 8 Dec. AI done-when MET
8 Dec (branch pc/ai-done-when, tests/ai-evals/done-when.mjs): the loop request built and undone in
one step from Label's chat (Sonnet) and from Claude Code through LabelMCP. Rule learned: real
agents pause tens of seconds between calls; an agent's undo step ends on two quiet minutes or the
user's own edit/undo, never on a short timer. Left in version one: a UX pass the owner picks from,
macOS (friend, best effort); then the repo goes public (owner may make it public before macOS, 8 Dec).
AnalysisCache crash fixed 8 Dec (branch pc/analysis-cache-crash): ~VocalEngine waited only 10 s for
renders, then freed the analysis cache under renders still analysing sounds (busy PC); now cancelled
renders stop between sounds and the engine waits for all of them. Found with tools/vocal-stress (an
AddressSanitizer build of the vocal engine alone; `teardown` closes a track mid-render). Rule learned:
never put a time limit on waiting for jobs that use what the waiter is about to free (JUCE also kills
a pool's threads by force after its own limits); make the jobs stop quickly instead.

Claude Duet (27 Nov 2026): a cloud agent works on small tasks from docs/duet-brief.md on
`duet/*` branches as draft PRs, never on main. It can't reach the PC, so its only builds are a
few manual Linux CI runs, and a PC session builds and tests each of its PRs before merging. Its
run log is docs/duet-log.md. Actions budget (owner, 27 Nov): CI allowed but sparing; stop all
runs once the account (all repos) reaches 50% of the month's minutes.

Decisions made in M1 (owner-approved):
- Small JUCE patch for drag-and-drop paths (patches/juce, documented there).
- Imported audio is copied into the song's audio/ folder by default.
