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
PRs, CI), how to build on a Mac, what is known not to work yet, and what is most useful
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

## Where things stand (8 Dec 2026)
Version one = milestones M0-M7. Built and accepted: DAW playback, MIDI + mixer + VST3/CLAP
hosting (each plugin in its own helper process), recording/takes/automation/export, UTAU singing
with a Vocal Editor (Japanese and English lyrics), DiffSinger voices (ONNX Runtime in a helper),
the "Label Vocal" plugin (VST3/CLAP, tested in REAPER), and the AI assistant (Label's chat panel +
LabelMCP for outside agents). Windows is the main platform; Linux runs (AppImage); macOS has never
run (best effort, independent contributors: docs/mac-guide.md).

Left in version one: the UX pass (all nine items, owner 8 Dec: docs/plan-m7.md "Decided"); macOS
(first Mac build 8 Dec: builds, unit tests green since #43; next: run it). After M7, in order
(owner, 8 Dec): Release 1.0, Vocal Pro, arranging/editing, mixer/sounds, AI next (plan-m7.md). The repo goes public as an early release before macOS is done
(owner, 8 Dec 2026); the owner picks when.

Plans and decisions per milestone: docs/plan-m5.md, plan-m6.md, plan-m7.md, plan-ai.md. The full
milestone log (what was built when, review fixes, every rule below in context): docs/history.md.
The owner's own checklist of things to try: docs/TESTING-NEXT.md.

## Building and testing (Windows)
- Build: `cmake --preset windows`, then `cmake --build --preset windows-debug -- -m:1 -p:CL_MPCount=3`.
  Never plain `-m`: it ran ~22 compilers at once and used ~12.8 GB of a 16 GB laptop. Outside CI the
  build refuses `-m` and caps each project at 3 compilers by itself (Directory.Build.props/.targets);
  don't set CMAKE_BUILD_PARALLEL_LEVEL on Windows (it adds -m to every build, configure's included).
- Unit tests: `ctest --preset windows` (or LabelTests.exe; doctest, ~215 cases, golden audio in
  tests/golden). End-to-end: `node tests/e2e/run-all.mjs` (drives the real app; closes Label and
  clears its recovery file, so never while someone is using Label; `--no-mic` skips the suites
  that open a microphone; `--only a,b` runs some suites).
- Before a PR: `node tools/verify.mjs` builds, then runs the type check, UI logic tests, unit tests and
  the e2e suites mapped to the changed files (`--dry-run` shows the plan, `--all` runs everything,
  `--e2e a,b` picks suites). It saves the suites' screenshots (`shot()` in cdp.mjs) for review. A new
  feature's suite gets a line in its map.
- Before calling a PR ready to merge: `node tools/check-merges.mjs` test-merges the open PRs into main
  together (each alone, every pair, all in order; in memory, nothing checked out). Branches made side
  by side add lines at the same places, so each merges alone and the second to land conflicts.
- e2e drives Label on port 9339 (LABEL_CDP_PORT), not 9222, which a browser may hold.
- CI (.github/workflows/ci.yml) builds Windows, Linux and macOS and runs the unit tests on every push
  to main and every PR (free once the repo is public; docs-only changes skip it). A draft PR builds on
  Linux only; marking it ready runs all three. Only main saves the compiler cache; PRs read it.
- Memory bugs in vocal rendering: tools/vocal-stress (the vocal engine alone, AddressSanitizer).
- What a big session costs: `node tools/perf/session-perf.mjs` (launches Label, Release build if
  built; a 200-track song, figures from `audio.stats` into build/windows/perf/). Not while someone
  is using Label: it refuses if Label is open.
- Linux: tools/wsl/linux-e2e.ps1 runs everything under WSL; AppImage via tools/package/linux-appimage.sh.
- Windows installer: `pwsh -File tools/package/windows-installer.ps1` (Release build + Inno Setup,
  per-user; checks every staged file and DLL). In PowerShell, quote MSBuild's `'-m:1'` and use
  `Get-ChildItem "dir\*" -Exclude` (without `\*`, -Exclude silently copies nothing).

## Rules and the checks that enforce them
A rule with a check can't be broken quietly; a new check must first fail on the real mistake it
guards against, on every OS it runs on. Rules marked "prose" have no check yet: add one when it
fits (a type, a lint, a test, a script) and move the rule here.

| Rule | Enforced by |
| --- | --- |
| Engine .cpp files are listed once for the app and the tests | `engine/EngineSources.cmake` (one list) |
| Never build with MSBuild's `-m` on the laptop | `Directory.Build.props/.targets` refuse it |
| Every project.json format change ships a migration | `format::migrate` fails short of `currentVersion`; tests/unit/ProjectFormatTests |
| Commits, trailers and PRs use the noreply address | `.githooks` (core.hooksPath), `tools/check-emails.sh` |
| A PR called ready to merge also merges with the other open PRs | `tools/check-merges.mjs` (run before saying so) |
| The shortcut sheet lists every key App.tsx handles | `tests/ui/shortcuts.test.ts` |
| A concise `useEffect` only sets state, subscribes or returns a cleanup | `tests/ui/effects.test.ts` (#114) |
| Every C++ test file is compiled into LabelTests | `tests/ui/unitTestList.test.ts` |
| Label sends nothing by itself: a new network call is added on purpose, and to PRIVACY.md | `tests/ui/privacy.test.ts`; the built app is watched by `tools/package/connections.ps1` (Release workflow) |
| Vocal renders don't change silently | golden audio in tests/golden (unit tests) |
| Dependency patches still apply | the root CMakeLists stops naming the patch |
| A dependency patch leaves the lines of earlier patches alone (else a second configure fails) | CI configures twice |
| The unit-test engine behaves as the app's | shared functions (`Exporter::sendsWhileMuted`, `instruments::newClipCreated`); otherwise prose |
| Audio thread: no allocation, locks, file I/O or UI calls | prose |
| A feature's e2e suite is mapped in tools/verify.mjs | prose (verify falls back to smoke suites) |

## Rules learned (details and dates in docs/history.md)
Threads and JUCE
- Never call JUCE file methods on a juce::File (or its String) shared across threads: Windows text
  conversion writes into the shared string and corrupts the heap. Use a private copy (privateCopy in
  engine/vocal/utau/Synthesizer.cpp).
- Never put a time limit on waiting for jobs that use what the waiter is about to free; make the jobs
  stop quickly instead. JUCE kills a ThreadPool's threads by force after its own time limits.
- Waiting on work that can be slow but not stuck (a bounce waiting for renders): time out on lack
  of progress, not total time (TrackRenderer::waitWhileRendering). A busy PC is slow, not stuck.
- On macOS/Linux a JUCE child-process helper never sees its pipe close (read end opened O_RDWR) and
  gets "connection lost" only on a message thread: one without a message loop must be killed and
  collected (waitpid) by Label and watch its parent (voicehost). JUCE never collects an ended child:
  each helper sends its pid, and Label collects it (HelperPid; else zombies until Label quits).
  Send one message at a time on every JUCE pipe (writeData takes only a read lock; pipe writes
  interleave).
- JUCE reads non-ASCII char* literals as Latin-1: use juce::String::fromUTF8 or ASCII.
- juce::ChildProcess's destructor doesn't kill the process: a helper hung on its message thread must
  end itself (HostMain's handleConnectionLost).
- A plugin window on Windows needs its own native child window (juce::HWNDComponent), or it is
  painted over.
- JUCE's VST3 hosting wraps a plugin's state in XML (VST3PluginState/IComponent, base64).
- setResizeLimits resizes the empty editor first: read the saved size before it, save only resizes
  after construction.

Tracktion Engine
- Tracktion writes curve-driven values back into plugin state during playback: save the user's value
  (automation::stableStateOf). A plugin's state property for a parameter can't be guessed from its
  id or value (automation::propertyOf).
- Tracktion clears a parameter's recording flag before it writes a latch pass (wait for the record
  manager), and stops the transport when the device restarts, up to ~1.5 s later.
- Its take/comp classes need its project database (not usable here); it refuses to loop and punch at
  once and lists a loop recording's first file twice.
- It caches an audio file's contents by its full path: new audio written where a file it read was
  plays the old audio (tests' TempFolder never reuses a name within a run).
- With a plugin that reports latency, its renders wrote the first block from the wrong place
  (a late start, then a click; patch 0004, upstream too as of Dec 2026).
- Its relative paths for recorded files are one folder off (Project's filePathResolver handles both).
  With no input open it still lists placeholder inputs that record silence (recording::hasOpenInput).
- It keeps a file it played mapped for up to ~4 s. Windows 11 deletes such a file at once; Windows 10 and
  Server 2022 refuse the delete (but allow a rename): retry the delete itself, and test it on both.
- Never let JUCE read a crash-cut WAV before recording::repairWav (its reader can crash on it).
- Muted tracks feed no buses in Label except in stem renders (Exporter::sendsWhileMuted). The
  unit-test engine must mirror the app's EngineBehaviour, or tests miss what users hit.

Plugins and helper processes
- Release a plugin before preparing it again (else it keeps old-size buffers and overruns them);
  never reset counts shared with the helper; destroy dead helpers off the message thread; Tracktion
  rewrites an in-process plugin's identifier and path.
- A crashing debug helper takes ~5 s to die (symbol loading): don't use short timeouts to tell a
  crash from a hang.
- Plugin formats give the tempo at each block only, never the host's tempo map; a block that crosses
  a tempo change plays at the tempo it started with.
- REAPER with -cfgfile keeps every setting and cache in that file's folder; its dialogs show buttons
  as panes (find them by name).

Voices
- A VCV oto's consonant area runs into the sung vowel, and its overlap ends before the lead-in vowel
  does: don't trust either as a phonetic boundary (SoundAnalysis::leadInEndMs measures it).
- YIN misreads real voices: use a harmonic sum to check sung pitch.

Build
- A library linked into LabelTests/LabelApp must not pass compile definitions or include folders
  PUBLIC, or every file of those targets recompiles, JUCE and Tracktion included.
- Engine .cpp files the unit tests compile too go in engine/EngineSources.cmake (one list for both
  targets); only app-only files (window, bridge, session) go in engine/CMakeLists.txt.
- A target's POST_BUILD copy doesn't run when only a dependency changed: use a copy target.
- In a memory-capped WSL VM, export CMAKE_BUILD_PARALLEL_LEVEL=1 before configuring.
- Test an AppImage on a Linux without -dev packages before it leaves (WSL distro LabelClean).

UI and tests
- Menus are portals (a list inside the mixer or track headers got clipped). The shell's grid column
  must stay minmax(0, 1fr) (a wide transport bar pushed Save off-screen).
- e2e tests that touch audio settings must put back exactly what they found (they are the user's
  real settings). Never type a key in an e2e test unless the form shows the local stand-in's
  address (tests/e2e/mock-ai.mjs). run-all ends a suite after 10 min (20 for ai-evals-test).
- JUCE drops a native function's reply while the WebView is hidden, and Label hides it until
  ui.ready: tests wait for an answered command before starting (cdp.mjs), or a slow start hangs them.
- Real AI agents pause tens of seconds between calls: an agent's undo step ends on two quiet minutes
  or the user's own edit/undo, never on a short timer.

## Process
- Work on a branch and open a PR; the owner merges. Never push to main.
- Commits use a GitHub noreply address; `.githooks` (core.hooksPath) checks author, committer and
  trailers. `sh tools/check-emails.sh` checks a branch before its PR. In a fresh clone or worktree,
  set the repo's `user.email` to the noreply address and `core.hooksPath` before the first commit.
  No personal address in commits, trailers, PR text or files.
- Older commits carry personal addresses. That history stays as it is (owner's decision, final):
  never rewrite or force-push main, never run filter-repo/filter-branch on it, and don't raise it
  again.
- Claude Duet (since 27 Nov 2026): a cloud agent works on small tasks from docs/duet-brief.md on
  `duet/*` branches as draft PRs, never on main. It can't build on Windows, so a PC session builds
  and tests each of its PRs before merging. Its run log is docs/duet-log.md.
- Decisions from M1 (owner-approved): a small JUCE patch for drag-and-drop paths (patches/juce);
  imported audio is copied into the song's audio/ folder by default.
