# Architecture

How Label is built, in what order, and why.

## Overview

The React UI only sends messages; all audio work happens in C++. Vocal tracks are rendered ahead of time into a cache, so playback never waits on synthesis.

```
┌──────────────────────────────────────────────────────────────┐
│ UI — React + TypeScript (Vite) inside a JUCE 8 WebView       │
│ Arrange view · Vocal Editor · Mixer · start screen           │
└──────────────────────────────┬───────────────────────────────┘
                               │ typed messages (commands in, state diffs + meters out)
┌──────────────────────────────▼───────────────────────────────┐
│ Native engine — C++20 on JUCE 8                              │
│                                                              │
│  Bridge — routes UI commands, sends state and meters back    │
│      │                              │                        │
│      ▼                              ▼                        │
│  DAW core (Tracktion Engine)     Vocal engine                │
│  tracks, clips, tempo, editing   notes, lyrics, curves       │
│  mixer, automation, recording    ├─ UTAU: oto.ini, phonemizer│
│  offline render, export          │   WORLD resampler, wavtool│
│      ▲      │                    └─ DiffSinger: ONNX Runtime,│
│      │      ▼                        NSF-HiFiGAN vocoder     │
│      │   Plugin host (VST3, CLAP, AU)        │ renders       │
│      │                                       ▼               │
│      └──── vocal audio ─────────── Render cache (worker      │
│                                    threads write it)         │
│      │                                                       │
│      ▼ master out                                            │
│  Audio I/O — WASAPI first, then ASIO, CoreAudio, JACK/ALSA   │
└──────────────────────────────────────────────────────────────┘
```

## Tech stack and licences (decided)

Label builds its DAW on Tracktion Engine rather than writing a sequencer from scratch, and the whole app is released under AGPLv3, which every component below allows.

Tracktion Engine is the open engine behind the Waveform DAW, shipped as a JUCE module. It already provides tempo/key/signature curves, audio editing with time-stretch and pitch-shift, MIDI with quantize, groove and MPE, plugin hosting for all major formats, automation curves, recording with punch/overdub/loop and comping, and arrangement rendering. That covers most of the v1 and Pro DAW core.

| Component | Role | Licence |
| --- | --- | --- |
| [JUCE 8](https://github.com/juce-framework/JUCE) | App framework, audio drivers, WebView UI, plugin formats | AGPLv3 or commercial |
| [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) | DAW data model, playback graph, editing, recording, rendering | GPLv3 or commercial |
| [VST3 SDK 3.8](https://forums.steinberg.net/t/vst-3-sdk-license/201637) | Hosting VST3 plugins, shipping our vocal plugin | MIT (since Oct 2025) |
| ASIO SDK | Low-latency audio on Windows | GPLv3 or proprietary |
| [CLAP](https://github.com/free-audio/clap) | Second plugin format | MIT |
| [WORLD](https://github.com/mmorise/World) | Vocoder for the UTAU resampler | Modified BSD |
| ONNX Runtime | DiffSinger inference | MIT |
| [DiffSinger (OpenVPI)](https://github.com/hrukalive/DiffSinger) | Model format reference | Apache 2.0 |
| React + TypeScript + Vite | UI inside the JUCE WebView | MIT; our code AGPLv3 |

Build tooling: CMake, C++20 (Tracktion Engine requires it), MSVC on Windows first, then Clang on macOS and GCC on Linux; Vite for the UI. In development the WebView can load the Vite dev server for hot reload; release builds embed the built UI files.

## Repo layout

One monorepo: C++ engine and voice code in `engine/`, React UI in `ui/`, linked by a typed message bridge.

```
/
├── CLAUDE.md
├── CMakeLists.txt
├── THIRD_PARTY.md
├── external/            # git submodules: JUCE, tracktion_engine, World, clap
├── engine/
│   ├── app/             # JUCE app entry, window, WebView host
│   ├── bridge/          # JS <-> C++ messages (commands, state diffs, meters)
│   ├── daw/             # wraps Tracktion Engine: tracks, clips, mixer, export
│   ├── vocal/
│   │   ├── core/        # VocalTrack, notes, lyrics, curves, render cache
│   │   ├── utau/        # voicebank loader, oto.ini parser, phonemizers, WORLD resampler, wavtool
│   │   └── diffsinger/  # ONNX Runtime models, vocoder, phonemizer
│   ├── dsp/             # built-in effects and instruments
│   └── plugin/          # vocal engine as VST3/CLAP plugin
├── ui/                  # React + TypeScript + Vite
│   ├── src/arrange/     # timeline, tracks, clips
│   ├── src/vocal/       # Vocal Editor: lyrics, sounds, pitch curves, voices
│   ├── src/mixer/
│   └── src/bridge/      # typed client for engine messages
├── tests/               # C++ unit tests + golden-audio render tests
└── docs/
```

## Project format

A folder bundle `MySong.label/` holding:

- `project.json` — tracks, clips, notes, lyrics, curves, mixer; human-readable and diff-friendly; carries a format version so later releases can migrate old projects.
- `audio/` — recorded and imported files.
- `kept/` — the sound of tracks with third-party plugins, played where one is missing (`engine/daw/KeptSound`);
  safe to delete, made again where the plugins are. Tracks with heavy plugins play it too, until they are touched.
- `cache/` — waveforms and other derived data; safe to delete, rebuilt on demand. (Sung DiffSinger phrases are
  kept in Label's own data folder, shared by all songs: `engine/daw/SungPhrases`.)
- Autosave writes to a separate recovery file on a timer and after edits; on launch after a crash, Label offers to restore it.

## Threading rule

The audio thread never allocates, locks, does file I/O or touches the UI. Vocal rendering runs on worker threads; the audio thread only plays cached buffers.

## Milestones

Each milestone ends with something you can open and use; no dates until M0 shows the real pace.

1. **M0 Skeleton** — CMake builds on Windows; JUCE window hosts the React UI in a WebView; UI sends a command and receives a reply.
   - Done when: a button in React plays a test tone through WASAPI and a level meter in React moves.
2. **M1 DAW playback** — Tracktion Engine wired in; tracks, audio clips, transport, tempo, save/load `project.json`, autosave + crash recovery.
   - Done when: drag two WAV files in, arrange them, save, reopen, play back identically; kill the app mid-edit and recover the work.
3. **M2 MIDI and mixer** — piano roll, built-in synth, VST3 hosting, channel strips, sends, built-in EQ/compressor/reverb, WAV/FLAC export.
   - Done when: a beat with drums, bass and a VST3 synth exports as a 24-bit WAV.
4. **M3 First singing** — Vocal track type, UTAU voicebank loader, oto.ini parser, Japanese CV phonemizer, WORLD resampler, wavtool, render cache.
   - Done when: Kasane Teto sings a typed lyric line in time with the M2 beat.
5. **M4 Vocal Editor** — full-screen editor: lyrics panel, paste-lyrics-to-notes, phoneme display, auto-pitch strength, pitch curve drawing, vibrato, volume/gender/tension/breathiness curves, continuous audition.
   - Done when: a whole verse can be tuned to sound natural without leaving the editor.
6. **M5 Pro DAW** — recording + comping, automation modes, stem export, CLAP, ASIO, plugin crash isolation, Linux build with CI (macOS moved to M7, owner 5 Dec 2026). Closed 6 Dec 2026.
7. **M6 DiffSinger** — ONNX Runtime (our own build, no telemetry), DiffSinger voicebank loading, rendering in a helper process; CPU first, GPU later without DirectML (owner, 2 Dec 2026). Plan: docs/plan-m6.md. Built 6 Dec 2026 (ONNX Runtime: Microsoft's official build for now, the source being off GitHub; see the plan).
   - Done when: Adachi Rei DS sings the same project as M3.
8. **M7 Plugin** — vocal engine as a VST3/CLAP plugin for other DAWs. Also macOS: CoreAudio, signing, DMG (moved from M5).
