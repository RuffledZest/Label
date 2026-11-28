# DiffSinger voices: design note (M6)

Started 28 Nov 2026 by the cloud agent (Claude Duet), research only. Nothing here is built. This
note grows a section per run; the questions for the owner come at the end, once the research is in.

**Sources so far:** OpenUtau's DiffSinger loader (`OpenUtau.Core/DiffSinger` and
`OpenUtau.Core/Classic/VoicebankLoader.cs`, MIT licence, read at commit `08222cb`, 15 Nov 2026).
Label learns the *file format* from it, the way OpenUtau users' voicebank folders are laid out, so
that the same folders load in Label without conversion (feature-spec.md, "Compatibility goal"). No
code is copied; Label's loader will be written from this description.

## Status of this note

| Section | State |
|---|---|
| 1. What a DiffSinger voicebank is (files and models) | Written 28 Nov |
| 2. How a phrase becomes audio (the model chain, inputs and outputs) | Next |
| 3. ONNX Runtime: Windows (CPU, DirectML), macOS, Linux | To do |
| 4. Licences: ONNX Runtime, vocoders, voicebanks' own terms | To do |
| 5. How it fits Label's render cache (`engine/vocal/core`) | To do |
| 6. Questions for the owner | To do |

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
