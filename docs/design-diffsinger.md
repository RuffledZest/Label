# DiffSinger voices: design note (M6)

Started 28 Nov 2026 by the cloud agent (Claude Duet), research only. Nothing here is built. This
note grows a section per run; the questions for the owner come at the end, once the research is in.

**Sources so far:** OpenUtau's DiffSinger loader and renderer (`OpenUtau.Core/DiffSinger`, mainly
`DiffSingerRenderer.cs`, `DiffSingerBasePhonemizer.cs`, `DiffSingerPitch.cs`,
`DiffSingerVariance.cs` and `DiffSingerUtils.cs`, plus `OpenUtau.Core/Classic/VoicebankLoader.cs`;
MIT licence, read at commit `08222cb`, 15 Nov 2026). For section 3, OpenUtau's runner setup
(`OpenUtau.Core/Util/Onnx.cs` and the package list in `OpenUtau.Core/OpenUtau.Core.csproj`, read
at commit `ca71a3d`, 28 Nov 2026), and ONNX Runtime's own documentation pages for the DirectML and
CoreML execution providers and for installing, plus Microsoft's DirectML overview (read 30 Nov
2026). Checked again on 1 Dec 2026 against ORT's published packages (NuGet's
`Microsoft.ML.OnnxRuntime` 1.32.0 and PyPI's `onnxruntime` 1.32.0) and, for section 4, the licence
files inside `Microsoft.ML.OnnxRuntime` 1.32.0 and `Microsoft.AI.DirectML` 1.15.4. On 2 Dec 2026,
for vocoders: OpenVPI's vocoder release notes (github.com/openvpi/vocoders, releases page), a copy
of the original NSF-HiFiGAN's `NOTICE.txt` on Hugging Face, and the pages of two community vocoders
(HiFiPLN on GitHub, LoFiVocoder on Hugging Face). On 3 Dec 2026, for section 6: ONNX Runtime's
pages for the WebGPU, OpenVINO and CUDA execution providers, and GStreamer's issue #3206 on ORT's
telemetry. On 4 Dec 2026, ORT's own `Privacy.md`, read from inside the official `onnxruntime`
1.32.0 package on PyPI (and compared with the one in 1.23.2).
Label learns the *file format* from it, the way OpenUtau users' voicebank folders are laid out, so
that the same folders load in Label without conversion (feature-spec.md, "Compatibility goal"). No
code is copied; Label's loader will be written from this description.

## Status of this note

| Section | State |
|---|---|
| 1. What a DiffSinger voicebank is (files and models) | Written 28 Nov |
| 2. How a phrase becomes audio (the model chain, inputs and outputs) | Written 29 Nov |
| 3. ONNX Runtime: Windows (CPU, DirectML), macOS, Linux | Written 30 Nov, corrected 1 Dec |
| 4. Licences: ONNX Runtime, vocoders, voicebanks' own terms | ONNX Runtime and DirectML 1 Dec, vocoders 2 Dec, ORT privacy terms 4 Dec; voicebanks next |
| 5. How it fits Label's render cache (`engine/vocal/core`) | Started 5 Dec: the cache today; what is tied to UTAU 6 Dec |
| 6. The owner's decisions, and GPU options for later | Decisions recorded 3 Dec, telemetry confirmed and decided 4 Dec; more questions may follow section 5 |

---

## 1. What a DiffSinger voicebank is

### The idea in plain terms

A UTAU voicebank is a folder of recordings: Label cuts, stretches and joins them. A DiffSinger
voicebank has no recordings at all. It is a set of trained neural networks, saved as ONNX files
(a standard format for running a trained model on any machine). Given phonemes, their timings and
a pitch curve, the networks *predict* what the singer's voice would sound like, frame by frame,
and a last network (the vocoder) turns that prediction into audio.

So where UTAU rendering is "find the right recording and bend it", DiffSinger rendering is "run
four or five models in a row". It is slower per phrase and wants a GPU for comfort, but it sings
any phoneme sequence smoothly, including English from an English-trained voice.

### The models, in the order they run

| Model | What it does | Required? |
|---|---|---|
| **Linguistic encoder** | Turns phonemes (and, for some models, word boundaries) into numbers the next models read. Each predictor below has its own. | Yes, inside each predictor |
| **Duration** (`dsdur/`) | Decides how long each phoneme lasts inside a note: how early a consonant starts before the beat, how long the vowel holds. | Optional; without it phonemes get fixed lengths |
| **Pitch** (`dspitch/`) | Draws a natural pitch line over the notes: scoops, overshoot, vibrato. Like Label's automatic pitch line in M4, but learned from the singer. | Optional; without it the pitch line is built from the notes |
| **Variance** (`dsvariance/`) | Predicts expression curves: energy, breathiness, and on newer models voicing and tension. These map naturally onto Label's existing Volume/Breath/Tension lanes. | Optional |
| **Acoustic** (root folder) | The voice itself. Takes phonemes with timings, the pitch line and the curves, and outputs a mel spectrogram (a picture of the sound: energy per frequency band per frame). | Yes |
| **Vocoder** | Turns the mel spectrogram plus the pitch line into audio samples. Usually an NSF-HiFiGAN model, 44.1 kHz. | Yes |

The duration, pitch and variance models together are what OpenUtau calls the "variance" side; a
voicebank can ship any of them. The acoustic model and a vocoder are the minimum.

### The folder

A voicebank as OpenUtau users install it (names relative to the voicebank folder):

```
<voice>/
  character.yaml         name, author, image, and "singer_type: diffsinger"
  dsconfig.yaml          settings for the acoustic model (below)
  acoustic.onnx          the acoustic model (name given in dsconfig.yaml)
  phonemes.txt           the acoustic model's phoneme list: one per line, line number = id
                         (a .json map of phoneme -> id is also accepted)
  languages.json         only for multi-language models: language -> id
  <speaker>.emb          only for multi-speaker models: one embedding file per voice colour
  dsdur/                 optional duration predictor: its own dsconfig.yaml, linguistic and
                         duration .onnx files, phonemes list, and dsdict.yaml (word -> phonemes)
  dspitch/               optional pitch predictor, laid out the same way
  dsvariance/            optional variance predictor, laid out the same way
  dsvocoder/             optional bundled vocoder: vocoder.yaml + its .onnx
```

How OpenUtau decides a folder is a DiffSinger voice: `character.yaml` says
`singer_type: diffsinger`; older voices without that line are recognised by a `dsconfig.yaml` in
the folder. Label's voice library can use the same two checks.

**The pronunciation dictionary** (`dsdict.yaml`, or a per-language `dsdict-en.yaml` and so on)
maps words to the voicebank's phonemes and marks each phoneme as a vowel or consonant. It plays the
role that the CMU dictionary plays for Label's English today, but it belongs to the voicebank, so
each voice can use its own phoneme set.

### The vocoder is often not in the voicebank

Many voicebanks name a vocoder instead of shipping one: `dsconfig.yaml` says `vocoder:
nsf_hifigan` (or another name), and the user installs that vocoder once, separately, as an
OpenUtau "dependency". OpenUtau looks for it in this order: the voicebank's own `dsvocoder/`, then
the named dependency, then a default it knows about. A vocoder folder holds `vocoder.yaml`
(sample rate, hop size, mel settings, model file name) and the `.onnx` file.

For Label this means a second kind of user-supplied file, besides voices: **vocoders**. Under the
"never download voices" rule they are user-supplied too, and their licences differ from the
voices' (section 4). The Preferences need a vocoders folder, and a voice that names a missing
vocoder should say exactly which one to install, rather than fail silently.

### `dsconfig.yaml`, the settings that matter to Label

Grouped by what Label would do with them:

- **Which files:** `acoustic`, `phonemes`, `languages`, `vocoder`, `speakers` (the list of
  embedding files, for voices with several colours; a subbank picks one, as in UTAU's prefix map).
- **Which curves the voice accepts:** `use_key_shift_embed` (OpenUtau drives it with the Gender
  curve), `use_speed_embed` (velocity), `use_energy_embed`, `use_breathiness_embed`,
  `use_voicing_embed`, `use_tension_embed`. Label's lanes would show only the curves a voice
  accepts. `augmentation_args.random_pitch_shifting.range` limits how far the key shift may go.
- **How deep to render:** `use_variable_depth` (older name `use_shallow_diffusion`), `max_depth`,
  `use_continuous_acceleration`. The acoustic model is a *diffusion* model: it refines the sound in
  steps, and fewer steps render faster with slightly less detail. This is the quality/speed knob a
  "draft while editing, full quality on export" mode would use (section 5).
- **Audio settings that must match the vocoder:** `sample_rate` (44100), `hop_size` (512 samples,
  so one frame is about 11.6 ms), `win_size`, `fft_size`, `num_mel_bins` (128), `mel_fmin`,
  `mel_fmax`, `mel_base`, `mel_scale`. If these disagree with the vocoder's `vocoder.yaml`, the
  output is noise; Label should check them when a voice loads and show a clear error.
- **For the predictors** (in their own folders' `dsconfig.yaml`): `dur`, `pitch`, `variance`,
  `linguistic` (model files), `predict_dur` and `dur_type` (whether durations come per phoneme or
  per word), `predict_energy` / `predict_breathiness` / `predict_voicing` / `predict_tension`,
  `use_expr`, `use_note_rest`, `use_lang_id`.

### What this means for Label (first conclusions)

1. **Loading needs a YAML reader in C++.** Label has none today. A small, permissively licensed
   one (candidates for section 4: yaml-cpp, MIT; rapidyaml, MIT) would be a new dependency, so it
   goes through the licence check.
2. **A voice is four or five models, not one.** Each one loaded into ONNX Runtime costs memory
   (tens to hundreds of MB). Load them when a vocal track first needs them, and free them when no
   track uses the voice, rather than at app start.
3. **Every setting above is untrusted input.** A voicebank folder comes from the internet, so its
   YAML and file names must not reach outside the folder (`../` in a file name) and sizes must be
   range-checked before anything is allocated. OpenUtau caps `num_mel_bins` at 255 for the same
   reason.
4. **Label's existing lanes map well:** Volume ↔ energy, Breath ↔ breathiness, Tension ↔ tension,
   Gender ↔ key shift. Voicing has no lane yet.
5. **The voice library gains a third kind** after UTAU banks: DiffSinger voices, plus vocoders as a
   separate install. The UI for this is the owner's call (section 6).

---

## 2. How a phrase becomes audio

### The chain in plain terms

DiffSinger renders one phrase at a time, the same unit Label already renders and caches
(`splitPhrases` in `engine/vocal/core/VocalNotes.h`). For one phrase the models run in this order,
each feeding the next:

```
notes + lyrics
  -> phonemes (dictionary)                      text, no model
  -> [duration]  how long each phoneme lasts    optional model
  -> [pitch]     the pitch line, per frame      optional model
  -> [variance]  energy, breath, voicing,       optional model
                 tension, per frame
  -> acoustic    mel spectrogram, per frame     required
  -> vocoder     audio samples                  required
```

Everything after the duration step works in **frames**: with the usual settings one frame is
512 samples at 44.1 kHz, about 11.6 ms. A 4-second phrase is about 345 frames. Each model's inputs
are small arrays (one number per phoneme, or one per frame); the expensive part is inside the
models, not in preparing their inputs.

Every array is passed with a leading "batch" size of 1 (shape `[1, n]`), because the models were
exported for batches; Label always sends one phrase.

### Padding and the frame grid

Before anything runs, the phrase is padded with silence: a phoneme `SP` (silence) of 8 frames
before the first phoneme and 8 frames after the last, and an `SP` for any gap between phonemes.
The models were trained on audio with silence around each phrase, so they sing the start and end
cleanly only with this padding. The rendered audio is therefore about 93 ms longer at each end than
the notes, and Label must trim it (or place it 93 ms early) when it puts the phrase on the
timeline.

Phoneme lengths are turned into frame counts by rounding the *running total*, not each phoneme on
its own: frame boundary = round(total ms so far / frame ms + 0.5). Rounding each phoneme separately
would let small errors add up over a long phrase, so that the end of the phrase drifts against the
beat. This rule matters because the models were trained with it; Label must use exactly the same
rounding, and it is the kind of detail a unit test should pin down.

### Step by step

**1. Phonemes.** The lyric of each note is looked up in the voicebank's `dsdict.yaml` (section 1)
to get its phonemes, and each phoneme is turned into a number with `phonemes.txt`. A word's
consonants before its vowel are sung before the note starts (as with UTAU's preutterance), and the
vowel lands on the note; a word over several notes spreads its vowels across them. A phoneme the
voice doesn't know is reported as an unrecognised lyric rather than sung. This is a Label-side
step, no model.

**2. Linguistic encoder** (one inside each of the duration, pitch and variance folders). Inputs:
`tokens` (phoneme numbers), `word_div` (how many phonemes each word has), `word_dur` (each word's
length in frames, from the notes), and `languages` for multi-language voices. Output:
`encoder_out`, a block of numbers per phoneme that the predictor in the same folder reads, plus
`x_masks`. Each predictor has its own encoder, so it runs up to three times per phrase; they are
small and fast.

**3. Duration** (`dsdur/`, optional). Inputs: `encoder_out`, `x_masks`, `ph_midi` (each phoneme's
note number), for newer models `word_div` and `word_dur` too, and `spk_embed` for multi-speaker
voices. Output: a length in frames for every phoneme. These lengths are *suggestions*: OpenUtau
then fits them to the notes. It groups the phonemes from one note's vowel to the next note's vowel
(so the consonants of "blind" belong to the end of the note before it), and stretches each group
so that every vowel starts exactly on its note. In a consonant-glide-vowel syllable ("kwa") the
glide lands on the note instead of the vowel. The consonants before the phrase's first vowel keep
their predicted length and simply start before the first note. Without a duration model, Label
would use fixed lengths, as it does for UTAU today.

The result of this step is ordinary phoneme timing, which Label's vocal editor already shows above
the notes (M4). It should be computed once per phrase and kept, because steps 4 to 6 depend on it
and the user may want to drag a phoneme boundary afterwards (an edit OpenUtau allows).

**4. Pitch** (`dspitch/`, optional). Inputs: `encoder_out`, `note_midi` (each note's pitch, a
decimal note number), `note_dur` (each note's length in frames), `ph_dur` (from step 3), `pitch`
(a pitch line per frame, as note numbers), `retake` (per frame: true where the model should draw
a new line, false where it must keep the given one), for some models `note_rest` (which notes are
rests) and `expr` (how expressive, 0 to 1, per frame), and the diffusion settings (below). Output:
a pitch line, one note number per frame.

`retake` is the useful part for an editor: when the user changes one note, only that note's frames
are retaken and the rest of the line stays as it was, so the phrase doesn't change everywhere. It
is how Label's pitch pen (M4) could keep working on a DiffSinger voice: the predicted line plays
the role of the "automatic line", and the user's curve is stored relative to it, as today.

**5. Variance** (`dsvariance/`, optional). Inputs: `encoder_out`, `ph_dur`, `pitch` (the final
line from step 4 plus the user's edits), one zero-filled curve per predicted parameter (`energy`,
`breathiness`, `voicing`, `tension`), a `retake` mask for each, the diffusion settings, and
`spk_embed`. Outputs: `energy_pred`, `breathiness_pred`, `voicing_pred`, `tension_pred`, one value
per frame each. It runs after pitch because a voice sings louder and brighter on high notes.

The user's lane is then *added* to the prediction, not used instead of it, and clamped: energy,
breathiness and voicing to -96..0 (decibels), tension to -10..10. This matches how Label's lanes
already work: a lane at its centre means "as the voice would sing it".

**6. Acoustic** (root folder, required). Inputs:
- `tokens` and `durations`: the padded phonemes and their lengths in frames;
- `f0`: the pitch line as a frequency in Hz per frame (note number converted);
- whichever curves the voice accepts (section 1): `energy`, `breathiness`, `voicing`, `tension`
  from step 5, `gender` (from Label's Gender lane, scaled to the range in
  `augmentation_args.random_pitch_shifting.range`), `velocity` (consonant speed, 1 = as recorded),
  `spk_embed` per frame, `languages` per phoneme;
- the diffusion settings.

Output: `mel`, a spectrogram of shape `[1, frames, mel bins]` (usually 128 bins).

If the voice accepts curves but has no variance model, OpenUtau stops with an error; Label should
check this when the voice loads, not mid-render.

**7. Vocoder** (required). Inputs: `mel` from step 6 and `f0` from step 6 (the same pitch line).
Output: `waveform`, shape `[1, samples]`, at the vocoder's sample rate. OpenUtau resamples to
44.1 kHz if the vocoder uses another rate; Label would resample to the song's rate, as it does for
UTAU renders today. If the voice's `mel_base` (10 or e) differs from the vocoder's, the mel values
are multiplied by a constant (2.30259 or 0.434294) first; every other mel setting must match
exactly (section 1).

### Diffusion settings: the speed and quality knob

The acoustic, pitch and variance models are *diffusion* models: they start from noise and refine
it in steps. Two numbers control the cost:

- **steps**: how many refinement steps. Fewer steps render faster with less detail. OpenUtau's
  defaults are user preferences, and pitch and variance have their own.
- **depth** (acoustic only, voices with `use_variable_depth`): how far back into the noise the
  acoustic model starts, from 0 to the voice's `max_depth`. A shallower start is faster.

Older models take these as `speedup` (skip this many of the model's 1,000 internal steps) instead
of `steps`/`depth`; `use_continuous_acceleration` in `dsconfig.yaml` says which. For `speedup`,
OpenUtau picks the largest whole number at most 1000/steps that divides 1,000 evenly.

For Label this is the natural "draft while editing, full quality on export" switch: a phrase
rendered with few steps plays within moments of an edit, and the export renders every phrase again
at full quality. Both renders are cached under different keys, which OpenUtau already does by
putting depth and steps in its cache file name.

Diffusion also starts from random noise, so the same phrase can come out slightly differently
twice. Label's golden-audio tests need identical output; section 5 has to settle whether the noise
can be seeded (fixed) for tests, or whether DiffSinger renders are compared with a tolerance
instead of bit for bit.

### What OpenUtau caches

OpenUtau keeps the output of each model run on disk, keyed by a hash of the model file and all of
its inputs. So an edit to one note's vibrato reruns only the acoustic model and the vocoder for that
phrase, and an undo finds every result already cached. A model run holds a per-voice lock, so two
phrases of the same voice never run at once in the same model session. Section 5 looks at doing the
same inside Label's render cache.

### What this means for Label

1. **Most of the work is in Label's own code, not the models.** Splitting into words and phonemes,
   padding, frame rounding, stretching durations to the notes, sampling Label's lanes onto the
   frame grid, and trimming the padding are all plain C++ that unit tests can check without
   loading a model.
2. **A DiffSinger render is a pipeline of up to five model runs per phrase.** Each step's result
   should be cached separately, so that editing a curve doesn't rerun duration and pitch.
3. **The existing editor maps on well.** Phoneme timing (step 3), the automatic pitch line plus the
   pen (step 4 with `retake`), and the Volume/Breath/Tension/Gender lanes as offsets (steps 5 and
   6) are all things the M4 editor already shows for UTAU voices.
4. **Two new things need a decision later:** a draft-quality mode while editing (diffusion steps),
   and how golden-audio tests treat output that starts from random noise.
5. **Inputs and outputs must be checked by name and shape.** OpenUtau checks that each model has
   the inputs it is about to send and that the vocoder's output has the expected shape. Label
   should do the same, because a voicebank can contain any ONNX file under the expected name.

---

## 3. ONNX Runtime on Windows, macOS and Linux

### What ONNX Runtime is, in plain terms

ONNX Runtime (ORT) is Microsoft's open-source library for running ONNX models. Label would call
it from C++ through its C/C++ API: load a model file into a *session*, then call `Run` on the
session with named input arrays and get named output arrays back (the inputs and outputs listed
in section 2). Each of a voice's four or five models is its own session.

ORT does the maths on the CPU by default. To use a graphics card it needs an *execution provider*
(EP): a plug-in layer that hands parts of the model to a GPU API (DirectML or Windows ML on
Windows, CoreML or WebGPU on the Mac, CUDA on NVIDIA cards). An EP that can't run a piece of a
model leaves that piece on the CPU, so a model always runs, just slower.

Versions: ORT releases roughly every one to two months. 1.30.0 came out on 10 Sep 2026, 1.31.0 on
9 Oct and 1.32.0 on 13 Nov (the newest on NuGet and PyPI on 1 Dec 2026), and OpenUtau already
ships 1.31 on the Mac. Label would pin one exact version, as it does for every other dependency.

### Windows: CPU first, DirectML for the GPU, with care

- **CPU.** The plain Windows build of ORT is a single `onnxruntime.dll` next to `Label.exe` (plus
  the Visual C++ 2019+ runtime, which Label already needs). This works on every PC and is the
  safe default. CPU is the first runner OpenUtau offers on every platform; it is slower than a
  GPU, but a render cache and fewer diffusion steps while editing (section 2) soften that.
- **DirectML** is the GPU path that works on any DirectX 12 card (NVIDIA, AMD and Intel, including
  laptop integrated graphics). It is a separate ORT build (published as the
  `Microsoft.ML.OnnxRuntime.DirectML` NuGet package, which also contains the C/C++ headers and
  DLLs) plus Microsoft's `DirectML.dll`. Three facts shape how Label would use it:
  1. **It is frozen.** ORT's docs and Microsoft's DirectML page both say DirectML "is in
     sustained engineering": still supported, but new work has moved to **Windows ML** (below).
     OpenUtau's package list says 1.24.4 was the last DirectML release.
  2. **It has stricter rules than the CPU.** Per ORT's docs, a DirectML session must turn off the
     "memory pattern" optimisation and parallel execution (`DisableMemPattern`, sequential
     execution mode), and **only one thread may call `Run` on a session at a time**. Different
     sessions may run in parallel.
  3. **It crashed OpenUtau.** OpenUtau pins DirectML 1.23.0 because, by its own notes, the 1.24
     build "can kill the process natively" while a session is being created, and overlapping
     session creation, `Run` and freeing crash it too. OpenUtau now takes one process-wide lock
     around every DirectML create, run and free, and falls back to the CPU when DirectML refuses
     a model. Label would need the same lock and fallback.
- **Windows ML** (`Microsoft.AI.MachineLearning`) is Microsoft's recommended replacement. It sits
  on top of ORT and can still use DirectML underneath, but it is a larger Windows App SDK
  dependency, and which Windows versions it supports, and how Label's CMake build would consume
  it, were not checked in this run. It is worth a separate look before M6 starts, not a choice to
  make now.
- **A Windows trap to remember:** Windows itself can carry a different `onnxruntime.dll` of its
  own. Label must load the copy next to `Label.exe`, not whatever the DLL search finds first; the
  build should check the loaded version string (`OrtGetApiBase()->GetVersionString()`) at start
  and refuse to use a mismatch. This is real, not theoretical: on the owner's PC (Windows 11, read
  by the owner's PC session on 1 Dec 2026, not by this agent), `C:\Windows\System32\onnxruntime.dll`
  is ORT **1.17**, built by Microsoft as part of Windows and replaced by Windows Update whenever it
  likes. Label can't choose that copy's version or count on it being there, so it must load its own
  copy by full path, never by name.

### macOS: CPU first; the GPU path is in flux

- **CPU** on Apple Silicon, which is fast enough that this is a reasonable default. **Intel Macs
  are a gap:** ORT 1.32.0's official prebuilt files have no Intel Mac build. The NuGet package
  carries only `osx-arm64`, and PyPI's Mac wheels are arm64 only and need macOS 14 or newer
  (checked 1 Dec 2026). So DiffSinger on an Intel Mac would mean building ORT from source or
  leaving DiffSinger off there; UTAU voices are unaffected. Section 6 asks whether Intel Macs
  matter.
- **CoreML** is the EP built into ORT's macOS arm64 packages. It needs macOS 10.15+ (macOS 12+ for
  the newer `MLProgram` format, which is the one to use). Two limits matter for DiffSinger:
  CoreML works best with fixed input sizes, and every DiffSinger input changes length with the
  phrase (section 2), so ORT's docs warn that dynamic shapes may run slower; and CoreML's own
  cache of compiled models (`ModelCacheDirectory`) is never cleaned up by ORT, so Label would have
  to manage that folder.
- **OpenUtau dropped CoreML** in favour of ORT's newer **WebGPU** EP, which ships as a separate
  plug-in library. Its own notes say the plug-in needs ORT 1.30 or newer (1.24 crashes, 1.26
  rejects it), that choosing the wrong one of two listed GPUs aborts the process, and that two
  WebGPU sessions running at once can crash (an open ORT issue, microsoft/onnxruntime#32561).
  So the Mac GPU path works for OpenUtau today but is young.
- The Mac can't be tested before M5 step 8 provides a Mac build anyway, so the conclusion is
  simply: **CPU on the Mac for M6**, GPU later once WebGPU settles.

### Linux: CPU

- **CPU** from ORT's Linux x64 and aarch64 builds covers every machine.
- **CUDA** (NVIDIA only) needs the user to have CUDA and cuDNN installed, and ORT's CUDA build is
  several hundred MB. OpenUtau offers it only when it finds both libraries. Label's Linux build is
  a "keep compiling" target, not a daily one, so **CPU only** is the sensible start.

### What all three platforms share

- **One code path.** Label writes its inference code once against ORT's C++ API. The only
  per-platform part is which EP, if any, a session asks for; that is a few lines in one file.
- **Choosing a GPU.** Recent ORT versions can list the available devices per EP (OpenUtau uses
  this to show a GPU picker and to hide virtual display adapters). Label's Preferences would offer
  "CPU" or a named GPU, with CPU as the default.
- **Always fall back to the CPU.** If a GPU session can't be created for a model, use the CPU for
  that model and say so once, rather than failing the render.
- **Threads.** On the CPU, ORT's sessions can be called from several threads, and ORT has its own
  thread pool inside each `Run`; Label's render workers would need fewer threads, or ORT's pool a
  set size, so that the two don't fight over cores while the audio thread needs them. On a GPU,
  one `Run` at a time per session (DirectML) or per process (WebGPU, until fixed). Section 5 fits
  this into `engine/vocal/core`.
- **Crashes.** A native crash inside ORT, as OpenUtau has seen with both GPU EPs, would take Label
  down with it, the same problem plugin isolation (M5 step 5) solved for VST3 and CLAP. Running
  DiffSinger in a helper process like `LabelPluginHost` would protect the song; it also costs a
  second copy of the models' memory in a helper and a shared-memory hand-off of audio. This is a
  design choice for the owner, and the autosave rules made it worth asking. **Decided 2 Dec
  (section 6): yes, a helper process.**

### Getting ORT into Label's build

- **Use the prebuilt release, not a source build.** Building ORT from source takes a long time and
  needs its own toolchain; C++ projects that embed it usually link the official prebuilt
  archives instead. Label's CMake would fetch the archive for each platform at configure time
  with a pinned SHA-256 and copy the shared library next to the app, exactly as `cmake/lame`
  already does for LAME (a `cmake/onnxruntime` folder, and a `label_ship_onnxruntime` step like
  `label_ship_lame`).
- **Where to fetch it from.** ORT's GitHub releases page is the usual source, but it couldn't be
  read from the cloud on 1 Dec (this agent can't open other repositories' pages), and the owner's
  laptop session reported a 404 there on 30 Nov; neither is confirmed. A source that does work:
  the **NuGet package** `Microsoft.ML.OnnxRuntime` is a plain zip file at
  `https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/<version>/microsoft.ml.onnxruntime.<version>.nupkg`.
  Version 1.32.0 (184 MB, checked 1 Dec 2026) holds the C and C++ headers in
  `build/native/include/` and ready-built libraries for `win-x64`, `win-arm64`, `linux-x64`,
  `linux-arm64` and `osx-arm64` under `runtimes/<platform>/native/`, plus `LICENSE` and
  `ThirdPartyNotices.txt`. So `cmake/onnxruntime` can fetch that one file (SHA-256 pinned) and
  take each platform's library from it, with the GitHub archive as a second choice once someone
  confirms its names on the PC. One download for all platforms is larger than a per-platform
  archive, but it happens once per build folder.
- **Size.** The CPU library is tens of MB; DirectML adds `DirectML.dll`, also tens of MB. Both are
  fine for an installer, but they are worth loading only when the first DiffSinger track appears,
  so that a song with only UTAU voices starts as fast as today.
- **Licences** (ORT is MIT; `DirectML.dll` comes under Microsoft's own redistribution terms, not
  MIT) are covered in section 4.

### What this means for Label

1. **M6 can start CPU-only on all three platforms**, with one inference code path and the draft
   mode from section 2 to keep editing quick. Nothing in this section blocks that.
2. **The Windows GPU choice is DirectML now or Windows ML later.** DirectML is frozen and crashed
   OpenUtau unless every call is serialised; Windows ML is the supported future but not yet
   checked for Label's build. **Decided 2 Dec (section 6): no DirectML.** GPU support comes later by
   a route that doesn't send data to Microsoft.
3. **GPU sessions need a lock and a CPU fallback** from the first day they exist.
4. **Whether to run DiffSinger in a helper process** is the biggest design question this section
   raises, because a GPU driver crash would otherwise lose the song. **Decided 2 Dec (section 6):
   yes, a helper process.**
5. **Pin one ORT version** and check it at start, because OpenUtau's notes show that neighbouring
   versions behave very differently.

---

## 4. Licences

Label is AGPLv3, and it already combines JUCE (AGPLv3) and Tracktion Engine (GPLv3). CLAUDE.md's
rule is that a new dependency needs the owner's yes unless its licence is MIT, BSD, Apache or
otherwise GPL-compatible. This section checks each DiffSinger piece against that rule. It reads the
licence files themselves; it is a summary for planning, not legal advice.

### ONNX Runtime: fine, with notices to ship

- **ORT itself is MIT** (the `LICENSE` file inside `Microsoft.ML.OnnxRuntime` 1.32.0, "Copyright
  (c) Microsoft Corporation"; PyPI lists the same). MIT is GPL-compatible, so ORT passes the rule.
- **What ORT has inside.** Its `ThirdPartyNotices.txt` (about 340 KB, some 70 entries) lists the
  code compiled into it: protobuf, onnx, Eigen, zlib, Intel's oneDNN, abseil and others. The
  licences named there are MIT, BSD (2- and 3-clause), Apache 2.0 and zlib-style, plus Eigen under
  the Mozilla Public License 2.0, and Mbed TLS, which is offered as "Apache 2.0 or GPL" and used
  under Apache 2.0. All of these are GPL-compatible (MPL 2.0 and Apache 2.0 are compatible with
  GPLv3, which is what Label's AGPLv3 build needs).
- **What Label must do:** ship ORT's `LICENSE` and `ThirdPartyNotices.txt` next to the library (the
  way `LAME-COPYING.txt` ships next to libmp3lame), and add a row to `THIRD_PARTY.md` when the
  dependency lands, not before.
- **ORT's privacy terms (`Privacy.md`, in the same packages).** Besides the MIT licence, ORT's
  `Privacy.md` says Microsoft's builds may collect data and send it to Microsoft, that using the
  software counts as consent, and that an app which uses ORT's data-collection features "must
  comply with applicable law, including providing appropriate notices to users" with a copy of
  Microsoft's privacy statement. On a plain reading, with telemetry off (section 6) Label doesn't
  use those features and has nothing to tell its users; that only holds while the off-switch
  works, which is why section 6 puts a test on it. Building ORT with `--no_telemetry` would take
  the question away entirely. Read 4 Dec 2026 from the 1.32.0 PyPI package.

### DirectML: a real licence question, avoided by CPU-only M6

- `DirectML.dll` (package `Microsoft.AI.DirectML`, 1.15.4 is the version the last ORT DirectML
  build, 1.24.4, depends on) is **not open source**. Its `LICENSE.txt` is a Microsoft Software
  License Terms document. In plain terms it says:
  1. you may redistribute it inside applications you build with machine-learning tools, for use
     on Windows and Xbox only;
  2. no reverse engineering, no removing notices, no sharing it except as part of such an app;
  3. it **may collect data about its use and send it to Microsoft**, and some of that can't be
     turned off;
  4. it is "as is", with a US arbitration clause.
- **Why that matters for Label:** the GPL family asks that everything shipped as one program be
  under GPL-compatible terms, with an exception for "system libraries" that come with the
  operating system. A redistributable `DirectML.dll` shipped in Label's own folder is a
  proprietary file, so shipping it with an AGPLv3 + GPLv3 program needs a deliberate answer: for
  example, using only the copy Windows itself provides, or keeping the GPU runner in a separate
  helper that loads DirectML on its own. Which of these holds up is a decision for the owner (and
  possibly someone who knows licences), not something to settle in a design note.
- **The telemetry clause** is worth the owner's attention on its own, since Label is meant to be
  software that works offline and doesn't report on its user.
- **CPU-only M6 avoids all of this**, because the CPU build of ORT needs no DirectML. **Decided
  2 Dec (section 6): Label doesn't use DirectML**, so neither the licence question nor the telemetry
  clause applies.

### Vocoders: non-commercial weights, so the user installs them, never Label

A vocoder is a trained model file, so it has two licences that can differ: one for the code that
trained it and one for the **weights** (the `.onnx` file the user installs). Only the weights reach
Label.

- **OpenVPI's NSF-HiFiGAN family**, the vocoders most DiffSinger voicebanks name
  (`nsf_hifigan`, `pc_nsf_hifigan`): all three releases on OpenVPI's vocoder releases page (the
  first of 11 Dec 2022, a fine-tuned one tagged 2024.02, and PC-NSF-HiFiGAN tagged 2025.02, the
  latest) say the pretrained models are under **Creative Commons BY-NC-SA 4.0**: credit the
  authors, **no commercial use**, and anything made from the weights stays under the same licence.
  The notice that travels with the files adds, in plain terms: don't sell the vocoder or charge for
  passing it on, include the licence or a link to it, and say what you changed if you fine-tuned
  it. The 2025.02 release also reserves further limits for some parties it lists.
- **Community vocoders** vary. HiFiPLN's training code is MIT, but its GitHub page names no licence
  for the trained model; LoFiVocoder's notice points to a separate licence file with "use
  restrictions" that couldn't be read on 2 Dec. So a vocoder's licence can't be assumed from its
  name; it has to be read from the files the user installs.
- **Generated audio:** none of these pages says whether the NC terms also cover songs rendered
  with the vocoder. That is the user's question to answer for their own music, not something Label
  can decide.

What this means for Label:

1. **Label can't ship a vocoder.** CC BY-NC-SA is not a GPL-compatible licence, and an
   "NC" file inside an AGPLv3 installer that anyone may sell would clash with it. This matches the
   existing rule for voices: vocoders are user-supplied, never bundled or downloaded. Section 1
   noted that OpenUtau falls back to "a default it knows about"; Label has no built-in default and
   instead names the missing vocoder.
2. **Because Label only loads a file the user chose, the weights' licence doesn't change Label's
   own licence**, the same way a sample library's terms don't change a DAW's.
3. **Show the terms, don't hide them.** When a voice uses a vocoder, the voice's info panel should
   name the vocoder and show the licence or notice file found in its folder (for OpenVPI's, "CC
   BY-NC-SA 4.0, non-commercial"), so the user can see what applies to their song. Label shouldn't
   judge or block; it shows what the files say.

### Still to check in this section

- Voicebanks' own terms of use (character terms, commercial use, credit), and what Label must show
  or respect when loading one.

---

## 5. How it fits Label's render cache

### What the render cache does today

The code is in `engine/vocal/core`.

- **Who owns what.** Each vocal track has one `TrackRenderer`. One `VocalEngine` per app is
  shared by all of them. It holds a pool of worker threads, a one-thread pool for audition, the
  voice analysis cache and the loaded voicebanks.
- **How a song becomes phrases.** The message thread hands the track's notes to its renderer
  (`setScore`). `splitPhrases` cuts them into phrases at a rest (lyric "R" or empty) or at a gap
  longer than 20 ms.
- **How a phrase is rendered and cached.** Each phrase renders once, on a worker thread. It is
  cached under a key made of everything that changes its sound, with times counted from the
  phrase's first note. So editing one phrase re-renders only that phrase, and moving a phrase
  re-renders nothing.
- **What the audio thread does.** It only reads finished phrase audio, from a list that never
  changes once made and is swapped in by pointer. A phrase that isn't rendered yet is silent
  until it is.
- **What else a phrase carries.** Besides its audio, a phrase result holds its phonemes, its base
  and sung pitch lines and its waveform peaks. The Vocal Editor draws these (`getView`).

### What is tied to UTAU today

- **The voicebank type.** `setScore` takes a `std::shared_ptr<const Voicebank>`, which is the
  UTAU voicebank type from `engine/vocal/utau`. `VocalEngine::getVoicebank` loads a voicebank
  folder and reloads it when its `oto.ini` changes.
- **The renderer.** Each phrase job calls `renderPhrase` from `engine/vocal/utau/Synthesizer.h`
  (the WORLD-based resampler). It passes the voicebank, the phrase, the track's curves and the
  analysis cache.
- **The cache key.** The key starts with the voicebank's folder path.

How Label should split these parts so a DiffSinger voice can use the same cache is a question
for the owner (section 6).

### What M6 built

M6 was built on 6 Dec 2026. The code is on `main`.

- **One cache, two kinds of voice.** The render cache (`TrackRenderer`) no longer takes a UTAU
  voicebank. It takes a "phrase singer" (`engine/vocal/core/PhraseSinger.h`): either a UTAU
  voicebank, rendered in Label as before, or a DiffSinger voice, which asks the voice helper to
  sing each phrase on the cache's worker threads.
- **The voice helper.** `LabelVoiceHost` (`engine/voicehost`) runs the models in its own
  process. Label talks to it with messages over JUCE's child-process pipe, with no shared memory.
- **Drafts and full renders.** DiffSinger phrases render as drafts while editing and in full on
  export. A phrase remembers its quality. An export waits only for full renders, while the drafts
  keep playing.
- **A phrase that can't be sung.** It is silent, the track shows "Couldn't sing" with the reason,
  and the phrase is tried again after 10 seconds.

---

## 6. The owner's decisions, and GPU options for later

### Decided (owner, 2 Dec 2026)

| Question | Answer |
|---|---|
| Start M6 on the CPU only, on all three platforms? | **Yes.** |
| Run DiffSinger in a helper process, like plugin isolation, so a crash in ONNX Runtime can't take the song down? | **Yes.** Section 5 plans the render cache around it. |
| Use DirectML for the Windows GPU? | **No.** The owner wants GPU support later, but by a route that doesn't send data to Microsoft. Not urgent. |
| ORT's telemetry: switch it off at run time in Microsoft's build, or build ORT ourselves without it? (asked 4 Dec) | **Own build, without telemetry** (owner, 4 Dec 2026). See below. |
| Which ORT to use while its source repository is gone? (6 Dec) | **Microsoft's official package, for now** (owner, 6 Dec 2026). The source repository (`github.com/microsoft/onnxruntime`) has returned 404 since about 17 Nov 2026. Label's own build without telemetry follows when the source is back. |

What follows from these:

- **No `DirectML.dll`, and no Windows ML,** since Windows ML is Microsoft's own layer over ORT and
  can use DirectML underneath (section 3).
- **ORT's own telemetry needs turning off, on every platform, even on the CPU.** Confirmed on
  4 Dec 2026 from Microsoft's own `Privacy.md`, which ships inside the official `onnxruntime`
  1.32.0 package on PyPI (the same file as the repository's `docs/Privacy.md`). It changed since
  the version GStreamer's issue #3206 quoted (that one, still in the 1.23.2 package, said Windows
  only). What 1.32.0's says, in plain terms:
  1. **Official builds collect telemetry on Windows, Linux and macOS, and it is ON by default.**
     Builds made for Windows apps and components (Windows ML) use Windows' own ETW telemetry; every
     other build, including the official Windows, Linux and macOS releases, uses Microsoft's
     cross-platform "1DS" telemetry SDK, which is built into ORT and sends trace events to
     Microsoft over HTTPS. Custom model metadata isn't uploaded.
  2. **Builds from source include it too** on supported platforms unless the build is told
     otherwise (`--no_telemetry` to ORT's build script; a direct CMake build turns it on with
     `onnxruntime_USE_TELEMETRY=ON`).
  3. **Three ways to turn it off:** build with `--no_telemetry` (nothing to send at all); set the
     environment variable `ORT_DISABLE_TELEMETRY=1` before ORT starts, which stops the 1DS
     uploader, events and the stored device identifier for the whole process; or call the API
     (C/C++ `DisableTelemetryEvents`, Python `disable_telemetry_events`), which only suppresses
     *non-essential* events, and ORT "may already have emitted a minimal initialization event"
     before the call.

  So the call alone isn't enough. **The owner's pick (4 Dec 2026): Label builds ORT itself, with
  `--no_telemetry`, so the telemetry code isn't in the library at all.** Note that a source build
  includes telemetry unless that flag is passed (point 2), so the flag is what matters, and a
  check in Label's build should fail if it's missing. What comes with this choice:
  - **A long C++ build per platform** (Windows, Linux, macOS) that needs the PC or CI, so the
    PC session (cc) does the actual build when M6 starts; the daily runs only plan it. It would be
    fetched and built the way `cmake/lame` fetches LAME (pinned version, checksum), or built once
    and cached.
  - **Upkeep:** every ORT update or security fix means rebuilding on all three platforms.
  - **GPU builds are heavier still** (CUDA or OpenVINO pull in large vendor SDKs), so whichever
    GPU option is picked later costs more build work than with Microsoft's packages.
  - **A chance to trim:** ORT can be built with only the operators the DiffSinger models use,
    which makes the library smaller. How to do that with DiffSinger's models is still to check.
  - **Licence unchanged:** ORT stays MIT, so shipping our own build is fine; its `LICENSE` and
    `ThirdPartyNotices.txt` still ship next to it (section 4). With no telemetry code inside, the
    privacy-notice point in section 4 doesn't arise.

  **Fallback until our own build exists** (for example, early M6 work against Microsoft's
  package): the DiffSinger helper sets `ORT_DISABLE_TELEMETRY=1` in its own environment before it
  loads ORT (the helper is a separate process, so this touches nothing else in Label), then calls
  `DisableTelemetryEvents` right after creating its ORT environment as a second guard; a test
  checks both. Not checked by this agent: that the official binaries behave as the file says
  (that needs a network capture on the PC).

### Beyond ORT: WebView2, and Label's privacy policy

Not a DiffSinger part, but it came up with ORT's telemetry. Label has no telemetry of its own
(checked in `main`'s code on 4 Dec 2026: no analytics, crash reports stay in a local folder, no
update check; JUCE's analytics module isn't used). The one other part that sends data is
**WebView2 on Windows**, Microsoft's Edge engine that draws Label's UI. What Microsoft's page
"Data privacy in WebView2" says (learn.microsoft.com, shown as last updated 14 Nov 2025, read
4 Dec 2026), in plain terms:

- **Required data, always:** WebView2 collects "required data that's necessary to maintain
  performance and reliability", whatever the user's settings. The page doesn't list its fields.
- **Optional data:** API and SDK usage, creation failures and WebView2-related browser events,
  sent only when the user allows optional diagnostic data in Windows (Settings > Privacy &
  security > Diagnostics & feedback > Diagnostic data).
- **SmartScreen** (Microsoft's check of web addresses) is on by default. An app that keeps it on
  "must provide notice to all users that your software includes Microsoft Defender SmartScreen,
  and collects and sends the user's information to Microsoft", pointing to Microsoft's privacy
  statement and Edge's privacy page.
- **Crash dumps** from WebView2's processes go to Microsoft, unless the app turns on custom crash
  reporting.

**Decided (owner, 4 Dec 2026): keep WebView2's defaults** (SmartScreen on, crash dumps to
Microsoft), and say so in Label's privacy policy rather than switch them off.

**To do (no owner question left): a privacy policy for Label** (shown in the app and, later, by
the installer) that says:
1. Label itself collects and sends nothing; its crash reports stay on the user's computer.
2. On Windows, the UI runs in Microsoft's WebView2, which sends Microsoft required diagnostic
   data, optional diagnostic data if the user allows it in Windows' Diagnostic data setting, and
   crash reports; it includes Microsoft Defender SmartScreen, which sends the user's information
   to Microsoft. Links to Microsoft's privacy statement and Edge's privacy page (Microsoft asks
   for this notice while SmartScreen stays on).
3. ONNX Runtime (from M6): Label's own build has no telemetry (decided above).
Who writes it and when: a docs task for a later daily run, before version one ships.

### GPU options without DirectML, for when GPU work starts

Not a question for now: M6 is CPU-only. This list is here so the owner can pick when the time
comes. Each runs inside the DiffSinger helper, with the CPU as the fallback (section 3).

1. **WebGPU execution provider** (ORT's plug-in library, `onnxruntime_providers_webgpu`, shipped in
   the NuGet package's runtime files). It talks to the GPU through Dawn, Google's open-source
   WebGPU library, which uses **Direct3D 12 or Vulkan on Windows, Vulkan on Linux and Metal on the
   Mac**. Direct3D 12 is part of Windows and every graphics driver, so this needs no extra
   Microsoft download and no `DirectML.dll`. It is the only option here that is one GPU path on
   all three platforms, and the one OpenUtau moved to on the Mac. It is also the youngest: ORT
   1.30 or newer, two sessions running at once could crash (section 3), and its fastest mode
   ("graph capture") needs fixed input sizes, which DiffSinger doesn't have. Dawn's licence is to
   check when it lands.
2. **CUDA execution provider**: NVIDIA cards only, mature and fast. ORT 1.27 and newer are built
   for CUDA 13.0 by default (CUDA 12.8 builds exist), with cuDNN 9. CUDA and cuDNN are NVIDIA's
   own large libraries under NVIDIA's licences (not checked), so Label would use them only if the
   user has them installed, never ship them, as OpenUtau does on Linux (section 3).
3. **OpenVINO execution provider**: Intel CPUs, GPUs (built-in and separate) and NPUs only, on
   Windows and Linux. Intel now ships it as a separate plug-in (ORT's built-in OpenVINO provider is
   deprecated), and it needs Intel's OpenVINO installed. Its licence and its C/C++ packaging are
   still to check.
4. **No GPU: make the CPU faster instead.** Draft mode while editing, fewer diffusion steps
   (section 2), and tuning ORT's thread count against Label's render workers (section 3). This
   costs nothing new and may be enough on recent CPUs; how fast is enough can only be measured on
   the PC once M6 runs.

Options 1 to 3 can live side by side, chosen in Preferences per machine, because each is a few
lines in the one file that creates sessions (section 3).

### Still to put to the owner, once section 5 is written

These come up earlier in the note and haven't been asked yet. None of them blocks starting M6.

- Whether Intel Macs matter for DiffSinger (ORT ships no Intel Mac build; section 3).
- How the voice library shows DiffSinger voices and separately installed vocoders (section 1).

