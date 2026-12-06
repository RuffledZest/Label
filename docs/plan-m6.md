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
