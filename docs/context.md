# Planning context (from the claude.ai conversation, 16 Oct 2026)

Claude Code did not see the planning conversation. This file is its record:
what the owner wants, what was decided, and what was ruled out.

## Owner
- Goes by RuffledZest. Strong in HTML, CSS, JavaScript, TypeScript, React.
  Some C++ (mostly data-structures/algorithms practice). Learns fast and
  wants to steer, not just receive code.
- Develops on Windows.

## Why Label exists
- Tired of trialware and feature-locked editions (time limits, "pay to
  unlock edit/sound/instrument options") in DAWs and vocal synths.
- Wants one professional tool to make full songs with synthesized vocals,
  for daily personal use; will publish it open source.
- Bar: "not another toy". Professionals should be able to use it and get
  release-quality results.

## What "reverse engineering" means here
The owner wants to study professional tools' FEATURES and WORKFLOWS (from
using them, manuals, tutorials) so nothing important is missed. It does NOT
mean decompiling, cracking trials, extracting voice models or copying
assets. Everything is written in-house. This is a hard rule.

## Voices
- Two engine families: sample-based/concatenative (UTAU, older VOCALOID:
  a folder of recorded syllables + oto.ini) and AI/neural (Synthesizer V AI,
  VOCALOID6, DiffSinger: trained model files).
- In scope: UTAU voicebanks (e.g. Kasane Teto UTAU, Adachi Rei UTAU) and
  DiffSinger voicebanks (e.g. Adachi Rei DS, released May 2025).
- Out of scope: Hatsune Miku, Kagamine Rin/Len (Crypton's closed Piapro
  engine / Yamaha VOCALOID), GUMI (commercial VOCALOID / Synthesizer V).
  Loading closed-engine voices would mean breaking encryption.
- Bring-your-own-voice: the app is open source; users supply voices they
  have rights to and follow each voicebank's terms. Label never ships voices.

## Product structure (decided)
- ONE app, ONE project format — not separate "vocal" and "music" programs.
- Vocal is a track type in the DAW, routed through the same mixer,
  effects and automation as any instrument.
- Two workspaces in one project: Arrange/Mix (the DAW) and a full-screen
  Vocal Editor (opened by double-clicking a vocal clip), at Synthesizer V
  depth: piano roll, lyrics, phonemes, pitch curves, vibrato, tension,
  breathiness, etc.
- Start screen offers templates: Song, Vocal only, Beat/Instrumental.
- Later: vocal engine also ships as a VST3/CLAP plugin for other DAWs.

## Technology decisions and why
- Native, not browser: pro audio needs low-latency drivers, plugin hosting,
  32-bit float processing and fast offline rendering.
- C++ over Rust/Go/Java: Go and Java have garbage-collection pauses
  (audible dropouts on the audio thread). Rust is capable but its plugin
  hosting, cross-platform DAW UI and driver tooling are far less mature.
  C++/JUCE is the industry standard.
- JUCE 8 WebView UI: lets the owner build the UI the way he builds websites
  (React) while seeing it in a desktop app.
- Tracktion Engine: open DAW engine behind the Waveform DAW, as a JUCE
  module. Chosen because the owner wants a strong, complete tool; it gives
  tempo/signature curves, time-stretch, MIDI, plugin hosting, automation,
  recording + comping and rendering, saving years. Consequence: the app is
  GPLv3/AGPLv3, which fits the open-source plan.

## User research (Grok, X posts 2023 – Oct 2026, EN + JP)
Approximate signal, not verified tallies. Top findings:
1. Vocal-synth plugins crash or corrupt DAW sessions; work gets lost (most
   frequent). -> autosave + crash recovery in v1, plugin crash isolation in Pro.
2. UI freezes, slow renders, regressions after updates. -> worker-thread
   rendering + cache; golden-audio regression tests.
3. Tuning (調声) takes too long; Synthesizer V default pitch has strong
   quirks (mostly JP). -> auto-pitch strength control from flat to expressive.
4. AI output too clean to add lively expression (mostly EN). -> manual
   curves always override the engine.
5. Lyric edits disturb neighbouring words; slow lyric entry. -> edits touch
   only selected notes; paste lyrics to auto-create notes (Piapro-style).
6. MIDI import ignores tempo changes. -> import tempo/signature maps.
7. OS updates, Mac Rosetta and Linux break tools. -> native builds + CI.
8. Voicebanks costly, commercial rights limited. -> free editor, open formats.
9. OpenUtau: can't hear notes while dragging. -> continuous audition.
Loved and must keep: natural quality, deep editable curves, open voicebank
ecosystem, standalone + plugin modes.

## Open later
- Final app name ("Label" is the working name; it is generic and shares a
  word with other products, so keep it easy to change).

## Voicebank terms (checked 17 Oct 2026, Kasane Teto's official 音源利用規約 and Q&A)
- Individuals may use Teto freely for non-commercial and doujin work: posting songs, selling
  doujin CDs, paid streaming via distributors, ad revenue. Company-led use (labels, games,
  ads, merchandise) needs a licence via Crypton. Voice-only use without her name or image
  needs no permission even commercially. Synthesizer V AI Lite may not be monetised at all.
- Forbidden: redistributing the voice library (whole, part, modified, or AI-trained models
  of it), misattributing its author, harmful/illegal works. Edited oto.ini/frq may be shared.
- What this means for Label: never commit, bundle, upload or test in CI with a real
  voicebank (tests use the generated test voice). Anything derived from a voicebank's
  recordings (e.g. a future on-disk analysis cache) must live outside song bundles, so
  sharing a .label song never redistributes voice data. Other banks have their own terms;
  Label should show a bank's readme/terms file from the voice row (later).

## Vocal Editor decisions (M4, 17 Oct 2026)
- The owner shared a video of his own Synthesizer V workflow (a Teto song). Ideas taken from how he
  works, never from SynthV's code or assets: the sung pitch line drawn over the notes, phonemes
  above notes, the waveform behind them, the editor docked under the arrangement with tools on top
  and settings at the side.
- The editor stays docked under the arrangement (as he uses SynthV) and can expand to the whole
  window. The architecture's "full-screen editor" is that expand button.
- The editor's playhead is the song's playhead: the owner asked to see it and move it from the
  editor's ruler instead of going back to the main timeline.
- Pitch curves are stored as cents relative to the automatic line, so a drawn scoop follows its
  notes when they move. Curves belong to the clip, in beats, like notes.
- Gender: positive = deeper (formants down), as UTAU's g flag; the lane says "Younger ↔ Deeper".

## M4 review (18 Oct 2026)
- The owner heard both demo songs: English was barely recognisable ("that" sounded like "dousaa")
  and many syllables had a hoarse, radio-static sound. Cause of the static (measured, not guessed,
  with tests/unit/VoiceDiagnosis.cpp on Teto): WORLD's D4C "LoveTrain" voicing test turned voiced
  vowels of some sounds (すぃ, うぃ, ずぃ) into pure noise. Label now runs that test on the
  consonant part of each sound only (switching it off entirely made consonant bursts buzz and clip). The final "see" went from periodicity 0.22 to 0.955.
- English research (Reddit/UTAU wiki/OpenUtau): a Japanese voicebank always sings English with a
  Japanese accent; OpenUtau's "EN to JA" phonemizer works the same way as ours. Done now: final and
  cluster consonants sung as consonants only (VocalNote::consonantOnly), "th" as d. Native English
  needs English voicebanks (ARPAsing/VCCV/CVVC, Pro) or DiffSinger English voices (M6).
- Song end marker (owner's request): every song has an end; automatic = 4 s after the last clip
  until dragged; playback loops back to the start there by default (the owner asked for repeat),
  or stops there with looping off; the part after it is dimmed and not exported. Stored in
  project.json "playback" (optional fields, no version bump), on the edit so it is undoable.
- The owner found the app empty on first open and missed a metronome: added a start panel for empty
  songs, a metronome toggle (K, never exported) and a time-signature menu.
- Later (owner's idea): a GarageBand-style instrument browser you can play (feature-spec.md, Pro).
- 19 Oct: the owner accepted the fixes ("rest is fine") except one crack: "amazing" sang as
  "ama-is-ing". Cause: when a sound's preutterance is shortened because the note before is short
  (here the 0.12 s "i" glide of "may"), Label still played the recording from its start, so the
  leftover lead-in of the VCV sound "i ずぃ" (an extra "i", then the "z") landed on the new note and
  its pitch jump. Now the start of the recording is skipped by the amount cut, as OpenUtau does, so
  the vowel stays on the beat. This affects every fast passage, not only this word. M4 accepted.

## M5 Pro DAW (from 19 Oct 2026)
- Step 1 (recording) accepted by the owner ("checked it works", 19 Oct); go-ahead for step 2.
- Takes and comping, decided in step 2:
  - One range on the ruler serves looping, loop recording and punch (Tracktion uses its loop range
    for all three). Without a range, looping still covers the whole song as before. Logic has
    separate punch locators; one range keeps it simple, and pre-roll still works (punch with
    looping off, start before the range).
  - Takes collect in a take folder whenever a recording overlaps audio on the track, including
    punching in over an ordinary clip: the old clip becomes take 1 instead of being cut, so a punch
    never destroys the earlier performance (a known complaint about punch in other DAWs: the
    pre-roll part of a clip gets overwritten). A lone take on empty space stays an ordinary clip.
  - Label's own folder model instead of Tracktion's comp system (that one depends on Tracktion's
    project database). What plays is ordinary clips, so playback, export, waveforms and crash
    recovery work as for any clip.
  - The newest take plays where it has audio (as in Logic); joins crossfade over 10 ms, equal power.
  - The Takes editor is docked under the arrangement like the piano roll, not lanes inside the
    track: every track in the arrangement has one height today, and a docked editor gives the
    takes room to swipe in.

## Owner's answers, 21 Oct 2026
- "Version one" means everything up to the end of the planned milestones, M7 (the vocal plugin)
  included. (The owner said "M8", counting M0 as the first; confirmed 21 Oct.) What comes after
  is "Pro".
- The GitHub repo goes public after version one, not before.
- MP3 export: the owner assumed it existed; it didn't (WAV/FLAC only). He wants it: LAME (LGPL,
  compatible with AGPLv3), built from its release tarball by cmake/lame as a shared library that
  Tracktion loads at runtime (users can swap it, as the LGPL expects). JUCE's MP3 reader is on too
  (the loudness report, and MP3 import).
- Voicebanks: the owner asked me to download Adachi Rei for him (21 Oct). Done from the official
  site's own links (mechanicalgirl.jp, Dropbox, free; guidelines allow use, modification and
  redistribution) into his Downloads\Voicebanks, not into the repo. The app itself still never
  downloads or bundles voices.
- Teto VCV review (the three phrases of 21 Oct): "blind" ran its first sounds together and "sweet"
  was garbled; the end of Sakura and "sweet" had a throat-break. Two causes, both fixed:
  - In an English cluster ("bl", "sw") the sound after the consonant-only note is borrowed (Teto's
    連続音 has no fresh starts), and it was borrowed from "a" and started at the oto's overlap,
    which ends before the "a" does: "b-a-ra-in", "s-a-wi-t". Now it is borrowed from the
    consonant-only note's own vowel ("u ら" after ぶ) and starts where the opening vowel measurably
    ends (SoundAnalysis::leadInEndMs).
  - D4C's voiced/unvoiced test ran over the oto's whole consonant area, which in VCV sounds reaches
    into the sung vowel; it called 60-90 ms of clearly voiced vowel noise (Teto's "i り", "a うぃ"),
    sung as a crack. Its verdict now only stands where the recording isn't periodic.
  - The rest of "the sound that saved a wretch like me" sounding not quite English is the limit of
    singing English with Japanese sounds; English voicebanks or DiffSinger (M6) fix that.
