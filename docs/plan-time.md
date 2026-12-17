# Time and pitch: plan (17 Dec 2026)

The stage after mixing and routing. Audio follows the song's tempo, and audio can be stretched,
pitched and tuned: loops from a library land in time, a recording survives a tempo change, and a
sung or played part can be corrected. Vocal pitch correction on recorded audio was left for this
stage by `docs/plan-mix.md`, since it needs the same engine work.

## What's there today

- **Every audio clip plays its file as recorded** (`daw/PlainAudio`, #93). Tracktion treats a file
  with a tempo in its name or loop data (an ACID chunk) as a loop to stretch, and asks for the
  élastique Pro stretcher, which Label doesn't ship; such clips played silence until #93 turned
  tempo and pitch following off on every clip.
- **No time-stretcher is compiled in.** Tracktion can use élastique (commercial), Rubber Band
  (GPL or commercial; Tracktion notes it is licensed separately), SoundTouch (LGPL) or
  Signalsmith Stretch (MIT, header-only, bundled with Tracktion in
  `modules/tracktion_engine/3rd_party/signalsmith-stretch`). All are switched off.
- **The Pitch Shift effect** is Tracktion's, which runs on that stretcher. With none compiled in
  its mode is "disabled" (fixed first: step 1).
- **What Tracktion already has** for the rest: per clip, tempo following (`setAutoTempo`), pitch
  following (`setAutoPitch`), a pitch change in semitones (`setPitchChange`), a speed ratio, warp
  markers (`WarpTimeManager`), beat detection (`BeatDetect`) and tempo detection (`TempoDetect`,
  built on SoundTouch's BPMDetect). Those few SoundTouch files (BPMDetect, PeakFinder,
  FIFOSampleBuffer; LGPL-2.1) are compiled into Label already, whatever the SoundTouch switch
  says; `THIRD_PARTY.md` didn't list them (corrected in step 1).
- **Tempo map:** tempo and time-signature changes along the song (Vocal Pro step 6, arranging
  step 2). MIDI and vocal clips follow it; audio clips keep their seconds.

## Steps (recommended order)

1. **A stretcher, and Pitch Shift that shifts.** Compile in Signalsmith Stretch (MIT, no extra
   library or download). The Pitch Shift effect then shifts: a unit test plays a tone through it
   and checks the pitch that comes out (it fails before this step). Songs saved with Pitch Shift
   keep their settings. `THIRD_PARTY.md` lists Signalsmith Stretch and the SoundTouch files.
2. **Follow tempo, per clip.** An audio clip can follow the song's tempo: a "Follow tempo" switch
   on the clip with the clip's own tempo (read from the file's loop data or name, or typed in).
   Off by default for recordings and imported songs; on for files that carry loop data, as loop
   libraries mean them to be used. The clip stretches with every tempo change along the song,
   playback and exports alike. `playAsRecorded` becomes "play as recorded unless the clip
   follows tempo". Saved per clip (format bump with migration: older songs play as recorded).
3. **Stretch and pitch per clip.** Drag a clip's edge with a modifier to stretch it (speed
   ratio); a pitch control in semitones and cents. Quality modes: Signalsmith's default and
   cheaper presets (a setting per clip, default "best").
4. **Tempo detection on import.** Detect a file's tempo (Tracktion's TempoDetect) and offer it:
   "Set the song's tempo to 124?" for the first file in an empty song, or the clip's own tempo
   for "Follow tempo". Detection runs off the message thread.
5. **Warp markers.** Pin moments of a clip (a beat, a hit) to points in the song; detected
   transients offered as markers (BeatDetect). Drawn on the clip; dragged to warp.
6. **Pitch correction on recorded audio.** A vocal or instrument recording shown as notes with
   its pitch curve, in the Vocal Editor's note-and-pitch view; snap notes to the scale, move
   them, flatten drift, with the stretcher's pitch shift doing the work. Analysis off the
   message thread; edits undoable; renders cached like vocal renders.
7. **ARA2.** Look at hosting ARA2 editors (Melodyne and similar): what Tracktion supports, in a
   helper process or not, and the licence terms. A written finding, not a build.
8. **Done when:** golden audio at fixed stretch ratios and pitch shifts (Windows; tolerant
   comparison on other systems where floating point differs); transient alignment tests (a
   click track stretched to a new tempo lands on the beats); a loop from a library plays in time
   at a tempo it wasn't made for; a vocal recording is corrected end to end; CPU figures for 50
   stretched clips recorded.

## Progress and findings

- **Step 1** (#162): Signalsmith Stretch compiled in; Pitch Shift shifts.
- **Step 2** (#163): Follow Tempo per clip (`daw/ClipTempo`, format 12).
- **Step 3**: stretch and pitch per clip (`daw/ClipStretch`, format 13). Ctrl+drag an audio
  clip's edge stretches it (Alt already meant "no snapping", so Ctrl is the stretch modifier;
  Ctrl+Alt still slips); a clip that follows the tempo gets a new own tempo instead of a speed.
  The clip menu's Pitch and Speed… sets semitones, cents, speed (25-400%) and quality (Best =
  Signalsmith's default preset, Faster = its cheaper one). A badge shows speed and pitch.
  - **Finding:** Signalsmith Stretch (1.3.2) shifts a pure tone 1-8 cents sharp, more for low
    tones (measured at -12 to +12 semitones on 180-880 Hz sines; its phase prediction
    interpolates between FFT bins). Fine for clip transposition; for step 6 (pitch correction)
    it matters more: measure on real vocals there, and compare with Rubber Band (the planned
    "High quality" mode) before relying on it.
  - A press inside a clip's dialog (Clip Tempo… since step 2) went to the clip under it, which
    captured the pointer, so the dialog's buttons missed mouse clicks; fixed with this step.

- **Step 4**: tempo detection (`daw/TempoDetection`: Tracktion's TempoDetect, i.e. SoundTouch's
  BPMDetect, on Session's own thread, once per file contents). The first audio file put into an
  empty song at one tempo, playing as recorded, offers its tempo in the status bar ("Set Song to
  120 BPM"); Settings → Editing turns the offer off. Clip Tempo… shows what the file sounds like,
  with Use to put it in the field. Detected tempos fold into 70-180 BPM.
  - **Finding:** exact on generated beats at 90-140 BPM; at 160 it reported 106.67 (two thirds:
    its autocorrelation hears a three-against-two pattern as the beat). So a detected tempo is
    only ever offered, never applied by itself. Real loops: to measure in step 8.
  - **Finding:** BPMDetect asserts on 8 kHz audio and overruns a stack buffer below it (it
    counts in 1 kHz steps), so files under 9 kHz (phone recordings) get no tempo.

## Questions, and the defaults used until decided

Each is built with the default below and a setting where it is a behaviour choice.

1. **Stretcher: Signalsmith Stretch** (MIT, header-only, bundled with Tracktion). Rubber Band is
   GPL (compatible with Label's AGPL) and widely used; it needs its own library build per system,
   and could be added later as a second quality mode once compared by ear on the same material.
   élastique is commercial and stays out.
2. **Follow tempo: off by default**, on for files with loop data. Recordings and songs opened
   from before this stage never change by themselves.
3. **Pitch correction lives in the Vocal Editor's view**, not a separate editor, so notes, pitch
   pen and scale tools are the ones users already know.
4. **ARA2 is a finding first**, built only if hosting fits the helper-process design.
