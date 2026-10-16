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

M1 DAW playback: built, waiting for the owner's review. Tracktion Engine
owns audio (follows the Windows default output live); Session handles every
UI command; project.json (engine/daw/ProjectFormat.h) is the versioned save
format; autosave + crash recovery via engine/daw/Recovery.h; arrange view in
ui/src/arrange. Drag-and-drop file paths need patches/juce (applied at
configure). End-to-end tests: node tests/e2e/run-all.mjs (45 checks).

Known gaps to pick up: device settings panel (choose a specific output,
buffer size), C++ unit tests + CI (planned once M1 is accepted), import copies
files on the message thread (fine for typical files; move to a worker for
very large imports).

Decisions made in M1 (owner-approved):
- Small JUCE patch for drag-and-drop paths (patches/juce, documented there).
- Imported audio is copied into the song's audio/ folder by default.
