# M6 DiffSinger: plan (6 Dec 2026)

Goal from architecture.md: a vocal track can sing a DiffSinger voice. Done when a DiffSinger voice
the owner installs himself sings the same song as M3, with the Vocal Editor working on it as it does
for UTAU voices.

The research is Claude Duet's design note, `docs/design-diffsinger.md` (on PR #9's branch until
that PR merges); its section numbers are used below. The owner's decisions so far (section 6):

- CPU only to start, on Windows, Linux and macOS. GPU later, by a route that sends nothing to
  Microsoft (so no DirectML and no Windows ML).
- DiffSinger runs in a helper process, as plugins do since M5 step 5, so a crash in the models
  can't take the song down.
- Label builds ONNX Runtime (ORT, the library that runs the models) itself, with its telemetry
  compiled out (`--no_telemetry`).

Same rules as every milestone: each step ends with something to try, lands with tests, and is
pushed on its own branch for the owner to merge. Nothing downloads a voice or a vocoder: the user
points Label at folders he installed.

## Steps

1. **ONNX Runtime, built by Label.** `cmake/onnxruntime` fetches a pinned ORT source release
   (SHA-256 checked, like `cmake/lame`) and builds the CPU library once per machine, outside
   `build/` so a clean rebuild of Label doesn't repeat it (it takes an hour or more and a lot of
   memory: built with few parallel jobs on the laptop). The build fails if telemetry would be
   compiled in. ORT's `LICENSE` and `ThirdPartyNotices.txt` ship next to the library;
   THIRD_PARTY.md gets its row. Linux builds it the same way in WSL; macOS waits for M7 with the
   rest of macOS. Test: a tiny model made for the tests runs and gives the expected numbers.
2. **The voice helper.** `LabelVoiceHost`, a helper process like `LabelPluginHost`: Label sends it
   a phrase's inputs and gets back the audio, through shared memory (the same pattern as plugin
   isolation, reused, not copied). It loads ORT, and loads a voice's models only when a track first
   needs them, freeing them when no track uses the voice. If it crashes, the phrase stays silent,
   the track says so, and the next render starts a fresh helper. Tests: a helper that crashes on
   purpose; the song keeps playing.
3. **Loading a voice.** A DiffSinger voice folder (section 1): `character.yaml`, `dsconfig.yaml`,
   the phoneme list, `dsdict.yaml`, the optional duration/pitch/variance folders, and the vocoder,
   either bundled in the voice or found in a vocoders folder the user sets in Preferences. Needs a
   YAML reader (rapidyaml or yaml-cpp, both MIT). Everything in the folder is treated as untrusted:
   no file name may point outside it, sizes are checked before anything is allocated, every model's
   input and output names and shapes are checked at load. A voice that names a vocoder the user
   doesn't have says which one to install. The voice's info shows the vocoder's licence file.
   project.json gets a migration (a vocal track's voice can be either kind).
4. **From notes to model inputs, in Label's own code** (section 2). Words to phonemes from the
   voice's dictionary, the silence padding, the frame grid with its exact rounding rule, fitting
   predicted phoneme lengths to the notes, sampling Label's lanes onto frames, trimming the padding
   afterwards. All plain C++ with unit tests and no model needed, so most of M6's logic is tested
   on every build.
5. **Singing.** The model chain in the helper: encoder, duration, pitch, variance, acoustic,
   vocoder, each step's result cached on its own so a curve edit doesn't rerun duration and pitch.
   Plugs into the render cache (`engine/vocal/core`) next to the UTAU renderer: the audio thread
   still only plays finished phrases. ORT's own threads are capped so they don't starve the audio
   thread. First thing to try: a DiffSinger voice sings a song.
6. **The Vocal Editor on DiffSinger voices.** The predicted pitch line becomes the automatic line,
   and the pitch pen keeps working (only the edited part is predicted again: `retake`, section 2).
   Volume, Breath, Tension and Gender lanes map onto the voice's energy, breathiness, tension and
   key shift; a Voicing lane is added; lanes the voice doesn't accept are hidden. Phoneme timings
   show above the notes as for UTAU. A draft quality while editing (fewer diffusion steps) and full
   quality on export.
7. **Done-when check and measurements.** The M3 song sung by a DiffSinger voice; render time per
   phrase on the laptop's CPU, draft and full; memory per voice. Golden-audio tests: the models
   start from random noise, so either the noise is seeded for tests or renders are compared within
   a tolerance (decided once we can measure it).

## Progress

## M6 built (6 Dec 2026), waiting for the owner's review

**Done when** (architecture.md: "Adachi Rei DS sings the same project as M3"): the M3 song, made in
Label and sung by Adachi Rei DS v111.1, exported as
`Downloads\LabelOutputFiles\DiffSinger first singing (6 Dec)\Sakura - Adachi Rei DS, sung in Label.wav`.
The owner listened (6 Dec): clean, no breaks or odd noises.

**Step 7, measured on the laptop** (i5-13450HX, 16 GB, CPU only, debug build of Label; ONNX
Runtime itself is Microsoft's release build, so the model times are real):

| | |
|---|---|
| A 4.3 s phrase, draft (6 acoustic / 4 pitch steps) | 2.7 s (pitch 0.7, acoustic 0.75, vocoder 1.25) |
| The same phrase, full (20 / 10 steps) | 6.1-6.4 s (pitch 1.9-2.1, acoustic 2.6, vocoder 1.3) |
| The M3 song's two phrases, first time (helper start + loading the models) | about 20 s |
| The voice helper's memory with Adachi Rei DS loaded | ~1 GB (970 MB peak in RAM, 1.1 GB private) |

The vocoder costs a fixed ~1.25 s per 4 s phrase whatever the quality: the largest share of a draft.

**Golden-audio tests for DiffSinger (decided in step 7):** two renders are never bit-identical: the
pitch and acoustic models contain `RandomNormal` operations with no seed, and ONNX Runtime has no
way to seed them from outside. Measured between renders: the phoneme timing is identical (the
duration model has no randomness), the pitch line differs by 4.6-9.2 cents on average (up to ~80 at
one moment in a transition), the overall loudness by 0.1-1.2 dB, the samples themselves completely.
So DiffSinger's golden check holds a render to its timing exactly, its pitch line within 15 cents on
average and its loudness within 2 dB (about twice what was measured): real breakage (a model given
the wrong input, wrong notes, wrong timing) shows as semitones and many dB. It runs with the user's
own voice (`LABEL_DIAGNOSE_DS=<voice> LABEL_DS_GOLDEN=<folder>`; the first run saves the reference
on that machine), since voices can't be in the repository. Everything else about DiffSinger is
tested on every build with stand-ins (placeholder models through the real helper, a stand-in
singer for the render cache).

**Carried over** (none blocking):
- Our own ONNX Runtime build without telemetry, once the source is back on GitHub (step 1 above;
  Windows' 4 start-up events go away with it).
- Auditions (the note sung while dragging) for DiffSinger voices; a Voicing lane; keeping each
  model's results in the helper so a curve edit doesn't rerun the whole phrase.
- A voice with a variance model, to hear that stage (written to OpenUtau's inputs, unheard).
- macOS for all of it (M7), and Linux runs of the new code (not built since step 2).
- Memory: each loaded DiffSinger voice costs ~1 GB in the helper; freeing voices no track uses
  (the plan's "load when needed, free when unused") is only per helper restart today.

**Step 6 built 6 Dec 2026** (branch `pc/m6-step6-editor`): the Vocal Editor on DiffSinger voices.

- **Drafts while editing, full quality on export.** Draft = 6 acoustic and 4 pitch steps (a 4.3 s
  phrase in 2.6 s, faster than real time), full = 20 and 10. Quality is not part of a phrase's cache
  key: each finished phrase remembers its quality; an export asks for full
  (`VocalEngine::setRenderQuality`), waits only for full renders (up to 10 minutes) while the drafts
  keep playing, and afterwards the full renders stay. A worse render never replaces a better one.
- **Variance model** for voices that have one (energy, breathiness, voicing, tension predicted from
  the pitch line, Label's lanes added on top). Written from OpenUtau's inputs; not heard yet, since
  Adachi Rei DS has no variance model.
- **Volume lane** on a voice without an energy curve is plain gain (-12 dB came out -11.7 dB).
- **Lanes the voice can't use are hidden** (Adachi Rei DS: Volume, Gender, Velocity).
- **Auto pitch** is the pitch model's expressiveness on DiffSinger voices; the inspector says so.
- Checked in the app: the pitch line from the voice's pitch model, phonemes above the notes, the
  waveform, the lane tabs.
- Not done: auditions while dragging a note (a DiffSinger phrase takes seconds, so it would lag);
  a Voicing lane (no voice here uses voicing); keeping each model's results in the helper (a curve
  edit reruns the whole phrase, a few seconds as a draft).
- Tests: render quality with a stand-in singer (exact), the Volume lane on the real voice, lanes in
  the e2e. Unit 163/163; e2e DiffSinger 18/18, vocal 27/27, M4 editor 45/45, piano roll 9/9,
  export 19/19.

**Step 5 built 6 Dec 2026** (branch `pc/m6-step5-singing`): **DiffSinger voices sing in Label.**

- `engine/voicehost/Singer`: the model chain in the helper (phonemes, duration fitted to the notes,
  frame grid, pitch model or steps plus the pitch lane, acoustic, vocoder), on step 4's inputs. Each
  model gets only the inputs it asks for; one Label doesn't make yet is an error naming it.
  Speaker embeddings, language ids, Gender as key shift, speed, both kinds of diffusion settings,
  mel-base conversion. The helper's `sing` request returns audio, pitch lines and phoneme timings.
- `engine/vocal/core/PhraseSinger`: the render cache (TrackRenderer) now takes a "phrase singer":
  a UTAU voicebank (unchanged) or a DiffSinger voice (asks the helper). Pitch lines are resampled to
  Label's 5 ms frames; a consonant is shown under the note whose vowel follows it.
- A phrase that can't be sung (the helper crashed, a model failed) is silent, counts as done (an
  export doesn't wait forever), shows **Couldn't sing** with the reason, and is tried again after
  10 s. The header shows Rendering n/m and missing lyrics as for UTAU.
- The vocoders folder reaches the engine at start and whenever it changes (`VocalEngine::
  setVocodersFolder`).
- **Heard on the laptop with Adachi Rei DS v111.1** (tigermeat; downloaded at the owner's request
  after checking its terms and scanning it, `Downloads\Voicebanks\足立レイ DS v111.1`): the M3 song
  made in Label and exported, `Downloads\LabelOutputFiles\DiffSinger first singing (6 Dec)`.
  Measured: on pitch (A4 441 Hz, B4 495 Hz), clean (periodicity 0.98), vowels exactly on the notes.
  Speed on the CPU: a 4.3 s phrase in 2.2 s at draft quality, about 4-6 s at full quality.
- Not yet: auditions (the note sung while dragging) for DiffSinger voices; draft quality while
  editing and full on export (step 6); per-model result caching inside the helper (a curve edit
  reruns the whole chain for that phrase); the variance model (no voice here to test it with).
- Tests: the failure path end to end through the helper (placeholder models: silent, problem
  reported), pitch-line resampling, and opt-in checks with a real voice
  (`LABEL_DIAGNOSE_DS=<voice>`: the helper sings, and a vocal track sings through the render cache).
  Unit 162/162; e2e DiffSinger 17/17, vocal 27/27, M3 song 10/10.

**Step 1, changed by the owner (6 Dec 2026): Microsoft's official ONNX Runtime for now.** The
source repository (github.com/microsoft/onnxruntime) and about a dozen related Microsoft
repositories have returned 404 since about 17 November 2026 (checked from the PC and from outside
the owner's network; public thread: onnx/onnx issue 8842; no explanation from Microsoft). Building
ORT ourselves isn't possible until it returns, so the owner chose the plan's fallback:

- `cmake/onnxruntime` fetches NuGet's `Microsoft.ML.OnnxRuntime` 1.32.0 (published 13 Nov 2026,
  before the repositories vanished; it matched NuGet's own SHA-512 and is pinned by SHA-256), and
  unpacks the headers, this platform's library and its notices. Only `LabelVoiceHost` links it;
  `onnxruntime.dll` (or `libonnxruntime.so.1`, `libonnxruntime.1.dylib`) ships next to it with
  `ONNXRuntime-LICENSE.txt` and `ONNXRuntime-ThirdPartyNotices.txt`.
- `engine/voicehost/Onnx`: the helper runs models (`run`, `forget`, `onnx` requests). Telemetry is
  switched off every way ORT offers: `ORT_DISABLE_TELEMETRY=1` (set by Label before it starts the
  helper and by the helper first thing), ORT loaded late (`ORT_API_MANUAL_INIT`, and delay-loaded
  on Windows), then `DisableTelemetryEvents`.
- **What was measured on the laptop (6 Dec 2026), so the owner knows exactly what is left:**
  - The Windows library doesn't use Microsoft's network uploader (1DS) at all and doesn't read
    `ORT_DISABLE_TELEMETRY`; it reports through Windows' own event tracing (ETW, provider
    Microsoft.ML.ONNXRuntime, in Microsoft's telemetry group). The Linux and macOS libraries use
    1DS and do read the variable, which stops their uploader (per Microsoft's Privacy.md).
  - Network: the helper made no connection at all (TCP or UDP) and no telemetry name lookups while
    running a model 264 times in 15 s.
  - ETW, recorded while the helper ran a model 287 times: **4 events, all while ORT starts** (inside
    the call that creates its environment, before `DisableTelemetryEvents` can run): ProcessInfo (ORT
    version, CPU model, core count, total RAM, debugger attached), DriverInfo (GPU names and driver
    versions), and two "CPU provider registered" events. **None after that.** No model, voice,
    lyric or file data. Whether Windows uploads them follows the user's Windows diagnostic data
    setting. Nothing in Label can stop these four with Microsoft's build; our own build
    (`--no_telemetry`) removes Microsoft's telemetry setup on Windows too, per Privacy.md.
  - How to repeat it: `LabelTests -tc="voice helper: (watch)*" --no-skip` keeps a helper running
    models for 15 s; watch its connections, or record the provider
    {3a26b1ff-7484-7484-7484-15261f42614d} with `logman` (admin).
- **When the source is back:** replace `cmake/onnxruntime` with our own `--no_telemetry` build of the
  same version (Microsoft's official 1.32.0 was built from commit `fab30a4...`, per the build info
  inside its DLL: a way to check a source copy is the real one). The helper's code doesn't change.
- Tests: `tests/fixtures/onnx/add-mul.onnx` (246 bytes, written by `tools/onnx/make-test-model.py`
  without the onnx package); `VoiceHostTests.cpp` runs it (float and int64), checks the telemetry
  switches in the helper, and checks wrong inputs are refused with a reason. Unit 158/158.

**Step 2 built 6 Dec 2026** (branch `pc/m6-step2-voice-host`). The voice helper:

- `LabelVoiceHost` (`engine/voicehost/HostMain.cpp`): a console program with no window, shipped next
  to Label (and the tests) by `label_ship_voice_host`. Quick requests are answered on the pipe's
  thread, work runs on a job thread, so a stuck model never stops the pipe answering. It ends when
  Label goes away (after 3 s even if a model is stuck), and a crash writes
  `%APPDATA%\Label\Crashes\voice-helper-*.txt` like the plugin helper.
- `VoiceHost` (`engine/voicehost/VoiceHost.h`), owned by `VocalEngine`: starts the helper on the
  first request, takes requests from any number of worker threads, and when the helper crashes or
  doesn't answer in time fails those requests with a message and starts a fresh helper next time.
  Nothing starts until a DiffSinger track sings (step 5).
- Requests so far: hello, echo, load/unload a voice (the step 3 loader, inside the helper), and
  crash/hang for tests. Step 5 adds `sing`.
- **Pipe, not shared memory** (a change from the plan): nothing of the voice helper touches the
  audio thread (phrases render on worker threads into the render cache), so plain messages are
  enough, and measured fast: 8 MB there and back in ~46 ms on the laptop (debug build).
- Tests: `tests/unit/VoiceHostTests.cpp` (7 cases: start, 8 MB round trip, 8 threads at once, a
  crash, a stuck request that doesn't block others and is replaced, voices loaded and unloaded,
  a missing helper). Breaking the pipe-thread rule on purpose made the stuck-request test fail.
  Unit 156/156; e2e vocal 27/27, DiffSinger 17/17. "The song keeps playing while the helper
  crashes" is checked in step 5, when the helper sings.

**Step 3 built 6 Dec 2026** (branch `pc/m6-step3-voice`). Loading a voice and finding its vocoder:

- `engine/vocal/diffsinger/Voice` reads the voice folder (character.yaml, dsconfig.yaml, phoneme
  lists, dsdict.yaml or dsdict-<language>.yaml, languages, speaker embeddings, the dsdur/dspitch/
  dsvariance predictors) and refuses names that leave the folder, oversized files and numbers out of
  range. A voice whose acoustic model needs a curve its predictors don't make is refused at load.
- `findVocoder`: the voice's own dsvocoder/ first, else the vocoder its dsconfig.yaml names, from
  the user's vocoders folder; a missing one says which to install. `mismatch` catches a vocoder made
  for other audio settings.
- YAML through rapidyaml 0.16.0 (MIT, `cmake/rapidyaml`, SHA-256 checked): anchors and aliases are
  refused, nesting capped, errors quiet. rapidyaml and Label's wrapper are one library that passes
  nothing on, so linking it doesn't recompile JUCE and Tracktion inside the targets.
- The app: `VocalEngine::isDiffSinger` / `getDiffSingerVoice` (cached, reloaded when dsconfig.yaml
  changes), the voice chooser takes either kind, the track header shows the voice and either
  **Needs vocoder…** (a button to choose the vocoders folder; the setting is `vocodersFolder`) or
  **DiffSinger · Can't sing yet**. A DiffSinger track is silent until step 5.
- **No project.json change:** a vocal track already keeps its voice as a folder path, and the kind
  is read from the folder itself, so the planned migration wasn't needed.
- **The vocoders folder is set from the track header, not a Preferences page:** Label has no
  general Preferences page yet, and the header is where the problem shows. Easy to move later.
- Not yet: checking each model's inputs and outputs (needs ONNX Runtime: step 5).
- Tests: `tests/unit/DiffSingerVoiceTests.cpp` (11 cases), `tests/e2e/diffsinger-voice-test.mjs`
  (17 checks, in run-all). Unit 149/149, UI 23/23, e2e vocal-test 27/27 (UTAU unchanged).

**Step 4 built 6 Dec 2026** (branch `pc/m6-step4-inputs`), done before steps 1 to 3 because it
needs no model and little memory while the owner works on the PC. `engine/vocal/diffsinger/Inputs`
(Label's own code, written from the rules OpenUtau follows, read at its commit `08222cb`):

- `phonemize`: words from the voice's dictionary, or a lyric typed as phonemes ("k a"); "+" notes
  continue a word; each vowel (or the glide of "kwa") starts a note; a word the voice can't sing is
  reported and sung as silence. Multi-language voices find "en/aa" for "aa".
- `durationInputs`, `fitTimings`, `defaultLengths`: the duration model's inputs, then its lengths
  fitted so every vowel starts on its note; without a duration model, consonants get 60 ms.
- `frameGrid`, `toFrames`: 8 frames of silence either side, a silence in any gap, and lengths to
  frames by rounding the running total, half to even (exact ties are pinned by a test).
- `wordDivisions`, `noteInputs`: what the pitch and variance encoders and the pitch model read.
- `pitchLine`, `toHz`, `applyUserOffsets`, `keyShift`: Label's lanes on the frame grid.
- Tests: `tests/unit/DiffSingerInputsTests.cpp`, 17 cases. Two rules were checked by breaking
  them on purpose (the rounding, the consonant pitch): the tests failed, as they should.

Nothing to try by ear yet: this code runs in the app once step 5 sings. Choices made here that the
owner may want to change (all easy to change later):

1. **Volume lane = the voice's energy curve** (a louder, brighter singer), added to what the
   variance model predicts, as the plan says. A voice without an energy curve would need Volume as
   a plain gain instead: decided in step 5.
2. **Gender lane:** ±1 = 3 semitones of formant shift, the same as on UTAU voices, capped at the
   range the voice was trained for.
3. **Breath ±1 = ±12 dB, Tension ±1 = ±5** (OpenUtau's scale at ±100).
4. **Without a pitch model** the pitch line is plain steps, a consonant at the pitch of the vowel
   after it. Glides and vibrato for such voices could reuse Label's automatic UTAU line (step 6).

## Risks

- **The ORT build on the laptop.** Long, and it ran out of memory with full parallel builds before
  (Label's own build uses `-m:1`). If it can't finish there, the fallback is Microsoft's package
  with telemetry switched off at run time (`ORT_DISABLE_TELEMETRY=1` in the helper only, plus
  `DisableTelemetryEvents`), until our build works. That fallback would be the owner's call.
- **Speed on the CPU.** Unknown until step 5 runs. Draft quality while editing is the main answer;
  GPU options are listed in section 6 of the design note for later.
- **Test models.** Real voices can't go in the repo, so the tests use tiny models made for them
  (generated by a script in `tools/`, which needs Python's `onnx` package, Apache 2.0, only when
  someone regenerates them). They check the plumbing, not the sound. The sound is checked by ear
  with the owner's voice.

## What the owner needs to do

- Download a DiffSinger voice and its vocoder himself (we never download voices). The vocoders most
  voices use (OpenVPI's NSF-HiFiGAN) are CC BY-NC-SA 4.0: free for non-commercial use.
