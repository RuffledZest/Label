# VocalStress

A small program that runs only Label's UTAU vocal engine (JUCE's core and audio modules, WORLD,
`engine/vocal`), built on its own with **AddressSanitizer**. Use it to look for memory bugs in vocal
rendering without building all of Label. With AddressSanitizer on, the first bad memory access
stops the program and prints where it happened, where the memory was freed and where it came from.

It found the 7 Dec 2026 crash in `AnalysisCache::get`: the vocal engine freed its analysis cache
while a render was still analysing sounds (see `~VocalEngine` in `engine/vocal/core/VocalRenderer.cpp`).

## Build (Windows)

```
cmake -S tools/vocal-stress -B build/vocal-stress -G "Visual Studio 17 2022" -DVOCAL_STRESS_ASAN=ON
cmake --build build/vocal-stress --config RelWithDebInfo --target VocalStress -- -m:1 -p:CL_MPCount=3
```

Copy `clang_rt.asan_dynamic-x86_64.dll` (in Visual Studio's `VC/Tools/MSVC/<version>/bin/Hostx64/x64`)
next to `VocalStress.exe`. JUCE's patches must already be applied: configure Label once first. A
first build takes about 3 minutes and under 3 GB of memory.

## Run

Get a song as MIDI with lyrics: `node tools/demos/make-plugin-midi.mjs <folder>`.

```
VocalStress <voicebank folder> <file.mid> [bpm] [ja|en] [threads] [rounds] [cache MB]
VocalStress teardown <voicebank folder> <file.mid> [bpm] [ja|en] [seconds] [rounds]
```

- The first form sings the song's phrases on many threads at once (by default twice as many as
  there are CPUs), round after round, all sharing one `AnalysisCache`. Each round starts with an
  empty cache, so analyses race each other. A small cache limit also tests eviction.
- `teardown` starts a vocal track's render cache (`TrackRenderer`) singing the song and closes it
  after `seconds`. Closing the last renderer also closes the shared `VocalEngine`: this is what
  happens when Label quits, a song closes or a Label Vocal plugin is removed mid-render. Try
  several timings, because analysis and synthesis are different stages of a render.

With AddressSanitizer on, renders are about 5 times slower (Teto's VCV Amazing Grace takes about
70 s per round on 16 threads). Exit code 0: no problem found. AddressSanitizer reports go to stderr.
