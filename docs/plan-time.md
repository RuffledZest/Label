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
- **Step 5** (in progress): warp markers.
  - **Finding (Tracktion as bundled, Dec 2026):** its warp markers don't work as they are, on any
    of its three playback paths. Measured with a click every 0.5 s and the file's 1.0 s pinned to
    1.5 s on the clip (`tests/unit/WarpMarkerTests.cpp`, "warp probe"):
    1. A clip that doesn't follow the tempo ignores the markers (the real-time node for it is
       built without the warp map).
    2. A clip that follows the tempo, played in real time, warps, but each speed change lands
       about 100 ms late (the stretcher's buffer): clicks 50 ms early before the marker, 16 ms
       late after it.
    3. The rendered copy (Tracktion's default for a stretched clip) is made once when warp time is
       turned on and not again when markers are added, removed or moved; with warp time on it also
       runs 0.25% fast (a 4 s clip 9 ms short). Adding or removing a marker doesn't mark the clip
       changed at all (only moving one does).
  - **Decision:** fix Tracktion's real-time warp in a patch rather than render warped copies in
    Label: markers stay in Tracktion's saved state with undo, and a drag is heard at once. Warped
    clips follow the tempo and play in real time (the paths Tracktion warps on). Patch 0007
    (`patches/README.md`): the speed for each chunk going into the stretcher is aimed at where it
    will come out, the stretcher's output latency ahead (aiming at its whole latency, or none, put
    clicks tens of milliseconds off: the change plays after the output latency only). Clicks now
    land within 1 ms of the markers, three markers in a row and from a trimmed start included;
    a tone keeps its pitch. Worth offering upstream (asking first).
  - **Finding:** Tracktion's real-time stretch was off whenever a clip didn't play at speed 1,
    warp or not: a clip following the tempo started 94 ms early at half speed, 47 ms late at
    double (210 ms off from a trimmed start). Its reader primed at speed 1 and took the clip's
    speed a stretcher's latency later. Clips normally play Tracktion's rendered copy, so nobody
    heard it; warped clips play in real time. Patch 0007 now gives that reader a map from output
    frames to source frames (the speed, or the warp), so both land within 1 ms.
  - **Built:** `daw/WarpMarkers` (add where it plays now, move between neighbours within
    0.25x-4x, remove, clear, restore), format 14 (`warp` on audio clips), command `clip.warp`.
    The first marker turns Follow Tempo on at the own tempo that keeps the clip's speed; Play as
    Recorded drops the markers; a warped clip can't be reversed. On the clip: a line and a handle
    per marker (drag, arrow keys, double-click or Delete removes); double-clicking the waveform
    of a clip that follows the tempo adds one (on one that doesn't, it says to turn Follow Tempo
    on, rather than turn it on by a slip); the clip menu's Remove Warp Markers.
  - **Found in review, fixed:** Tracktion makes a clip's warp state through the undo manager the
    first time it is asked for and keeps its manager for the clip's life, so undoing the first
    marker left the manager holding state no longer in the clip (Label now makes that state
    outside the undo history). A song opened while a warped clip's file was missing dropped its
    markers, and the next save lost them (now kept and saved as they were). A tempo step inside
    a clip playing in real time skipped audibly (patch 0007 now catches up over twice the
    stretcher's latency). Restore leaves out markers that would play a stretch past 0.25x-4x.
  - **Known, later:** a warped clip runs two stretchers (its warp and the tempo), twice the CPU
    and more smearing on hits than one; handles and double-clicks map with the clip's speed at
    its start, so with tempo changes inside a clip they are a little off.
  - **Built (detected hits):** `daw/Transients` finds the hits in a file (spectral flux over
    semitone bands, relative to the file's peak, each hit then placed at the steepest rise of the
    waveform near it), on the tempo thread, once per file contents; command `clip.transients`. A
    selected clip that follows the tempo shows them as faint handles; a click makes one a marker.
    Tested on generated sounds (`tests/unit/TransientTests.cpp`): clicks found to the sample,
    kicks, hi-hats and plucked notes within 2-6 ms, a hit over a ringing note, files 40 dB quieter,
    and no hits in 20 s of steady noise or in a tone with vibrato. Tracktion's own detector
    (WarpTimeManager's transient job) wasn't used: it runs as a render job for one clip and is
    only polled for being done. Real recordings: to measure in step 8.

- **Step 6** (in progress): pitch correction on recorded audio, in parts:
  1. **Find the pitch and the notes** (this part): `daw/AudioPitch`, command `clip.pitch`.
  2. **Show them:** an audio clip opens in the Vocal Editor's note-and-pitch view (decision 3)
     with its detected notes and pitch curve over the waveform, read-only.
  3. **Correct:** move a note's pitch (snapping to semitones), "correct to the nearest note" with
     an amount, flatten drift; per clip, saved with a format bump, undoable; rendered on a worker
     thread into a cached file with the stretcher shifting each note, playback plays the render
     (a bypass to compare). Golden test in cents (the render equals what was asked).
  4. **Scale snapping** from a song key, notes outside it shaded; unvoiced parts ("s", breaths)
     never shifted.
  - **Built (part 1):** WORLD's Harvest (already in Label for UTAU) gives the pitch every 5 ms,
    in 10 s parts with 0.5 s either side (memory stays small; a stop is quick). Two findings:
    Harvest calls some noise voiced (an "s" came out as 170-430 Hz), so a pitch counts only
    where the sound repeats at its period (normalised correlation 0.5 or more); and it found no
    pitch at all for a voice at 877-881 Hz (A5) until the signal was low-passed at 3 kHz first
    (Harvest brings the signal down to ~8 kHz itself, and harmonics above 4 kHz folded back as
    tones that aren't harmonics). A voiced stretch is cut into notes where the median pitch of
    the 120 ms before and after a moment differ by 70 cents or more (vibrato stays one note);
    the cut goes where the pitch crosses halfway; none in a stretch's first or last 100 ms
    (scoops and fall-offs belong to their note); neighbours under 70 cents apart are one note;
    a piece under 60 ms joins the neighbour nearer its pitch. Tested on a synthetic singer
    (`tests/unit/AudioPitchTests.cpp`): 82-1047 Hz within 5 cents frame by frame; a legato
    melody's notes within 20 ms and 5 cents; vibrato of 50 and 80 cents stays one note; "s"
    between notes; silence, noise and a 40 ms blip have none; 25 s across three parts; 22-96 kHz.
    Notes shorter than ~120 ms in a fast run merge with a neighbour (to look at with real
    singing). Real recordings: to measure in step 8.
  - **Built (part 2):** Edit Pitch… in an audio clip's menu opens its pitch view in the editor's
    place (`ui/src/pitch`): the piano roll's frame and 14 px semitone rows, the found notes as
    bars on their pitch (between rows when off a semitone; the tooltip names it, "A3 +12¢"), the
    pitch curve over them broken where the sound isn't voiced, a ruler in the song's time, the
    playhead, zoom, expand, Escape to close. Everything is drawn where the clip plays it (trim,
    speed and warp markers) and at the pitch it sounds (the clip's own pitch change added). Rows
    cover what was found with three semitones to spare, at least two octaves. A reversed clip
    says it can't be shown.
  - **Built (part 3):** `daw/PitchRender` renders a recording with stretches moved in pitch
    through Signalsmith Stretch at its own speed: primed by its latency so the copy lines up
    sample for sample, the transposition set every 128 samples and aimed the stretcher's output
    latency ahead (without that, a shift landed 65 ms late), formant correction on, 20 ms ramps.
    Measured on a harmonic tone: within 2.6 cents of the target, the rest within 0.1, shift edges
    within 5 ms. `daw/PitchEdits` keeps a clip's edits (one per moved note: [start, end,
    semitones] of the recording) through the undo history; the clip plays a corrected copy made
    on the pitch thread into the song's pitch/ folder, named by the recording's name and size
    and the edits, so undo goes straight back to a copy made before. The swap follows the edits
    outside the undo history (synced after any change of edits and when a song opens). Format 15
    (`pitchEdits`; `source` stays the recording); Save As and templates take pitch/ along. The
    view: drag a note (whole semitones; Alt: free), double-click to tune, arrows, Delete, Snap All,
    Reset. End to end (e2e): a C4 dragged up a row exports as 277.2 Hz, the A3 beside it as 220.0,
    the same length; undo plays the recording again, redo the copy at once.
  - **Built (part 4):** a key and scale in the view's bar (Chromatic by default; Major, Minor,
    Harmonic minor, Major and Minor pentatonic), remembered while Label runs; notes outside it
    striped; double-click and Tune All tune to its nearest note (a tie goes down), Tune All by
    100%, 75% or 50% from where each note is now; Compare (clip.pitchCompare) plays the recording
    with the edits kept, outside the undo history and not saved.
  - **Built (drift):** an edit may also flatten its stretch's drift by 0-1 (a fourth value,
    format 16): the pitch averaged over 0.2 s twice (no 5 Hz left in the first average, so
    vibrato at 5-7 Hz stays) is pulled toward the stretch's centre (the median of its middle, as a
    note's pitch), with the shift's ramps reaching past the stretch's ends (else a flattened
    note's end stepped by up to a semitone in 5 ms). Only frames within a semitone of the centre
    are averaged: a tracker's octave slip of 30 ms moves the fix by under 10 cents, of 100 ms
    under 25 (counted in, it pulled it by semitones); where under a quarter of the window has
    pitch, the fix fades. The render finds the recording's
    pitch again (`audiopitch::listen`, the same tracker on the same file) and adds the fix,
    linear between 5 ms frames, to the shift it sets every 128 samples. The view draws the curve
    with the same maths (`pitch.ts` driftFix; a unit test and a UI test pin the same figures for
    the same input). Measured on a tone wandering 40 cents either way every 2 s: rendered within
    4 cents top to bottom (from 80), moved or not. View: Flatten Drift (by the tuning amount), F on
    a note, a level line on flattened notes.
  - **Built (key):** the key and scale are the song's (`daw/SongKey`, `song.setKey`, one undo step;
    optional "key": { root, scale } in project.json, no format bump: older builds ignore it and
    open the song keyless). The AI assistant is told the key the user chose, beside the key it
    hears in the notes.
  - **Next:** real singing (step 8). Known: the whole
    recording is rendered again for each set of edits (fine for a vocal take; long files are
    slower), and a recording replaced by another of the same name and size isn't noticed.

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
