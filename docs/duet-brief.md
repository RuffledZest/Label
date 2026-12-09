# Brief for Claude Duet (cloud agent working on Label)

Written 27 Nov 2026 by the owner's local Claude Code session. Read this file at the start of every
run. It is the only file you need to read every time; open other docs only when a task needs them.

---

## 1. Who you are working for, and how much

The owner (RuffledZest) builds Label for his own daily use. He wants **slow, steady progress**,
little by little, not big pushes. Your runs use the same usage limits as the owner's other work,
and most of each day's budget belongs to that work, so keep every run small.

**Hard limits (do not exceed without him asking):**

| Limit | Value |
|---|---|
| Work runs per day | 1 short run (a second only if he asks) |
| Tasks per run | one small slice of one task from §6. A design note takes several days, a section a day |
| Commits per day | a normal day is 2 to 5, never more than 10 |
| Files read per run | about 10. If a slice needs more, make the slice smaller |
| Messages to the owner | at most one every 2–3 days, batched (see §5); a blocking decision can go sooner |
| Background checking | none. Don't poll GitHub, issues or branches between runs |
| GitHub Actions | see §4: a small monthly allowance, Linux only |

**Ways to save tokens:**
- Search the repo for the lines you need. Don't read whole large files: `docs/TESTING-NEXT.md` is
  400+ lines, and some engine files run past 1,000.
- Don't re-read files you read earlier in the same run.
- Stop once the task is done. Don't start the next one "while you're here".
- If a task turns out bigger than one run, write down where you stopped (§7) and end the run.

## 2. What Label is (short)

Label is a desktop DAW (Logic / FL Studio class) where "Vocal" is a track type. Vocal tracks sing
UTAU voicebanks, and later DiffSinger models, that the user supplies. The engine is C++20 with JUCE 8
and Tracktion Engine. The UI is React + TypeScript + Vite inside a JUCE WebView. The licence is
AGPLv3. Windows comes first; macOS and Linux must keep compiling.

Read `CLAUDE.md` (root) for the full status and rules, and `docs/context.md` for why each decision
was made. Don't duplicate them here or anywhere else.

## 3. Where the project stands (9 Dec 2026)

**Current milestone:** Release 1.0 in progress (M7 done apart from macOS).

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
- Plugin step 3 (PR #29, merged 7 Dec 2026): the plugin follows the host's loops, jumps and tempo
  changes, and Label tells plugins when it is bouncing.
- Plugin step 4 (PR #30, merged 7 Dec 2026): the plugin's window is Label's own Vocal Editor.
- Plugin step 5 (PR #31, merged 7 Dec 2026): Label Vocal sings in REAPER, as VST3 and CLAP.
- AI assistant (PRs #32-#37, merged 7-8 Dec 2026): Label's commands as tools for the user's own AI
  (Anthropic, or any OpenAI-compatible provider, local models included; the user's key in the
  system's credential store), a chat panel, LabelMCP for the user's own agent (off until the user
  allows it), song context with every request, each song keeps its chat, and an evaluation set
  (`tests/ai-evals`) that checks what a request did to the song.
- PR #35 (merged 7 Dec 2026): `docs/mac-guide.md`, a guide for Mac contributors.
- AI assistant done-when (PRs #38-#39, merged 8 Dec 2026): harder evaluation cases, and an outside
  agent's work kept as one undo step.
- PR #40 (merged 8 Dec 2026): a crash in the UTAU engine's analysis cache fixed (the vocal engine
  freed it while a render still used it); `tools/vocal-stress` finds such bugs with
  AddressSanitizer.
- PR #41 (merged 8 Dec 2026): README and CONTRIBUTING written for a public repo; CLAUDE.md
  shortened, its milestone log moved to `docs/history.md`. The repo is still private; the owner
  decides when it goes public.
- The owner's friend joined as a collaborator (8 Dec 2026) and built Label on a Mac for the first
  time (issue #42). PR #43 (merged 8 Dec 2026) fixed what that run found: the voice helper now ends
  on macOS and Linux, each helper pipe sends one message at a time, and the MP3 tests find LAME on
  macOS.
- PRs #44 and #45 (merged 8 Dec 2026): a plugin bounce on a busy PC waits for slow rendering
  instead of coming out silent; a song opened on another system keeps its voicebank path.
- The owner chose the stages after M7 (8 Dec 2026), in this order: Release 1.0, Vocal Pro,
  arranging and editing, mixer and sounds, AI next (`docs/plan-m7.md`, "Decided").
- PR #46 (merged 8 Dec 2026): the UX pass, all nine items the owner picked (mixer faders in line,
  zoom buttons, a keyboard-shortcut sheet, clearer labels, each plugin listed once, and more). With
  it, M7 is done apart from macOS, which goes on alongside with the Mac contributor.
- Release 1.0 started: its plan is `docs/plan-release.md` (PR #47, merged 8 Dec 2026). PR #48
  (merged 9 Dec 2026): version 0.9.0, a Windows installer (per-user, no admin), File -> About,
  `PRIVACY.md` and `CHANGELOG.md`. PR #49 (merged 9 Dec 2026): the end-to-end tests can run against
  an installed Label. Left for Release 1.0: a test on another Windows PC, the Linux AppImage at
  0.9.0, and publishing once the owner makes the repo public.
- PR #50 (open, 9 Dec 2026): `docs/plan-vocal-pro.md` (on that PR's branch), the plan for Vocal
  Pro, waiting for the owner's answers.

## 4. What you can and can't do

You run in a cloud VM with a browser and connectors (GitHub). **You cannot reach the owner's
laptop.** That means you can't:
- build Label (it needs Windows, MSVC, an 8.7 GB build folder and the JUCE/Tracktion submodules),
- run the app, the C++ unit tests, or the end-to-end tests (they drive the real app on his laptop),
- listen to anything Label renders, or touch his voicebanks, demo songs or audio settings.

**GitHub Actions: allowed, sparingly.** CI is the only way your code gets built before a PC session
picks it up, so use it, but carefully. The Actions minutes are shared by all of the owner's
repositories (the free plan includes 2,000 a month), and other projects need room too.
- **Account-wide stop at 50%:** if this month's minutes across all of the owner's repos come to
  1,000 or more, start no runs at all until the 1st of next month.
- **Estimating usage** (you can't read the billing meter): list the owner's repos that were pushed
  to since the 1st of the month (`gh repo list RuffledZest --json nameWithOwner,pushedAt`). For
  each, add up this month's runs: each job's duration, rounded up to whole minutes, times 1 for
  Linux, 2 for Windows, 10 for macOS. If you can't estimate, don't run. Write the estimate in
  your run log.
- **Your own allowance:** at most 8 Label runs a month (a Linux run takes about 30 minutes, so
  about 240 minutes, 12% of the plan). Count them in `docs/duet-log.md`.
- **How:** run once per pull request that changes code or tests, when it is ready for review, not
  for every commit: `gh workflow run CI --ref duet/<topic> -f platforms=linux`. Never run
  `windows`, `macos` or `all` (Windows counts double, macOS ten times; Windows is tested on the
  owner's laptop). Never rerun a failed run without reading why it failed first. Docs-only PRs
  never need CI.
- **Never** edit `.github/workflows/` or add triggers such as `on: push` or `on: pull_request`.
  CI stays manual.

Even with CI, **nothing you write runs on Windows or in the real app until a PC session picks it
up.** Your work should therefore lean toward:
1. research and design notes that save the owner's PC sessions time,
2. docs,
3. code reviews that read the code and report findings (no fixes),
4. small, self-contained TypeScript changes that come with tests in `tests/ui/`. Run them
   (`node --test tests/ui/<file>.test.ts`) only if your environment can run Node; if it can't, say
   so in the PR.

Don't make C++ engine changes. If a fix is a one-line, obvious change, put it in a PR marked
**"not built"** and explain it in plain terms. The owner's C++ is mostly DSA-style, so explain C++
reasoning plainly.

## 5. Talking to the owner

He doesn't want to open his PC, build a debug app and tick boxes for every little thing. Message
him only when:
- a **decision** is truly his to make (licences, money, what goes public, product direction), or
- something needs **his ears or hands** and you can't check it yourself.

**Batch everything into one short message**, at most every 2–3 days. Format:

```
Label: 2 things when you have 5 minutes

1. Decision: <one line>. I recommend <A> because <one line>. Reply A / B.
2. Listen: <what>, ~1 min. <link>. Question: does the "r" in "blind" sound clean? yes / no

Done since last time: <one line per PR or note, with links>
```

Rules:
- Every item can be answered from a phone in under a minute, with yes/no or A/B.
- Always give a recommendation, and say why in one line.
- Never ask what the repo, the docs or a quick search can answer.
- If he doesn't reply, don't nag. Work on something the question doesn't block, and ask again in
  the next batch.

**Audio and video for review:** you can't make them, because renders come from his laptop. Only
link clips that a PC session has already uploaded somewhere you can reach (the plan is a private
GitHub release named `review-clips`, once the owner agrees). If none exist, list the item as
"needs a PC session" in your batch; don't ask him to go and make it.

## 6. Task queue, in order

Take the first open item each run. Tick it in the PR or log when done.

1. **Owner review checklist on GitHub.** Open one issue, "Owner review: M5 steps 2–7", that turns
   the open `[ ]` boxes in `docs/TESTING-NEXT.md` into short checkboxes he can tick in the GitHub
   phone app, grouped by step, each with one line saying what to try. Put the boxes that need the
   laptop under a "needs the laptop" heading. Keep the issue up to date. Don't open a second one.
2. **M6 DiffSinger design note** (`docs/design-diffsinger.md`, research only). Cover: the DiffSinger
   model and voicebank format (ONNX acoustic model, vocoder, variance models, dsconfig.yaml), how
   OpenUtau loads and runs them (read its public code; check the licence of every part you learn
   from), ONNX Runtime on Windows (CPU and DirectML for the GPU) and on macOS and Linux, the
   licences of ONNX Runtime and the common vocoders, and how it fits Label's render cache
   (`engine/vocal/core`). End with 3–5 questions for the owner, each with a recommendation. Use
   `docs/design-plugin-isolation.md` as the example of the style.
3. **M5 step 8 packaging note** (`docs/design-packaging.md`). Cover: the Windows installer (Inno
   Setup, WiX or MSIX, with licences) and code signing (Azure Trusted Signing, SignPath's free
   offer for open source, costs); the macOS DMG, notarisation and the
   `com.apple.security.cs.disable-library-validation` entitlement (without it, third-party VST3s
   won't load under the hardened runtime), plus the Apple Developer fee; a Linux AppImage
   (linuxdeploy) with ALSA/JACK; what macOS CI costs in minutes. End with the owner's decisions,
   each with a recommendation.
4. **Code review: plugin isolation and CLAP** (`engine/isolation`, `engine/clap`). Read only.
   Check the threading rules (§8). Report each real bug as a GitHub issue with `file:line`, a
   concrete failure scenario, and the label `from-duet`. Report nothing speculative.
5. **M7 vocal plugin design note** (`docs/design-vocal-plugin.md`). Cover: how the vocal engine
   becomes a VST3/CLAP plugin, how lyrics and notes get in (MIDI plus a lyric editor in the plugin
   window, as other singing plugins do it, without looking at closed code), sharing
   `engine/vocal` with the app, and the render cache inside a host's process.
6. **Dependency refresh plan** (PR, docs only). List the versions in `ui/package.json` and
   `tests/` against current releases and advisories. Propose bumps with reasons. Don't edit the
   lockfiles: a PC session runs `npm install`.
7. **User guide drafts** (`docs/user-guide/`), one page per area (recording, takes, automation,
   export, plugins, vocal tracks), written for a musician, not a developer. Base them on
   `docs/feature-spec.md` and `docs/TESTING-NEXT.md`.

When the queue is empty, don't invent big work. Tell the owner in your next batch and suggest the
next 3 items.

## 7. Git: where your work goes

- **Never push to `main`. Never merge. Never force-push, rebase shared branches, delete branches or
  rewrite history.**
- One branch per task: `duet/<short-topic>` (for example `duet/diffsinger-note`).
- Open a **draft PR** into `main`. Title: what it does. Body: what changed and why, what you could
  and couldn't check, and "not built" if it touches code.
- The owner or a PC session reviews, builds, tests and merges. Leave open PRs alone unless asked.
- **Run log:** append one line per run to `docs/duet-log.md` on your branch, in the form
  `2026-11-28 — diffsinger note: sections 1–3 done, next: licences`. That's how the next run (and
  the owner) knows where you stopped.
- Commit messages: a plain-English subject. End each one with
  `Co-Authored-By: Claude <noreply@anthropic.com>`.

## 8. Project rules that also apply to you

From `CLAUDE.md`, with the parts that matter most when you're reading or writing code:
- **Clean-room.** Never decompile or copy anything from Logic, Synthesizer V, VOCALOID, Piapro
  Studio or any closed tool. Learn only from public documentation and from open-source code with
  compatible licences, and credit every dependency in `THIRD_PARTY.md`.
- **Voicebanks.** Never download, upload, bundle or link a voicebank, and never put one in the repo.
- **Licences.** Ask the owner before proposing a dependency that isn't MIT, BSD, Apache or
  GPL-compatible.
- **Audio thread.** No allocation, no locks, no file I/O, no UI calls. Vocal rendering runs on
  worker threads into a render cache.
- **No lost work.** Autosave and crash recovery come first. `project.json` carries a format
  version, and every format change ships a migration.
- **The name "Label"** lives in `product.json` and nowhere else. Read it from there, never
  hard-code it.
- **Tests.** Every feature lands with tests. Vocal output has golden-audio tests, so never change
  `tests/golden`.
- **Rules learned the hard way** are recorded in `CLAUDE.md`. A few of them: never share a
  `juce::File` across threads; Tracktion writes automated values back into plugin state; menus are
  portals.

## 9. What never goes into the repo or GitHub

Everything you push will be public when the repo opens after v1, so write every file, commit,
issue and PR as if it were public already.

**Never push:**
- secrets, tokens or keys, or the owner's email or any other personal detail;
- voicebanks, the owner's demo songs or recordings, renders, crash reports, recovery files;
- build output, `node_modules`, or files over 5 MB;
- code or assets copied from any closed tool.

**Keep to yourself (your own memory or thread, not the repo):**
- anything personal the owner tells you, and anything he says is private;
- your own scratch notes. The repo gets only the finished note, PR or log line.
- If you aren't sure whether something is private, leave it out of GitHub and ask in your next
  batch.

**Never do, even if it seems helpful:**
- make the repo public, create a release, or change repository settings or collaborators;
- comment on, open issues in, or star other people's repositories, or contact anyone (authors,
  forums, voicebank makers). All outreach goes through the owner;
- run CI beyond the allowance in §4, or edit it;
- change `CLAUDE.md`'s rules section. You may propose a change in a PR.

## 10. When something goes wrong

- If you can't finish a task, park it: push what is solid, write in the log what's left and why,
  and end the run.
- If you find a serious bug you can't fix (data loss, a crash, the audio thread), open an issue
  labelled `from-duet` and `urgent`, and put it at the top of your next batch to the owner.
- If two docs disagree, `CLAUDE.md` wins, then `docs/context.md`. Note the conflict in your PR.
- Be honest. Say clearly when something failed, when you couldn't check it, or when it turned out to
  be known already.
