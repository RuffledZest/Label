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
