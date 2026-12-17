# Next slices for Claude Duet

Written by the PC session, 9 Dec 2026, early morning; refreshed 11 and 12 Dec 2026 (twice), 13 Dec, 14 Dec, 15 Dec, 16 Dec and 17 Dec 2026. A run reads only this file
(`git show origin/pc/duet-next-slice:docs/next-slice.md`) and does the first task below whose number
isn't yet named "next-slice task N done" in a commit message on `main` or on an open draft PR. It
puts "next-slice task N done" in that commit's message. No ready task left: stop, no commit.

**Where your work goes now:** PR #9 was merged on 8 Dec 2026 (tasks 1 and 2 are on `main`), and its
branch `claude/project-thread-x7yehq` was deleted with the other merged branches. The repo now
deletes a PR's branch when it is merged. Start that branch again from `main`
(`git fetch origin main && git checkout -B claude/project-thread-x7yehq origin/main`), commit there,
and open a new **draft** PR into `main`. If the branch already exists with an open PR, carry on there.

## Ready tasks, in order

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
   - AI assistant done-when (PRs #38-#39, merged 8 Dec 2026): harder evaluation cases, and an
     outside agent's work kept as one undo step.
   - PR #40 (merged 8 Dec 2026): a crash in the UTAU engine's analysis cache fixed (the vocal engine
     freed it while a render still used it); `tools/vocal-stress` finds such bugs with
     AddressSanitizer.
   - PR #41 (merged 8 Dec 2026): README and CONTRIBUTING written for a public repo; CLAUDE.md
     shortened, its milestone log moved to `docs/history.md`.
   - The owner's friend joined as a collaborator (8 Dec 2026) and built Label on a Mac for the first
     time (issue #42). PR #43 (merged 8 Dec 2026) fixed what that run found: the voice helper now
     ends on macOS and Linux, each helper pipe sends one message at a time, and the MP3 tests find
     LAME on macOS.
   - PRs #44 and #45 (merged 8 Dec 2026): a plugin bounce on a busy PC waits for slow rendering
     instead of coming out silent; a song opened on another system keeps its voicebank path.
   - The owner chose the stages after M7 (8 Dec 2026), in this order: Release 1.0, Vocal Pro,
     arranging and editing, mixer and sounds, AI next (`docs/plan-m7.md`, "Decided").
   - PR #46 (merged 8 Dec 2026): the UX pass, all nine items the owner picked (mixer faders in line,
     zoom buttons, a keyboard-shortcut sheet, clearer labels, each plugin listed once, and more).
     With it, M7 is done apart from macOS, which goes on alongside with the Mac contributor.
   - Release 1.0 started: its plan is `docs/plan-release.md` (PR #47, merged 8 Dec 2026). PR #48
     (merged 9 Dec 2026): version 0.9.0, a Windows installer (per-user, no admin), File -> About,
     `PRIVACY.md` and `CHANGELOG.md`. PR #49 (merged 9 Dec 2026): the end-to-end tests can run
     against an installed Label. Left for Release 1.0: a test on another Windows PC, the Linux
     AppImage at 0.9.0, and publishing once the owner makes the repo public.
   - PR #50 (merged 9 Dec 2026): `docs/plan-vocal-pro.md`, the plan for Vocal Pro. The owner took
     all four recommendations: tempo changes along the song come into Vocal Pro (before the
     imports), our own ONNX Runtime from the `v1.32.0` tag with the package as fallback, voice
     changes per clip, English test voices suggested by Claude and OK'd by the owner.
   - Vocal Pro, merged 10-11 Dec 2026: #54 (step 1 for UTAU voices: a Sounds lane in the Vocal
     Editor to pick a note's sounds and move where they start), #55 (the same lane for DiffSinger
     voices: move phonemes, spell a word), #56 (step 2: the Lyric sheet, the track's words one line
     per phrase, edited in place), #57 (step 4: a voice per clip), #58 (step 3: native English for
     ARPAsing UTAU voices and English DiffSinger voices; UTAU sounds levelled), #59 (public-domain
     demo songs in `tools/demos/songs.mjs`), #60 (step 5: DiffSinger auditions while dragging
     notes), #64 (step 6: tempo changes along the song, with a tempo lane under the ruler).
   - PR #61 (merged 10 Dec 2026): the 0.9.0 installer rebuilt with Vocal Pro steps 1-5 and its
     changelog. PR #62 (merged 10 Dec 2026): contributors commit with noreply addresses only.
   - The repo became public on 11 Dec 2026. PR #63 (merged 11 Dec 2026): CI builds Windows, Linux
     and macOS and runs the unit tests on every push to `main` and every pull request.
   - Issues #65 and #66 (open, 11 Dec 2026): the Mac contributor's reports. Two unit tests fail on
     Apple Silicon (#65), and the first run of the app on a Mac (#66) works for playback, songs,
     instruments and export, with fixes on the way. Mention them as open.
   - Merged 12 Dec 2026: #67 (the AI assistant counts bars on the tempo map), #68 (a voice's terms
     shown on first use, a non-commercial vocoder pointed out, File -> Song Credits), #69 (Vocal
     Pro step 7: import UST, USTX and MIDI), #70 (UI polish), #71 (Vocal Pro step 9, the done-when,
     as an end-to-end test), #72 (MIDI input: the selected instrument track plays a MIDI keyboard
     or the computer's keys, and records), #73 (File -> Export MIDI), #74 (Vocal Pro step 8:
     ONNX Runtime built from source without telemetry, for Windows; releases still use
     Microsoft's package until the owner decides).
   - Also merged 12 Dec 2026: #75 (notes on the ONNX Runtime build script), #76-#83 (Capture
     MIDI, recording over a MIDI clip, MIDI keyboards in Audio Settings, vocal tracks played from
     a keyboard, quantize on input, key-to-sound latency with Audio and MIDI tabs in Audio
     Settings, a MIDI light in the status bar, a sustain pedal in musical typing and MIDI panic),
     #84 (UTAU's Mode2 pitch bends imported as the clip's pitch curve), #85 (`docs/plan-arrange.md`,
     the plan for arranging and editing, with five decisions for the owner).
   - Merged 12 Dec 2026: #86 (arranging step 1: fades, clip gain, Normalize and Reverse on audio
     clips, Settings -> Editing), #87-#92 (the Mac contributor's fixes for #65 and #66: same
     floating-point sums on every platform, the bounce test's clock, the data folder in
     Application Support, the microphone permission, Audio Unit hosting, UTF-8 kana in a test;
     CI is now green on macOS too), #93 (audio files with a tempo in their name or loop data
     played silent; they now play as recorded), #94 (a slow voice's stand-in tone waits its full
     300 ms). Issue #65 is closed; #66 stays open for checks still to do by hand on a Mac.
   - Merged 13 Dec 2026: #95 (the clean ONNX Runtime build finished and passes the DiffSinger
     golden checks), #96 (arranging step 2: time-signature changes along the song).
   - Also merged 13 Dec 2026: #97 (arranging step 3a: song markers), #98 (arranging step 3b:
     sections, duplicated, moved or deleted between markers), #99 (`tools/verify.mjs`, one command
     that builds and runs the tests a change needs), #100 (build and format rules checked by the
     build and the tests: one list of engine sources, MSBuild refuses `-m` outside CI, a project
     format bump without its migration fails a test).
   - Also merged 13 Dec 2026: #101 (arranging step 4a: track order and colour), #102 (step 4b:
     folder tracks; project format 11), #103 (`tools/verify.mjs` keeps its screenshots between
     runs), #104 (step 5: slip, ripple and nudge), #105 and #106 (render jobs: a cancelled job
     leaves the pool, exports wait for reversed copies; the Tracktion patch linked to upstream
     #543), #107 and #110 (automation test fixes), #108 (step 6a: note copy and paste, duplicate,
     split, join; quantize strength and swing), #109 (step 6b: CC and pitch-bend lanes on MIDI
     clips), #111 (step 6c: MIDI takes from loop recording), #112 (notes left sounding after a MIDI
     edit during playback, and Space after a menu choice, fixed), #113 (CI: a compiler cache on
     Linux and macOS), #114 (step 7a: an undo history panel), #115 (step 7b: song templates),
     #116 (`CLAUDE.md`: a table of the rules and the checks that enforce them), #117 (step 7c: a
     key-command editor, Settings -> Shortcuts).
   - Merged 13-14 Dec 2026: #118 (step 7b: track templates), #119 (CI: a compiler cache on
     Windows), #120 (ripple for paste and duplicate), #121 (MIDI import brings CCs and pitch bend
     in as the clip's lanes), #122 (AI: controller lanes and MIDI takes), #123 (export: stems by
     folder), #124 (the piano roll's keys can be changed too), #125 (track templates listed and
     deleted), #126 (AI: folders and track order), #127 (the piano roll draws the song's bars),
     #128 (Volume and Pan lanes on folder tracks), #133 (arranging step 8, the done-when: golden
     audio for fades and gain, and an arrange-from-scratch end-to-end test). With #133 the
     arranging and editing stage is done.
   - The mixing stage started (plan in `docs/plan-mix.md`). Merged 14 Dec 2026: #129 (step 1:
     input trim, phase invert, pre-fader sends), #130 (step 5: live loudness, LUFS and true peak,
     on the master strip), #131 (CI: only main saves the compiler cache; draft PRs build on Linux
     only), #132 (step 2a: move effects by dragging, Alt copies), #134 (step 2b: effect presets and
     A/B compare).
   - Merged 15-16 Dec 2026, mixing: #135 (step 3: sidechain keys for the Compressor), #136 (step
     6a: Chorus and Phaser), #137 (step 4: VCA folders, and faders that move together), #138 (step
     8a: bounce in place), #139 (step 6b: Gate, De-esser and Saturation), #140 (exports line up an
     effect's latency from the first sample; Tracktion patch 0004), #142 (the Gate takes a
     sidechain key), #143 (step 8: freeze a track), #144 and #145 (step 7: automation lanes for
     VST3/CLAP plugins, applied on time in the plugin helper), #146 and #150 (step 9: an
     `audio.stats` command, `tools/perf/session-perf.mjs` for a 200-track song, a latency test
     for plugins in helpers and inside Label, and the recorded figures in `docs/plan-mix.md`),
     #151 (an edit in a big song refreshes the window faster). With #146 and #150 the mixing
     stage's steps are all merged.
   - Also merged 15-16 Dec 2026: #141 (`tools/check-merges.mjs`: do the open PRs merge into main
     together?), and the Mac contributor's next round from issue #66: #147 (plugin gestures from an
     Audio Unit's window reach Label paired), #148 (on macOS and Linux, Label collects plugin
     helpers that ended, so none are left as zombie processes), #149 (a plugin crash is written to
     Label's log; the unit tests keep their crash notes in their own folder). Issue #66 stays open.
   - Merged 16 Dec 2026, a big song's edits shown sooner: #152 (one refresh of the window per
     edit), #153 (the song's state sent as the JSON text already made), #154 (an edit shows at
     once; "Edited" is worked out just after), #156 (the window is sent only the tracks that
     changed). Also #155 (`tests/e2e/run-all.mjs`: a suite that ends without reporting a failure
     still counts as failed).
   - Merged 17 Dec 2026: #157 (the state's JSON text written by Label's own writer), #158
     (switching MIDI takes with a dense controller lane takes seconds, not minutes), #159
     (`docs/plan-time.md`, the plan for the time and pitch stage, the one after mixing; the owner
     took its defaults: Signalsmith Stretch as the stretcher, Follow tempo off unless a file
     carries loop data, pitch correction in the Vocal Editor's view, ARA2 as a written finding).
   - Open PRs, 17 Dec 2026 (mention as open): #160 (a refresh describes only the tracks an edit
     touched), #161 (the end-to-end tests wait for Label's window after starting it), #162 (the
     Pitch Shift effect shifts: time and pitch step 1), #163 (draft: audio clips can follow the
     song's tempo, time and pitch step 2).
   Also set the brief's current milestone line to "Vocal Pro, playing in from a MIDI keyboard, and
   arranging and editing merged; mixing merged (steps 1-9); time and pitch planned (docs/plan-time.md);
   M7 done apart from macOS".
   Done when: the heading date reads 17 Dec 2026 and nothing outside §3 changed.

## Off-limits

- `main` (no pushes), any `pc/*` or `local/*` branch, this file.
- Code, CMake, CI workflows, `patches/`, `CLAUDE.md`, `docs/TESTING-NEXT.md`, `docs/plan-m5.md`,
  `docs/plan-m6.md`, `docs/plan-m7.md`, `docs/plan-release.md`, `docs/plan-vocal-pro.md`.
- GitHub Actions runs, issues, JUCE/Tracktion/ONNX Runtime upstream issues, any message to the owner.
- Topics: ONNX Runtime build work, measurements, anything about the owner's machine or files.

## Quality rules

- Valid markdown; every link and file path checked to exist on the branch.
- No claims that something builds, passes tests, sounds good or is fast; no guesses. Only the facts
  given here.
- Plain sentences, owner's style: short, no hype. One task per commit (at most two commits).
