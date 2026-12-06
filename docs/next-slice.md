# Next slices for Claude Duet

Written by the PC session, 6 Dec 2026 (evening; replaces the 4 Dec list). A morning run reads only
this file (`git show origin/pc/duet-next-slice:docs/next-slice.md`), does the first task not yet
named "done" in a commit message on PR #9's branch (`claude/project-thread-x7yehq`), and puts
"next-slice task N done" in that commit's message. No ready task left: stop, no commit.

## Ready tasks, in order

1. **`docs/design-diffsinger.md` section 5: add `### What M6 built` after the subsections already
   there.** Facts (M6 was built on 6 Dec 2026; code on `main`):
   - The render cache (`TrackRenderer`) no longer takes a UTAU voicebank but a "phrase singer"
     (`engine/vocal/core/PhraseSinger.h`): a UTAU voicebank, rendered in Label as before, or a
     DiffSinger voice, which asks the voice helper to sing each phrase on the cache's worker threads.
   - The voice helper, `LabelVoiceHost` (`engine/voicehost`), runs the models in its own process;
     Label talks to it with messages over JUCE's child-process pipe, no shared memory.
   - DiffSinger phrases render as drafts while editing and in full on export; a phrase remembers its
     quality, and an export waits only for full renders while the drafts keep playing.
   - A phrase that can't be sung is silent, shows "Couldn't sing" on the track with the reason, and
     is tried again after 10 seconds.
   Done when: the subsection lists these as facts, with no claims about speed or sound.
2. **Same file, section 6, "Still to put to the owner": remove the questions M6 answered.**
   Facts: the render cache split for DiffSinger was decided by building it (task 1's first fact);
   the owner chose Microsoft's official ONNX Runtime package for now on 6 Dec 2026, because the
   source repository (github.com/microsoft/onnxruntime) has returned 404 since about 17 Nov 2026,
   with Label's own build without telemetry to follow when the source is back. Add one line under
   section 6 "Decided" saying that, dated 6 Dec 2026. Done when: no open question in that list is
   one of these two, and nothing else in section 6 changed.
3. **`docs/duet-brief.md` §3, "Where the project stands".** Replace its lines with these facts:
   - Merged since 6 Dec morning: PR #17 (M5 closed, the M6 plan), #18 (M6 step 4: notes to model
     inputs), #19 (step 3: loading DiffSinger voices), #20 (step 2: the voice helper), #21 (step 1,
     changed: Microsoft's official ONNX Runtime with telemetry switched off, in the helper only),
     #22 (step 5: DiffSinger voices sing on vocal tracks), #23 (step 6: the Vocal Editor on them).
   - PR #24 (step 7: measurements and golden checks) is open; M6 is built and waiting for the
     owner's review. Next milestone: M7 (the vocal engine as a plugin for other DAWs, and macOS).
   - The owner downloaded nothing himself for M6: at his request the PC session downloaded
     Adachi Rei DS v111.1 (tigermeat) after checking its terms; it stays on his PC, never in the repo.
   Also set the brief's current milestone line to "M6 built, waiting for the owner's review".
   Done when: the heading date reads 6 Dec 2026 (evening) and nothing outside §3 changed.

## Off-limits

- `main` (no pushes), any `pc/*` or `local/*` branch, this file.
- Code, CMake, CI workflows, `patches/`, `CLAUDE.md`, `docs/TESTING-NEXT.md`, `docs/plan-m5.md`,
  `docs/plan-m6.md`.
- GitHub Actions runs, issues, JUCE/Tracktion/ONNX Runtime upstream issues, any message to the owner.
- Topics: ONNX Runtime build work, measurements, anything about the owner's machine or files.

## Quality rules

- Valid markdown; every link and file path checked to exist on the branch.
- No claims that something builds, passes tests, sounds good or is fast; no guesses. Only the facts
  given here.
- Plain sentences, owner's style: short, no hype. One task per commit (at most two commits).
