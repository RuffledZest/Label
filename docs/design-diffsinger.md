# DiffSinger voices: design note (M6)

Started 28 Nov 2026 by the cloud agent (Claude Duet), research only. Nothing here is built. This
note grows a section per run; the questions for the owner come at the end, once the research is in.

**Sources so far:** OpenUtau's DiffSinger loader and renderer (`OpenUtau.Core/DiffSinger`, mainly
`DiffSingerRenderer.cs`, `DiffSingerBasePhonemizer.cs`, `DiffSingerPitch.cs`,
`DiffSingerVariance.cs` and `DiffSingerUtils.cs`, plus `OpenUtau.Core/Classic/VoicebankLoader.cs`;
MIT licence, read at commit `08222cb`, 15 Nov 2026).
Label learns the *file format* from it, the way OpenUtau users' voicebank folders are laid out, so
that the same folders load in Label without conversion (feature-spec.md, "Compatibility goal"). No
code is copied; Label's loader will be written from this description.

## Status of this note

| Section | State |
|---|---|
| 1. What a DiffSinger voicebank is (files and models) | Written 28 Nov |
| 2. How a phrase becomes audio (the model chain, inputs and outputs) | Written 29 Nov |
| 3. ONNX Runtime: Windows (CPU, DirectML), macOS, Linux | Next |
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
