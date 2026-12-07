# Label

An open-source DAW where **Vocal** is a track type: write, sing (UTAU and DiffSinger voicebanks you bring yourself), mix and export full songs in one app.

Status: **M1 DAW playback** done; **M2** (MIDI, piano roll, mixer) next. Audio tracks and clips on a timeline, transport and tempo, save/open `.label` songs, autosave with crash recovery. See [docs/architecture.md](docs/architecture.md) for the roadmap.

## Using it

- **Get audio in:** drag WAV/AIFF/FLAC files from Explorer onto a track, or below the tracks for new tracks; or **Import** (Ctrl+I). Imported files are copied into the song's `audio/` folder.
- **Arrange:** drag clips (snaps to the grid; hold **Alt** to move freely), drag between tracks, drag a clip's edge to trim.
- **Songs** are folders named `Something.label` containing `project.json`, `audio/` and `cache/`. A new song is untitled until you save it.
- **Crash recovery:** unsaved changes are kept a moment after every edit; if Label closes unexpectedly, it offers to restore them on the next launch.
- **Audio output** follows the Windows default output device, live, unless you choose one in **File → Audio Settings** (Ctrl+,): driver (shared / low latency / exclusive), device, sample rate, buffer size.
- **Copy and paste:** Ctrl+X / C / V (pastes at the playhead), Ctrl+D duplicates. **Open a song:** File → Open Song, or drag its `.label` folder onto the window.

| Shortcut | Action |
| --- | --- |
| Space | Play / stop |
| Home or Enter | Go to start |
| S | Split the selected clip at the playhead |
| Delete | Delete the selected clip |
| Ctrl+Z / Ctrl+Shift+Z | Undo / redo |
| Ctrl+S / Ctrl+Shift+S | Save / Save As |
| Ctrl+N / Ctrl+O / Ctrl+I | New / Open / Import |
| Ctrl+scroll | Zoom the timeline around the pointer |
| Double-click a track name | Rename |

## Build (Windows)

On a Mac: see [docs/mac-guide.md](docs/mac-guide.md) (macOS doesn't run yet; the guide says where it stands).

Needs: Visual Studio 2022 Build Tools (C++ workload), CMake 3.25+, Git, Node.js LTS, and the WebView2 SDK NuGet package (the CMake configure step prints the one-line install command if it is missing).

```powershell
git clone --recurse-submodules https://github.com/RuffledZest/Label.git
cd Label
cmake --preset windows
cmake --build --preset windows-debug
build\windows\engine\LabelApp_artefacts\Debug\Label.exe
```

The build runs `npm install` and `vite build` for you and embeds the UI in the executable. Configuring also applies the small JUCE patch in `patches/` (see [patches/README.md](patches/README.md)).

### Working on the UI with hot reload

```powershell
cd ui; npm run dev          # terminal 1: Vite on http://localhost:5173
cmake --preset windows-dev  # terminal 2, once
cmake --build --preset windows-dev
build\windows-dev\engine\LabelApp_artefacts\Debug\Label.exe
```

The dev build loads the Vite server, so UI edits show up instantly inside the real app.

### Tests

```powershell
ctest --preset windows            # C++ unit tests (built with the app)
node tests/e2e/run-all.mjs        # end-to-end: drives the real app
```

- **Unit tests** (`tests/unit`, doctest): the project.json format and migrations, saving, Save As, import, crash-recovery files, waveform peaks, and a render test that requires a song to sound bit-identical after save and reopen. They use their own data folders (`LabelTests`), never your songs or settings.
- **End-to-end tests** (`tests/e2e`, see its README): real mouse, keyboard and file drops against the running app. They close Label and clear its recovery file, so save first.
- **CI** (GitHub Actions): every push to main builds Windows + Linux and runs the unit tests; macOS runs weekly and on demand (the repo is private, where macOS minutes are expensive).

## Layout

| Path | What |
| --- | --- |
| `product.json` | App name and identifiers, the only place they are defined |
| `engine/app/` | Window, WebView host, startup and quit |
| `engine/bridge/` | Messages between the UI and the engine; serves the embedded UI |
| `engine/daw/` | Tracktion wrapper: `Session` (commands), `Project` (`.label` bundles), `ProjectFormat` (`project.json` schema + migrations), `Recovery`, `PeakCache` |
| `ui/` | React + TypeScript + Vite; `src/bridge/protocol.ts` is the message contract |
| `external/` | JUCE and Tracktion Engine (git submodules) |
| `patches/` | Small fixes applied to submodules at configure time |
| `tests/unit/` | C++ unit tests |
| `tests/e2e/` | End-to-end tests |
| `docs/` | Planning context, feature spec, architecture |

## Licence

AGPLv3. See [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md).
