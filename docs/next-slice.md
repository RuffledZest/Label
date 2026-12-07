# Next slices for Claude Duet

Written by the PC session, 8 Dec 2026, night (task 1 done on 7 Dec; task 3 now has everything merged up to #37). A morning run reads only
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
   - M6 (DiffSinger) is done: PRs #17-#24 merged, accepted by the owner on 6 Dec 2026. DiffSinger
     voices sing on vocal tracks through the voice helper, with Microsoft's official ONNX Runtime
     (telemetry switched off, in the helper only).
   - M7 started on 7 Dec 2026, plan in `docs/plan-m7.md` (PR #25, merged): "Label Vocal", the vocal
     engine as a VST3/CLAP instrument plugin for other DAWs with its own Vocal Editor (first), and
     macOS (best effort; no Apple Developer Program for now; a Mac guide for contributors).
   - The owner moved the AI assistant with MCP tools into version one (7 Dec 2026), after the plugin.
   - PR #26 (merged 7 Dec 2026): a ruler range can be removed (a × on hover) and undone; an empty
     instrument or vocal track shows "+ Add a MIDI clip" / "+ Add notes to sing".
   - Plugin step 1 (PR #27, merged 7 Dec 2026): "Label Vocal" builds as VST3 and CLAP (CMake option
     `LABEL_BUILD_PLUGIN`, off by default) and sings a test phrase in time with the host.
   - Plugin step 2 (PR #28, merged 7 Dec 2026): the plugin keeps its own notes, lyrics and curves in
     the host's project (format in `docs/plugin-state.md`); notes come from a MIDI file until the
     plugin's Vocal Editor (step 4).
   - Plugin step 3 (PR #29, merged 7 Dec 2026): the plugin follows the host's loops, jumps and
     tempo changes, and Label tells plugins when it is bouncing.
   - Plugin step 4 (PR #30, merged 7 Dec 2026): the plugin's window is Label's own Vocal Editor.
   - Plugin step 5 (PR #31, merged 7 Dec 2026): Label Vocal sings in REAPER, as VST3 and CLAP.
   - AI assistant (PRs #32-#37, merged 7-8 Dec 2026): Label's commands as tools for the user's own
     AI (Anthropic, or any OpenAI-compatible provider, local models included; the user's key in the
     system's credential store), a chat panel, LabelMCP for the user's own agent (off until the user
     allows it), song context with every request, each song keeps its chat, and an evaluation set
     (`tests/ai-evals`) that checks what a request did to the song.
   - PR #35 (merged 7 Dec 2026): `docs/mac-guide.md`, a guide for Mac contributors.
   Also set the brief's current milestone line to "M7 (plugin + macOS) in progress".
   Done when: the heading date reads 8 Dec 2026 and nothing outside §3 changed.

## Off-limits

- `main` (no pushes), any `pc/*` or `local/*` branch, this file.
- Code, CMake, CI workflows, `patches/`, `CLAUDE.md`, `docs/TESTING-NEXT.md`, `docs/plan-m5.md`,
  `docs/plan-m6.md`, `docs/plan-m7.md`.
- GitHub Actions runs, issues, JUCE/Tracktion/ONNX Runtime upstream issues, any message to the owner.
- Topics: ONNX Runtime build work, measurements, anything about the owner's machine or files.

## Quality rules

- Valid markdown; every link and file path checked to exist on the branch.
- No claims that something builds, passes tests, sounds good or is fast; no guesses. Only the facts
  given here.
- Plain sentences, owner's style: short, no hype. One task per commit (at most two commits).
