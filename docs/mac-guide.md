# Label on macOS: a guide for Mac contributors

For anyone with a Mac who wants to help, and for their Claude (or other coding agent).
Read it from top to bottom before building anything. Written 8 Dec 2026; section 5 updated
24 Dec 2026 with the Mac runs reported in issue #66.

## 1. How this works

- **Label** is a DAW where "Vocal" is a track type (UTAU and DiffSinger voices the user brings).
  The owner (RuffledZest) builds it on a Windows PC with Claude Code. Linux runs (tested in WSL and
  on a Linux Mint desktop). **macOS:** the first Mac build (8 Dec 2026, Apple Silicon, issue #42)
  compiled with no changes, and the unit tests are green since #43. Since 11 Dec 2026 a
  contributor has run the app on a Mac by hand (issue #66): section 5's items 2-5 work, and item 6
  but for one plugin window. It is the
  open part of milestone M7 (`docs/plan-m7.md`, Part B).
- **You are an independent contributor.** Nobody assigns you tasks or expects replies by a date.
  Explore, test, fix what you like. This guide lists what's useful, most useful first (section 5),
  so a session can be productive without asking anyone.
- **What the owner decided for macOS** (6-7 Dec 2026): best effort; **no Apple Developer Program**
  for now (unsigned builds; users allow Label by hand); Apple Silicon gets DiffSinger, **Intel Macs
  sing UTAU voices only** (Microsoft's ONNX Runtime package has no Intel Mac library); the plugin
  ("Label Vocal") should be AU on macOS as well as VST3 and CLAP.

## 2. Rules (from CLAUDE.md; these hold for everyone)

- **Never push to `main`.** Work on a branch named `mac/<topic>` and open a pull request to `main`.
  The owner reviews, builds it on Windows, and merges. Keep each PR to one topic.
- **Commit with your GitHub noreply address** (github.com/settings/emails). Run
  `git config core.hooksPath .githooks` once to enable the repo's commit checks. Older commits
  carry personal addresses; that history stays as it is (never rewrite or force-push it).
- **Keep Windows and Linux building.** Wrap Mac-only code in `#if JUCE_MAC` (C++) or `if(APPLE)`
  (CMake). Don't change shared behaviour to make the Mac work without saying so in the PR.
- **CI builds Windows, Linux and macOS** and runs the unit tests on every pull request (a draft
  builds on Linux only: mark it ready for review to run all three). Build and test on your Mac
  first; CI is the check that the other two still build.
- **Clean room:** never copy code or assets from Logic, Synthesizer V, VOCALOID, Piapro or any
  closed tool. Open-source code only with a compatible licence, credited in `THIRD_PARTY.md`.
  **Ask the owner (in the PR) before adding a dependency** that isn't MIT/BSD/Apache/GPL-compatible.
- **Never download or bundle voicebanks.** Label only loads voices the user points it to.
- **Audio thread:** no allocation, no locks, no file I/O, no UI calls.
- **Every fix lands with a test** where one can be written (`tests/unit`, doctest).
- **Don't edit** `docs/design-diffsinger.md`, `docs/duet-log.md` or branches named
  `claude/project-thread-*`/`duet/*`: they belong to "Claude Duet", a cloud agent the owner runs
  for small docs tasks.
- Plain English in PR descriptions; the owner knows TypeScript/React well, C++ less so. Explain
  C++ choices in plain terms.

## 3. Build

Needs: Xcode (or its Command Line Tools), CMake 3.25+, Ninja, Node.js LTS (24+), Git.

```bash
brew install cmake ninja node
git clone --recurse-submodules https://github.com/RuffledZest/Label.git
cd Label
cmake --preset ci-unix            # Ninja, Debug, into build/ci
cmake --build --preset ci-unix
ctest --test-dir build/ci --output-on-failure   # C++ unit tests
open build/ci/engine/LabelApp_artefacts/Debug/Label.app
```

- Configuring applies the small JUCE patches in `patches/juce` (see its README), fetches the LAME
  tarball (checked by SHA-256) and Microsoft's ONNX Runtime NuGet package (`cmake/onnxruntime`;
  only `osx-arm64` exists, so DiffSinger is Apple Silicon only).
- The build runs `npm install` and `vite build` and embeds the UI in the app.
- The plugin is off by default: add `-DLABEL_BUILD_PLUGIN=ON` when configuring.
- **It builds** (8 Dec 2026: macOS 27, Apple Silicon, Apple clang 21, CMake 4.5, presets
  `ci-unix`), and `ctest --preset ci-unix` is green since #43. New compile errors mean something
  landed since: fix them with `#if JUCE_MAC` where needed.
- **Unsigned app:** macOS may refuse to open it. Right-click → Open, or System Settings → Privacy &
  Security → Open Anyway; for a copied build, `xattr -dr com.apple.quarantine Label.app`.

## 4. Where things are

`CLAUDE.md` (root) is the project's running status and the rules learned so far: read its
"Current milestone" section. Then `docs/architecture.md` and `docs/plan-m7.md` Part B.

| Area | Code | What to know on a Mac |
| --- | --- | --- |
| App, window, WebView | `engine/app`, `engine/bridge` | JUCE 8's WebBrowserComponent (WKWebView on Mac); UI is React in `ui/` |
| Audio devices | `engine/daw/DawEngine`, `engine/daw/AudioDevices.h` | CoreAudio; on Windows Label follows the default output live and never leaves the user silent |
| Data folder | `engine/daw/AppFolders.h` | `~/Library/Application Support/Label` (untitled songs, recovery, crash notes) |
| Plugin hosting | `engine/isolation` (each plugin in a `LabelPluginHost` helper), `engine/clap` | Helpers must sit in `Label.app/Contents/Helpers` (CMake copies them there); Audio Units run in the helper too (#91) |
| Voice helper (DiffSinger) | `engine/voicehost` | `LabelVoiceHost` in `Contents/Helpers`; loads `libonnxruntime.dylib` |
| API keys (AI assistant) | `engine/ai/Keys.cpp` | macOS Keychain code exists, never run |
| The plugin "Label Vocal" | `engine/plugin`, `engine/CMakeLists.txt` | Builds `FORMATS VST3` + CLAP only today: AU needs adding |
| Crash notes | `engine/app/Main.cpp`, `engine/isolation/HostMain.cpp`, `engine/voicehost/HostMain.cpp` | `~/Library/Application Support/Label/Crashes` (Label and its helpers) |

## 5. What to do (most useful first)

Each item is a good PR on its own. Write what you tried and what you saw in the PR, failures too.

1. ~~**Build and unit tests green**~~ Done 8 Dec 2026 (#42, #43). Keep it green.
2. ~~**Launch and play**~~ Done 11 Dec 2026 (#66): the UI shows, an audio file plays through
   CoreAudio, Audio Settings lists the Mac's devices, and switching output keeps sound.
3. ~~**Songs**~~ Done 11 Dec 2026 (#66): save, close, reopen and Save As work; after `kill -9`,
   Label offers to restore. Edits made only in a plugin's own window are autosaved since #234
   (checked with an Audio Unit on 23 Dec).
4. ~~**Instruments and export**~~ Done 11 Dec 2026 (#66): an instrument track with a piano-roll
   clip plays; WAV, FLAC and MP3 export.
5. ~~**Recording**~~ Done (#90): Label declares the microphone (`NSMicrophoneUsageDescription`),
   so macOS asks the first time an input is armed, and a take records.
6. **Plugins:** done but for one window. Audio Units load in the helper like VST3 and CLAP (#91).
   Checked by hand (15 and 23 Dec, #66): the scan, an AU instrument and effect playing, an AU's
   own window, a killed helper (Label keeps playing, Reload brings it back), Run inside Label,
   paired gestures from an AU's window (#147) and no zombie helpers (#148). **Open:** Label
   Vocal's CLAP window comes up blank on the Mac, then asks for WebView2; fixes were found
   locally (#66) and are not merged yet.
7. **Vocals:** a vocal track with a UTAU voicebank you own (Shift-JIS `oto.ini`, so `iconv` is
   linked on Mac); on Apple Silicon, a DiffSinger voice. The Vocal Editor's pitch line and lanes.
8. **The plugin as AU:** add `AU` to the plugin's `FORMATS`, then try Label Vocal in Logic,
   GarageBand or REAPER for Mac: it sings, saves with the host's project, reopens, bounces.
   Started (#66): it builds as an Audio Unit and passes `auval` locally; not yet tried in a host
   or merged.
9. **The AI assistant:** the key goes into the Keychain and survives a relaunch (any provider,
   or a local model in Ollama or LM Studio; real API calls cost the key owner money).
10. **A DMG** (`hdiutil`), unsigned, with the helpers inside the app: plan-m7 step 8.
11. **End-to-end tests on Mac:** `tests/e2e` drives the app over WebView2's DevTools on Windows,
    and on Linux through a test hook (`LABEL_TEST_DRIVER`, `hook.mjs`) with X11 input by
    `xdotool`. A Mac input layer next to `linux-input.mjs` (and Mac paths in `platform.mjs`) would
    let the whole suite run on a Mac. Bigger job; only if you enjoy it.

Also seen on a Mac and still open (#66):
- **Sound stops for about 2 seconds:** the log shows `stopped playing for 1000 ms`, then Label
  reopens the device. On 15 Dec it happened twice while the Mac was awake; on 23 Dec, idle on
  headphones, three times as the lid closed and once after another app's audio ended. Label
  reopens the device on its own, so nothing more is planned for the lid-close case. If it happens
  at other times, the log lines around it and what else was playing help.

Fixed since the first runs: the window's page loading twice at start (#241), and the unit tests'
crash notes landing in the real `Crashes` folder (#149).

## 6. Lessons already learned (save yourself the time)

- Never call JUCE file methods on a `juce::File` shared across threads; use a private copy.
- JUCE reads non-ASCII `char*` literals as Latin-1: use `juce::String::fromUTF8` or ASCII.
- A plugin window needs its own native child window on Windows (`HWNDComponent`). On Mac a CLAP
  plugin's view went blank when its window was made resizable (JUCE makes a new native window);
  a host view of its own (`NSViewComponent`) fixed it locally (#66).
- Release a plugin before preparing it again; never reset counts shared with a helper.
- `juce::ChildProcess`'s destructor doesn't kill the process; a hung helper must end itself.
- On macOS a JUCE helper never sees its pipe close (the read end is opened read-write) and hears
  "connection lost" only on a message thread; `LabelVoiceHost` has none, so Label kills and
  collects it, and it watches its parent (#43). JUCE never `waitpid`s a finished child either:
  each helper sends Label its pid at start, and Label collects it once it ends (#66).
- Send one message at a time on a JUCE pipe: several threads' messages interleave on macOS (#43).
- On Linux, JUCE loaded GTK/WebKit by `-dev` library names and showed a white window on a clean
  machine (`patches/juce/0003`). The Mac equivalent: test a build on a Mac without Xcode installed
  before calling it done.
- More in `CLAUDE.md` ("Rules learned" throughout).

## 7. Reporting

- **A bug you won't fix:** a GitHub issue titled `macOS: <what happened>`, with the macOS version,
  the chip (Apple Silicon or Intel), the steps, and any crash note from the folders above.
- **A fix or feature:** a PR from `mac/<topic>` to `main`: what changed, how you tested it on the
  Mac, and anything you couldn't check. The owner builds it on Windows before merging.
