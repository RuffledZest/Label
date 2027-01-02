# Label

An open-source DAW where **Vocal** is a track type. Write, sing, mix and export whole songs in one
app. Vocal tracks sing with UTAU voicebanks and DiffSinger voices that you bring yourself.

![A song in Label: tracks with drums, bass, keys, strings, a sung vocal and a recording on the timeline](docs/images/arrange.png)

> **Early release (0.9).** Label is under active development. Windows is the main platform, Linux
> runs, and macOS builds but is untried (help welcome: [docs/mac-guide.md](docs/mac-guide.md)).
> Expect rough edges, and keep backups of songs you care about.

## What it does

- **A full DAW:** audio, instrument and vocal tracks on a timeline; MIDI clips and a piano roll;
  a mixer with built-in effects, buses and sends; automation lanes (read, touch, latch, write);
  recording with loop and punch, take folders and comping; tempo, time signature, loop and metronome.
- **Sounds to start with:** a synth with presets, a drum sampler with kits and your own sounds on its
  pads, a sampler that plays any recording across the keyboard, and drum loops made for Label.
- **Plugins:** VST3 and CLAP. Each plugin runs in its own helper process, so a crashing plugin
  can't take your song down (Reload brings it back).
- **Singing:** a vocal track's piano roll is the **Vocal Editor**. Type lyrics (Japanese kana or
  romaji, or English words), then shape the result with a pitch pen, vibrato and glides, and
  Volume, Gender, Tension and Breath lanes. You hear notes sung while you drag them.
  - **UTAU voicebanks** (CV and VCV, `oto.ini`, `prefix.map`) are sung by Label's own renderer,
    built on the [WORLD](https://github.com/mmorise/World) vocoder.
  - **DiffSinger voices** run through ONNX Runtime in a separate helper process (draft quality
    while editing, full quality on export).
  - English lyrics use the CMU Pronouncing Dictionary and are sung with the voicebank's Japanese
    sounds. Native English needs an English DiffSinger voice.
- **Label Vocal**, the same vocal engine as a **VST3/CLAP plugin**, with its own Vocal Editor, for
  other DAWs. It is tested in REAPER.
- **Export** to WAV, FLAC or MP3: a range or the whole song, stems, loudness targets and a loudness
  report.
- **No lost work:** autosave and crash recovery (also for a recording cut off by a crash), and
  earlier versions of each song to go back to.
- **Help inside the app:** the user guide (Help menu, also in [docs/guide](docs/guide/README.md)), a
  search for any command (Ctrl+Shift+P), and the whole window in English or Japanese.
- **AI assistant (optional, bring your own key):** a chat panel that edits the song for you (as one
  undo step), and **LabelMCP** so outside agents such as Claude Code can work on an open song. It is
  off until you add a key or allow agents.

| The Vocal Editor | The mixer |
| --- | --- |
| ![The Vocal Editor: sung notes with their lyrics and pitch line](docs/images/vocal-editor.png) | ![The mixer: a strip for each track with its effects, sends, meters and fader](docs/images/mixer.png) |

**Voices:** Label never bundles or downloads voices. Get them from their creators and check each
voice's terms: some don't allow AI use, modification or commercial use.

## Install

Each release on the [Releases page](https://github.com/RuffledZest/Label/releases) has:

- **Windows** (10 or 11, 64-bit): `Label-<version>-Windows-Setup.exe`. It installs for you only
  (no admin), and can add the Label Vocal plugin for other DAWs. Label isn't code-signed yet, so the
  first time Windows says "Windows protected your PC": click **More info**, then **Run anyway**.
  Check the download against its `.sha256` file if you like.
- **Linux**: an AppImage (Ubuntu 24.04 or newer, with WebKitGTK 4.1 installed).

What Label keeps and sends: [PRIVACY.md](PRIVACY.md) (short version: Label itself sends nothing).
What changed: [CHANGELOG.md](CHANGELOG.md).

Questions, ideas and problems: Label's [Discord server](https://discord.gg/rwzRemBWDt), or an
[issue](https://github.com/RuffledZest/Label/issues).

## Build

Needs: Git, CMake 3.25+, Node.js LTS (24+), and a C++20 compiler.

### Windows

Install Visual Studio 2022 Build Tools (C++ workload) and the WebView2 SDK NuGet package. If the
package is missing, configuring prints the one-line install command.

```powershell
git clone --recurse-submodules https://github.com/RuffledZest/Label.git
cd Label
cmake --preset windows
cmake --build --preset windows-debug -- -m:1 -p:CL_MPCount=3
build\windows\engine\LabelApp_artefacts\Debug\Label.exe
```

The `-m:1 -p:CL_MPCount=3` part limits parallel compiling. Without it, the first build can use
more than 12 GB of memory.

### Linux

Ubuntu 24.04 or newer (WebKitGTK 4.1, GTK 3, ALSA):

```bash
sudo apt-get install ninja-build libasound2-dev libjack-jackd2-dev libfreetype-dev libfontconfig1-dev \
  libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev \
  libxrender-dev libgtk-3-dev libwebkit2gtk-4.1-dev
cmake --preset ci-unix
cmake --build --preset ci-unix
build/ci/engine/LabelApp_artefacts/Debug/Label
```

For an AppImage, build the `linux-release` preset and run `tools/package/linux-appimage.sh`.
For the Windows installer: `pwsh -File tools/package/windows-installer.ps1` (Release build, then
Inno Setup; see the script's header).

### macOS

It builds and its unit tests pass (Apple Silicon, `cmake --preset ci-unix`), but the app hasn't
been tried on a Mac yet. See [docs/mac-guide.md](docs/mac-guide.md) for how to build it and what to try.

### What configuring does

- It applies small patches to JUCE and Tracktion Engine (`patches/`, each one says why).
- It fetches a few pinned dependencies, each checked by SHA-256: LAME (MP3), the ONNX Runtime
  NuGet package (DiffSinger) and rapidyaml.
- The build runs `npm install` and `vite build` and embeds the UI in the app.
- The Label Vocal plugin is off by default. Add `-DLABEL_BUILD_PLUGIN=ON` when configuring to
  build it.

## Tests

```powershell
ctest --preset windows                 # C++ unit tests (doctest), golden audio included
node tests/e2e/run-all.mjs --no-mic    # end-to-end: drives the real app
node --test "tests/ui/*.test.ts"       # UI logic
```

The end-to-end tests close Label and clear its recovery file, so save your work first. The unit
tests use their own data folders, never your songs or settings.

## How it's built

C++20 with [JUCE 8](https://juce.com) and [Tracktion Engine](https://github.com/Tracktion/tracktion_engine)
as the DAW core. The UI is React + TypeScript + Vite, shown in a WebView, and talks to the engine
over a typed message bridge. [docs/architecture.md](docs/architecture.md) has the overview, and
[docs/history.md](docs/history.md) has the milestone-by-milestone log.

| Path | What |
| --- | --- |
| `product.json` | App name and identifiers, the only place they are defined |
| `engine/app`, `engine/bridge` | Window, WebView host, the UI ↔ engine messages |
| `engine/daw` | Session (every UI command), project format and migrations, recovery, recording, takes, automation, export |
| `engine/vocal` | UTAU (voicebanks, phonemizer, WORLD renderer), DiffSinger inputs, English, the render cache |
| `engine/isolation`, `engine/clap` | Plugin helper processes, CLAP hosting |
| `engine/voicehost` | The DiffSinger helper (ONNX Runtime) |
| `engine/plugin` | Label Vocal (VST3/CLAP) |
| `engine/ai`, `engine/mcp` | The AI assistant and LabelMCP |
| `ui/` | React UI; `src/bridge/protocol.ts` is the message contract |
| `tests/` | Unit, UI, end-to-end and AI-eval tests |
| `tools/` | Demo songs, this page's pictures, packaging, WSL runner, vocal-stress (AddressSanitizer) |
| `docs/` | The user guide, planning, decisions, plans per milestone, the Mac guide |

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Mac users: [docs/mac-guide.md](docs/mac-guide.md) is the
best place to start.

## Your music is yours

Release and sell what you make with Label, its built-in sounds included, with no payment and no credit. The demo
song is free to use too (CC0). Voices, plugins and samples you add have their own terms, and what you make and
publish is your own responsibility. More in [the guide](docs/guide/your-music.md).

## Licence

Label itself: AGPLv3. See [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md) for every dependency and its
licence.
