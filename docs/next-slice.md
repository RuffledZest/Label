# Next slices for Claude Duet

Written by the PC session, 4 Dec 2026 (updated 6 Dec). A morning run reads only this file
(`git show origin/pc/duet-next-slice:docs/next-slice.md`), does the first task not yet named
"done" in a commit message on PR #9's branch (`claude/project-thread-x7yehq`), and puts
"next-slice task N done" in that commit's message. No ready task left: stop, no commit.

## Ready tasks, in order

1. **(done 5 Dec) `docs/design-diffsinger.md`: start section 5.** Add `## 5. How it fits Label's render cache`
   (with its `---` separator) between the end of section 4 and `## 6.`, and under it
   `### What the render cache does today`, in plain terms. Facts (from `engine/vocal/core`):
   - One `TrackRenderer` per vocal track; one shared `VocalEngine` per app holds a worker thread
     pool, a one-thread audition pool, the voice analysis cache and the loaded voicebanks.
   - The message thread hands it the track's notes (`setScore`). `splitPhrases` cuts them into
     phrases at a rest (lyric "R" or empty) or a gap over 20 ms; each phrase renders once on a
     worker thread, cached by a key of everything that changes its sound, with times relative to
     the phrase's first note: editing one phrase re-renders only it, moving it re-renders nothing.
   - The audio thread only reads finished phrase audio (an immutable list swapped by pointer);
     a phrase not rendered yet is silent until it is.
   - A phrase result also carries its phonemes, base and sung pitch and waveform peaks, which the
     Vocal Editor draws (`getView`).
   Done when: the section sits between 4 and 6, says only the above, and the status table's
   row 5 reads "Started <date>: the cache today".
2. **Same file, section 5: `### What is tied to UTAU today`.** Facts:
   - `setScore` takes a `std::shared_ptr<const Voicebank>`, the UTAU voicebank type
     (`engine/vocal/utau`); `VocalEngine::getVoicebank` loads a folder and reloads it when its
     `oto.ini` changes.
   - Each phrase job calls `renderPhrase` from `engine/vocal/utau/Synthesizer.h` (the WORLD-based
     resampler) with the bank, the phrase, the track's curves and the analysis cache.
   - The cache key starts with the voicebank's folder path.
   Write these as facts only. Done when: the subsection lists them and ends with one line saying
   how Label should split this for DiffSinger is a question for the owner (add that line to the
   list under "Still to put to the owner").
3. **`docs/duet-brief.md` §3, "Where the project stands".** Replace the stale lines. Facts:
   - Merged since 27 Nov: PR #6 (30 Nov, first run on Linux and three fixes), PR #7 (1 Dec, CLAP
     plugin windows on Linux), PR #8 (1 Dec, a rare audio-thread crash when a song starts looping),
     PR #10 (4 Dec, Linux: non-ASCII text in the web view, opening a song in the running Label),
     PR #11 (4 Dec, the end-to-end tests run on Linux, in WSL on the owner's PC).
     PR #12 (4 Dec, docs: the owner's M5 review and the AI assistant decisions). PR #13 (5 Dec,
     Linux playback survives a stalled output; end-to-end green on Linux and Windows).
     PR #14 (5 Dec, the Linux AppImage, a single file for Linux users). PR #15 (5 Dec, the
     AppImage finds GTK/WebKitGTK on a normal Linux, not only with -dev packages). PR #16 (6 Dec,
     Linux: 2 channels at 48 kHz on PipeWire, dropouts and saves in the log, Ctrl+C keeps work).
   - The owner reviewed M5 on 4 Dec; his results are in `docs/TESTING-NEXT.md` ("Review, 4 Dec").
   - M5 closed 6 Dec 2026: Linux ran on a friend's Linux Mint desktop; macOS moved to M7 (owner,
     5 Dec). The M6 plan is `docs/plan-m6.md` on branch `pc/m5-close`, waiting for the owner.
   - The `node_modules` housekeeping is done: Node 26 LTS since 30 Nov; `npm audit` found 0
     vulnerabilities and `npm ci` ran on 4 Dec.
   Also put "M6 DiffSinger, waiting for the owner's go-ahead" as the brief's current milestone.
   Also change §1's first lines: morning runs read only `docs/next-slice.md` and open the brief
   only when a task there says so. Done when: the heading date reads 6 Dec 2026, the "Pending
   housekeeping" paragraph is gone, and nothing else in the brief changed.

## Off-limits

- `main` (no pushes), any `pc/*` or `local/*` branch, this file.
- Code, CMake, CI workflows, `patches/`, `CLAUDE.md`, `docs/TESTING-NEXT.md`, `docs/plan-m5.md`.
- GitHub Actions runs, issues, JUCE/Tracktion upstream issues, any message to the owner.
- Topics: the Linux e2e/PR work, ONNX Runtime build work, anything about the owner's machine.

## Quality rules

- Valid markdown; every link and file path checked to exist on the branch.
- No claims that something builds, passes tests or works; no guesses. Only the facts given here.
- Plain sentences, owner's style: short, no hype. One task per commit (at most two commits).
