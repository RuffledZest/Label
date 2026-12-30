# Time and pitch

How to make an audio clip play in time with your song, stretch it, change its pitch, and find
the tempo of a file you import. Everything here is in an audio clip's menu (the ▾ on the clip)
unless it says otherwise.

## Tap the song's tempo

Press **T** in time with the music, or click **BPM** in the transport bar (it says **Tap** under the
pointer). The tempo box shows what you are tapping from the second tap on, and the tempo at the
playhead is set once you stop: one undo step. A pause of two seconds, or taps at another speed, start
a new count.

## Change tempo along the song

Double-click the **Tempo** lane under the ruler, type a tempo and press Enter: the song plays at it
from there. Drag the flag to move it, and press Delete to remove it.

To speed up or slow down gradually, right-click the flag the change starts from and choose **Glide to
the Next Tempo**. A wedge joins the two flags and the tempo box follows it as the song plays. Choose it
again to go back to a sudden change. MIDI and DAWproject exports carry the glide too.

The range on the ruler (see [Arranging](arranging.md#the-range)) and an end you placed with **End the
Song Here** stay on their bars when you change the tempo, by any of these ways or by tapping: a range
over bars 9 to 17 still covers bars 9 to 17 at the new tempo, so it gets longer or shorter in seconds.
They move in the same undo step as the tempo.

## Make a clip follow the song's tempo

1. Open the clip's menu and choose **Follow Tempo**.
2. Choose **Clip Tempo…** and type the tempo the file was played at, in BPM. Then press
   **Follow at This Tempo** (or Enter).

The clip now plays faster or slower so its beats land on the song's beats, at the same pitch,
and it stretches again whenever the song's tempo changes. Its length changes to fit.

- If you turn Follow Tempo on without giving a tempo, the clip uses the song's tempo where it
  starts, so nothing changes until the song's tempo does.
- If the file carries loop data that says its tempo (as loop libraries write), the clip follows
  at that tempo as soon as you import it, and Clip Tempo… mentions the file's own tempo.
- Other files play as recorded until you turn Follow Tempo on.
- While a clip follows, a badge on it shows its own tempo.

Turn Follow Tempo off to play the file as recorded again.

## Stretch a clip

Hold **Ctrl** and drag a clip's left or right edge. The clip plays the same part of its file
over the new length, faster or slower, at the same pitch.

- On a clip that doesn't follow the tempo, speed goes from 25% to 400%; the drag stops at those
  limits.
- The drag snaps like a trim. Hold **Alt** as well while dragging for no snapping.
- On a clip that follows the tempo, stretching gives it a new tempo of its own instead (twice as
  long plays at twice the tempo). There the drag stops when that tempo reaches 30 or 400 BPM.
- Ctrl+click without dragging still adds the clip to the selection or takes it out.

## Change pitch and speed

Choose **Pitch and Speed…** in the clip's menu:

- **Pitch**: whole semitones, up to 24 either way. **Fine**: cents, -99 to 99. A pitch change
  keeps the clip's length.
- **Speed**: in %. A speed change keeps the pitch. It's off for a clip that follows the tempo,
  since its speed comes from the tempo there.
- **Quality**: **Best**, or **Faster (less CPU)** for songs with many stretched clips.

**Apply** makes the change in one undo step. **Reset** puts pitch and speed back to the
original straight away.

The badge on a clip shows its speed when it isn't 100% (or its own tempo when it follows), and
its pitch change, such as "+3 st" or "+3 st 50 c". Point at the badge for a description.

## Find a file's tempo

- **When you import:** put an audio file into an empty song and Label listens for its tempo in
  the background. If it differs from the song's, the status bar says "<file> sounds like 120 BPM"
  with **Set Song to 120 BPM** (one undo step) and a close button (**Not now**). A detected tempo
  is only offered, never applied by itself.
- **In Clip Tempo…:** the dialog says what the file sounds like, with **Use** to put that tempo
  in the field.
- **When the guess is a multiple:** a detector often hears half, double or two thirds of the
  real tempo. The **÷2**, **×2**, **×2/3** and **×3/2** buttons next to a detected tempo change
  it: in the status-bar offer they change what Set Song sets (the song is untouched until you
  press it), and in Clip Tempo… they step the tempo in the field. A step that would leave the
  allowed range is off.
- **To stop the offers:** open **Settings…** (Ctrl+,), go to **Editing**, and turn off
  **Offer an imported file's tempo**.

## Pin moments with warp markers

On a clip that follows the tempo, double-click its waveform to add a warp marker there. A marker
pins that moment of the file (a hit, a beat) to a point in the clip; between markers the file
plays faster or slower, at the same pitch.

- Drag a marker's handle on the clip's bottom edge to move where that moment plays (hold **Alt**
  for no snapping). The waveform redraws as you drag.
- With a marker focused, the arrow keys move it 10 ms (with **Shift**, 100 ms).
- Double-click a marker or press **Delete** to remove it. **Remove Warp Markers** in the clip's
  menu removes them all.
- A marker moves only between its neighbours, so no part plays faster than 4x or slower than
  0.25x.

On a clip that doesn't follow the tempo, double-clicking the waveform tells you to turn on
Follow Tempo first.

Select a clip that follows the tempo and Label finds the hits in its audio (drum hits, the start
of each note): each shows as a faint line with a faint handle on the bottom edge. Click a handle to
make that hit a warp marker, exactly where it starts. The first time a file is looked at, the hits
take a moment to appear.

## Quantize a recording

**Quantize Audio…** in an audio clip's menu puts a loose performance in time. Label finds the hits
(drum hits, the start of each note) and pulls each one to the nearest line of the grid you choose,
with a warp marker. The audio between two hits plays a little faster or slower to fit, at the same
pitch; nothing is cut.

- **Grid:** the note value to line up with. Choose the smallest one that is really played: on a grid
  that is too fine, a late hit goes to the wrong line.
- **Strength:** how far of the way each hit goes. Below 100% the playing keeps some of its feel.
- **Drums recorded with several microphones:** select all their clips, right-click one and choose
  Quantize Audio… there. All of them move by the same amounts, so the microphones stay in step.
- When two hits are nearest the same line, the closer one goes to it and the other keeps its distance.
- To adjust a hit afterwards, drag its marker. Ctrl+Z undoes the whole step.

It works on sharp starts (drums, guitar, bass, piano). Clips that repeat, reversed clips and take
folders can't be quantized until that is undone. Like any warp marker, it makes the clip follow the
song's tempo.

## Correct the pitch of a recording

Choose **Edit Pitch…** in an audio clip's menu to see what was sung or played in it: Label finds
the notes and the pitch line (the first time a file is looked at, this takes a moment) and shows
them over a keyboard, below the arrangement, as the Vocal Editor shows a vocal clip's notes.

- Each note is a bar on its pitch's row; one sung a little sharp or flat sits between rows.
  Point at it to see its name and how far off it is ("A3 +12¢").
- The white line is the pitch as it sounds, with gaps where there is no pitch (an "s", a breath,
  silence).
- **Drag a note up or down** to move it: it lands on a whole semitone. Hold **Alt** to move it
  freely, to the cent.
- **Double-click a note** to tune it to the nearest note of the scale chosen in the view's bar
  (**Chromatic**, the default, is any semitone; or choose a key and **Major**, **Minor**,
  **Harmonic minor**, **Major pentatonic** or **Minor pentatonic**). Notes outside the scale are
  striped. The key is the song's: it's saved with the song, shared by every clip's pitch view,
  and choosing it can be undone.
- **Tune All** moves every note toward its nearest note of the scale by the amount beside the scale
  (100% all the way, 75% or 50% for a lighter touch), from where each note is now. **Reset** puts
  them all back as recorded (pitch and drift).
- **Flatten Drift** holds every note on its own pitch where the singer slowly wandered sharp or
  flat during it, by the same amount (100%: level; 50%: half the wander left). Vibrato isn't
  drift: it stays as sung. A flattened note has a line through it, and the white line shows the
  pitch as it now sounds. Flattening and moving go together: a flattened note can still be moved
  or tuned.
- **Compare** plays the recording as it was sung, your edits kept; press it again for the
  corrected audio. It isn't an edit (no undo step) and isn't saved. It ends when the view closes,
  and an export always has your corrections (exporting ends Compare).
- With a note focused, **↑** and **↓** move it a semitone (with **Shift**, 10 cents), **F**
  flattens its drift (press it again for the drift as sung), and **Delete** puts it back as it was
  sung.
- Each change is one undo step. The clip plays the corrected audio once Label has made it ("Making
  the corrected audio…" shows meanwhile); its timing and length don't change, and a voice keeps its
  own character (its vowels aren't moved with the pitch).
- **−** and **+** zoom; the view opens with the whole clip in it. **Esc** closes it.

## Turn a melody into notes

Hum, sing or whistle an idea into an audio track, then right-click the clip → **Melody to Instrument
Track**. Label listens for the notes and writes them on a new track below, for a synth to play.
**Melody to Vocal Track** does the same for a voice: every note starts as "a", so add your lyrics.

- It hears one note at a time: a voice, a flute, a bass line. Chords and drums don't work.
- The notes keep your timing. **Quantize** in the piano roll moves them onto the grid.
- Humming a little sharp or flat throughout is fine: Label goes by how the notes sit to each other.
- The clip's trim, repeats, speed, pitch and pitch edits all count. It's muted, not removed, and one
  undo takes everything back.

## Opening songs in older versions

Songs with clips that follow the tempo, stretched or pitched clips, warp markers or pitch
corrections need this version of Label to open.
