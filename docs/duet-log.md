# Claude Duet run log

One line per run: date, task, where it stopped, what's next. CI runs are counted here (allowance: 8 Linux runs a month, see `docs/duet-brief.md` §4).

CI runs this month (Nov 2026): 0

- 2026-11-27 — owner review checklist (queue item 1): opened issue #1 "Owner review: M5 steps 2–7" from the open boxes in TESTING-NEXT.md. No CI (couldn't estimate account-wide minutes: this agent's GitHub access covers only this repo). `node --test tests/ui/*.test.ts` runs here (Node 22, 15 pass). Next: queue item 2, DiffSinger design note, section 1.
- 2026-11-28 — DiffSinger design note (queue item 2): started `docs/design-diffsinger.md`, section 1 written (voicebank folder, the five models, dsconfig.yaml settings, vocoders as a separate install, first conclusions for Label). Source: OpenUtau's DiffSinger loader (MIT, commit 08222cb), format only, no code copied. No CI (docs only). This run's environment could only push to `claude/project-thread-lg8tfh`, not PR #2's branch, so this work is a new draft PR built on top of #2's commit. Next: section 2, how a phrase becomes audio (model inputs and outputs).
- 2026-11-29 — DiffSinger design note (queue item 2): section 2 written (the model chain for one phrase: padding and frame rounding, duration fitted to the notes, pitch with retake, variance as offsets, acoustic and vocoder inputs and outputs, diffusion steps/depth, OpenUtau's per-model cache). Source: OpenUtau's DiffSinger renderer (MIT, commit 08222cb), behaviour only, no code copied. No CI (docs only). This run could push only to `claude/project-thread-wu596q`, so this work is a new draft PR on top of #3's commit; it contains #2 and #3. Next: section 3, ONNX Runtime on Windows (CPU, DirectML), macOS and Linux.
