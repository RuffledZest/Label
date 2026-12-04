# Feature spec

Every feature, tiered by when it ships, based on what Logic Pro, Synthesizer V Studio 2 and OpenUtau offer.

## Tiers

| Tier | Meaning |
| --- | --- |
| v1 | First usable release: write, sing, mix and export a full song |
| Pro | What working producers expect before switching from Logic or Synthesizer V |
| Later | Advanced or AI-heavy features, after the core is stable |

## What users complain about

X posts from 2023 to Oct 2026 (English and Japanese, gathered by Grok) put stability first: crashes and lost sessions outrank every missing feature. Counts are Grok's approximate groupings, not verified tallies. Full report: `docs/research/pain-points.md`.

| Pain point | Who says it | Our response | Tier |
| --- | --- | --- | --- |
| Vocal plugin crashes or corrupts the DAW session; work is lost | EN + JP, most frequent | Autosave + crash recovery in v1; vocal engine runs inside our own DAW, not as a fragile plugin; plugin crash isolation moved up | v1 / Pro |
| UI freezes and slow renders, worse after updates | EN + JP | Renders on worker threads into a cache; UI never waits on synthesis; golden-audio regression tests on every change | v1 |
| Tuning (調声) takes too long; default pitch has strong quirks | Mostly JP | Auto-pitch strength control from flat to expressive, so users start rough or smooth by choice | v1 |
| AI output is too clean to add lively expression | Mostly EN | Keep deep manual pitch/parameter curves that always override the engine | v1 / Pro |
| Lyric edits disturb neighbouring words; slow lyric entry | EN + JP | Edits touch only selected notes; paste lyrics to auto-create notes (Piapro-style) | v1 |
| MIDI import ignores tempo changes | JP | Import tempo and signature maps with MIDI | Pro |
| Windows updates, Mac Rosetta and Linux break tools | EN + JP | Native builds per OS, tested in CI | Pro |
| Voicebanks are costly and commercial rights are limited | EN | Free editor, open formats, bring-your-own voices | v1 |
| Can't hear notes while dragging them (OpenUtau) | EN | Continuous audition while editing | v1 |

Kept on purpose because users praise them: high natural quality, deep editable curves, open voicebank ecosystem, standalone + plugin modes.

## DAW core

The baseline Logic Pro sets: Track Stacks, Flex Time and Flex Pitch, takes with quick comping, Smart Tempo, Drummer/Session Players, autosave and stem splitting.

| Area | v1 | Pro | Later |
| --- | --- | --- | --- |
| Project | New/open/save, autosave + crash recovery, templates (Song, Vocal only, Beat), undo/redo history | Project backups, import MIDI and UST/USTX | Collaboration, cloud sync |
| Transport | Play/stop/record, loop, metronome, tempo + time signature | Tempo and signature changes along the timeline, count-in | Smart Tempo (detect tempo from audio) |
| Tracks | Audio, MIDI instrument, Vocal, bus; mute/solo/arm, colour, rename | Folder tracks / track stacks, groups, VCA faders | Arranger tracks, markers that reorder sections |
| Timeline editing | Clips: move, trim, split, duplicate, fade, snap to grid, zoom | Crossfades, slip editing, ripple edit, clip gain | Selection-based processing |
| MIDI | Piano roll, velocity lane, quantize, MIDI keyboard input | Step sequencer, MIDI CC lanes, MPE, groove quantize | Score/notation view |
| Recording | Mono/stereo audio recording, input monitoring | Takes + comping, punch in/out, loop recording | Capture last performance without pressing record |
| Audio editing | Non-destructive clip edits, normalize, reverse | Time-stretch and pitch-shift clips, warp markers | Flex-style pitch correction on recorded audio, stem splitting |

## Mixer, effects, instruments, export

All processing in 32-bit float; export defaults to 24-bit WAV at the project sample rate.

| Area | v1 | Pro | Later |
| --- | --- | --- | --- |
| Mixer | Channel strips: fader, pan, mute/solo, meters, insert slots, sends to buses, master bus | Sidechain routing, pre/post sends, phase invert, LUFS metering | Surround/immersive mixing |
| Built-in effects | EQ, compressor, reverb, delay, limiter, gain | De-esser, gate, saturation, chorus/flanger, vocal pitch correction | Channel-strip presets, linked macro controls (like Smart Controls) |
| Instruments | Basic subtractive synth, sampler, drum sampler | Wavetable synth, multi-sample instruments, drum machine with patterns; an instrument browser you can play (GarageBand-style: sounds by category, on-screen keyboard and pads, a few big controls per sound; owner asked, 18 Oct 2026) | Generative drummer / session players |
| Plugin hosting | VST3 (Windows), plugin scan + blocklist | CLAP and AU (macOS), plugin delay compensation, sandboxed scanning, plugin crash isolation per process | — |
| Automation | Volume, pan, plugin parameters; draw and edit points | Read/write/touch/latch modes, curve shapes | Modulators (LFO, envelope) on any parameter |
| Export | Mixdown to WAV/FLAC (16/24/32-bit, 44.1–192 kHz), MP3 | Stem export per track or bus, export a range, normalize/dither | Batch export, loudness targets per platform |
| Audio I/O | WASAPI on Windows, device + buffer size settings | ASIO, CoreAudio, JACK/ALSA, multiple inputs/outputs | Network audio |

## Vocal Editor

The target is Synthesizer V Studio 2 Pro: a parameter panel with Pitch Deviation, Vibrato Envelope, Loudness, Tension, Breathiness, Voicing and Gender; Tone Shift and Mouth Opening; vocal modes; AI retakes; a phoneme timing panel and smart pitch controls.

| Area | v1 | Pro | Later |
| --- | --- | --- | --- |
| Notes | Draw, move, resize, split, merge notes on a piano roll; snap; play while editing | Note groups reused across the song, quantize, copy across tracks | Import sheet music with lyrics |
| Lyrics | Type lyrics per note, paste a full line across notes, hiragana/romaji/English input, paste lyrics to auto-create notes | Lyric panel for whole-song editing, syllable auto-split | More languages, cross-lingual singing (AI voices) |
| Phonemes | Automatic phonemizer per voicebank, show phonemes under each note | Edit phonemes by hand, phoneme timing panel (drag start/length) | Per-phoneme strength |
| Pitch | Automatic pitch transitions between notes, vibrato on/off, auto-pitch strength from flat to expressive | Draw pitch curve (freehand, line), vibrato depth/rate/onset per note, trace pitch into editable points | Smart pitch handles like SynthV 2 |
| Expression parameters | Volume (dynamics) curve, gender/formant curve | Tension, breathiness, voicing (whisper), vibrato envelope, velocity/consonant speed | Mouth opening, tone shift (AI voices only) |
| Styles | One voice per track | Voice colours / sub-banks by pitch range, switch voice mid-track | Vocal modes and AI retakes (DiffSinger variance models) |
| Rendering | Background render with progress per note group, cache rendered audio | GPU rendering for AI voices, render quality setting | Real-time preview rendering |
| Audio to notes | — | Import a vocal recording and transcribe it to notes | Pitch and timing copied from a reference singer |

## AI assistant (Later)

Owner's idea (Oct 2026): a chat panel inside Label where a musician can ask an AI agent to help, for example "why is the vocal clipping", "tighten these drums to the grid", "add a second verse using the chorus vocal", or "fix the tuning on bar 12".

- **How it fits the architecture:** every action in Label is already a typed command handled by the engine's `Session` (the same commands the UI and the end-to-end tests send). The agent gets those commands as tools plus read access to the project state, so it can only do what a user could do. Each agent action is an undo step, and the user sees changes happen live.
- **Must keep:** the user stays in control. Proposed multi-step changes are previewed and confirmed, everything is undoable, nothing leaves the machine without consent, and it works with no account for people who don't want AI.
- **Not before:** the core DAW and Vocal Editor are solid (after M4 at the earliest).

### Decided with the owner (4 Dec 2026)

Planned as the first milestone after version one (M0–M7).

- **Bring your own AI.** Users connect their own provider and key (Claude, OpenAI, Gemini, Qwen, a
  local model). Keys live in the system's credential store (Windows Credential Manager, the macOS
  Keychain, the Secret Service on Linux), never in song files, and go only to the provider chosen.
- **Two ways in.** A chat panel inside Label for most people, and a local tool server (MCP) so
  people can connect their own agent (Claude Code, Codex, a Gemini agent) to Label. Either way the
  AI gets Label's commands as tools and nothing else: no files, no shell, no internals.
- **What Label provides is the studio.** Composing, arranging, mixing and editing through those
  tools; importing an audio file from disk like a drag and drop; and, later, local analysis of an
  audio file (tempo, key, chords, melody as MIDI, stems) that the AI can reason over, since most
  chat models can't hear audio. Guessing which instrument or device made a sound is help, not an
  answer.
- **Links.** Label never inspects or refuses a pasted link: it is text for the user's AI. Label
  ships no tool that downloads from streaming services and won't accept pull requests that add one.
  What a user's own agent does with its own tools is up to them and their AI provider's rules.
- **How Label talks about it:** "an AI assistant for composing, arranging and mixing", never
  "paste a link and recreate a song". The privacy policy and terms explain that the user's AI and
  what they make with it are theirs; have them checked by someone who knows the law before the
  public release.
- **Open source.** Anyone may fork Label and add what they like under the AGPL. Before the repo
  goes public: a `CONTRIBUTING.md` line on what Label won't accept, and a note in the README that
  forks use their own name.
- **First slice:** the chat panel, bring-your-own key, and the AI writing tracks and notes. Audio
  analysis is a separate, larger slice after it.

## Voice engines

Both engines sit behind one interface: notes + lyrics + parameter curves in, audio out.

### UTAU (sample-based), v1

- **Voicebank folder:** WAV samples, `oto.ini`, `character.txt` (name), optional `character.yaml` (sub-banks by pitch range, voice colours, default phonemizer), optional `prefix.map`.
- **oto.ini line:** `file.wav=alias,offset,consonant,cutoff,preutterance,overlap` (milliseconds). Offset is the left blank, consonant marks the fixed region that is never stretched, cutoff is the right blank (negative = measured from the end), preutterance is where the vowel starts, overlap is blended with the previous note. The region between consonant and cutoff is stretched to fit the note.
- **Render pipeline (same as UTAU/OpenUtau):** phonemizer turns notes + lyrics into sample units → resampler loads each sample, changes its pitch and duration, applies flags → wavtool joins the slices with overlaps into one audio stream.
- **Our resampler:** built in, using the WORLD vocoder (analyses pitch, spectral envelope and aperiodicity, then resynthesises at the new pitch). This mirrors OpenUtau's built-in WORLDLINE-R approach, which fuses resampler and wavtool and enables smoother pitch curves than classic external resamplers.
- **Phonemizers needed first:** Japanese CV (Teto, Rei), Japanese VCV, CVVC; English (ARPAsing) in Pro.
- **English with Japanese voicebanks (built in M4):** words from the CMU dictionary, sung with the nearest Japanese sounds; final and cluster consonants are sung as consonants only ("that" = da-t, not da-to), the way OpenUtau's "EN to JA" phonemizer and UTAU English covers do it. It always keeps a Japanese accent: the voice was never recorded saying English sounds (th, r, æ, final consonants). Native-sounding English needs a voicebank recorded in English: ARPAsing (CMU phonemes directly), VCCV English or CVVC English banks for UTAU (Pro), or an English DiffSinger voice (best, M6). Owner review, 18 Oct 2026.
- **Text encoding:** many older voicebanks store oto.ini and character.txt in Shift-JIS; detect and decode it.

### DiffSinger (neural), Pro

- **Voicebank:** ONNX models exported from the OpenVPI DiffSinger fork (Apache 2.0): duration, pitch and variance models plus an acoustic model, with a separate vocoder (NSF-HiFiGAN) that turns the output into 44.1 kHz audio.
- **Inference:** ONNX Runtime in C++; CPU by default, DirectML on Windows GPUs, CoreML on macOS.
- **Curves to expose:** pitch, dynamics, gender (formant shift), velocity (consonant speed), plus energy and breathiness where the voicebank supports them.
- **Compatibility goal:** load the same DiffSinger voicebank folders OpenUtau users already have, so Adachi Rei DS and other community voices work without conversion.

## Sources

- [Synthesizer V Studio 2 Pro manual](https://sv2.docs.dreamtonics.com/) and [changes since v1](https://sv2.docs.dreamtonics.com/en/prev-version-changes)
- [SynthV 1 parameter panel](https://synthesizerv.com/manual/editing_parameters.htm)
- [Synthesizer V Studio 2 Pro feature list (Avid)](https://www.avid.com/plugins/synthesizer-v-studio-2-pro)
- [Logic Pro feature overview (Apple)](https://www.apple.com/uk-business/shop/product/d6626zm/a/logic-pro)
- [Logic Pro 2025 update (Flashback Capture, Stem Splitter)](https://tech.yahoo.com/apps/articles/apple-logic-pro-ipad-mac-014509516.html)
- [OpenUtau voicebank development](https://github.com/openutau/OpenUtau/wiki/Voicebank-Development)
- [OpenUtau resamplers and wavtools](https://github.com/stakira/OpenUtau/wiki/Resamplers-and-Wavtools)
- [OpenUtau tutorials (render modes, character.yaml)](https://github.com/stakira/OpenUtau/wiki/Tutorials)
- [oto.ini field reference (utaupy)](https://deepwiki.com/oatsu-gh/utaupy/5.1-otoini-handling)
- [DiffSinger support in OpenUtau](https://github.com/stakira/OpenUtau/wiki/DiffSinger-support)
- [OpenVPI DiffSinger fork](https://github.com/hrukalive/DiffSinger)
- [WORLD vocoder](https://github.com/mmorise/World)
