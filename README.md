# Label

An open-source DAW where **Vocal** is a track type: write, sing (UTAU and DiffSinger voicebanks you bring yourself), mix and export full songs in one app.

Status: **M0 Skeleton**. A native JUCE window hosts the React UI in a WebView; a button plays a test tone through WASAPI and a level meter shows the output. See [docs/architecture.md](docs/architecture.md) for the roadmap.

## Build (Windows)

Needs: Visual Studio 2022 Build Tools (C++ workload), CMake 3.25+, Git, Node.js LTS, and the WebView2 SDK NuGet package (the CMake configure step prints the one-line install command if it is missing).

```powershell
git clone --recurse-submodules https://github.com/RuffledZest/Label.git
cd Label
cmake --preset windows
cmake --build --preset windows-debug
build\windows\engine\LabelApp_artefacts\Debug\Label.exe
```

The build runs `npm install` and `vite build` for you and embeds the UI in the executable.

### Working on the UI with hot reload

```powershell
cd ui; npm run dev          # terminal 1: Vite on http://localhost:5173
cmake --preset windows-dev  # terminal 2, once
cmake --build --preset windows-dev
build\windows-dev\engine\LabelApp_artefacts\Debug\Label.exe
```

The dev build loads the Vite server, so UI edits show up instantly inside the real app.

## Layout

| Path | What |
| --- | --- |
| `product.json` | App name and identifiers, the only place they are defined |
| `engine/` | C++20 native engine (`app/` window, `bridge/` UI messages, `dsp/` audio) |
| `ui/` | React + TypeScript + Vite; `src/bridge/protocol.ts` is the message contract |
| `external/` | JUCE and Tracktion Engine (git submodules) |
| `docs/` | Planning context, feature spec, architecture |

## Licence

AGPLv3. See [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md).
