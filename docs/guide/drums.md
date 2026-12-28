# Drums

How to add a drum kit, put in a beat, which note plays which drum, and how the hi-hats behave.

## Add a drum track

- **+ Track → Instrument: Drums**, or drag **Drums** from the browser (B, Instruments) onto the
  song.
- Double-click the track's lane to make a clip, and open it to put in a beat (below).

## Play it

Select the track, then use whichever is at hand. **R** records what you play, and **Capture MIDI**
keeps what you played without recording.

- **The computer's keys**: press Ctrl+K. A is the kick, S the snare, T the closed hi-hat and U the open
  one; the pads show their key while it's on.
- **The pads** on the instrument's card (D): press nearer the top for a louder hit.
- **A MIDI keyboard or pads**: they start at C2 (below).

## Choose a kit

**Kit** on the instrument's card (D) picks the drums the pads play. All kits have the same drums on
the same notes, so a beat you have changes its sound and nothing else. Pads with a sound of yours
keep it.

- **Standard Kit**: a clean acoustic-style kit.
- **Boom Kit**: electronic, with a long low kick, ringing hi-hats and round toms.
- **Dance Kit**: a hard kick, bright hi-hats and a wide clap.
- **Lo-Fi Kit**: the standard one, lower, duller and grainy, as an early sampler played it.
- **Taiko**: Japanese drums. The kick is the big o-daiko, the toms are nagado-daiko from low to high, the
  snares the high, dry shime-daiko, the rim and the clap wood on wood, the hi-hats small hand cymbals,
  the crash a gong and the ride a hand gong.

The browser's Instruments has each as an instrument of its own too, under Drum kits (Taiko under
Japanese instruments).

## Put in a beat

A drum clip opens on the step grid: a row for each drum, by name, and a cell for each step.

- **Click** a step to add a hit, and a hit to take it out. **Drag** along the row to fill or empty
  several; drag back to change your mind before you let go.
- **Drag a hit up or down** to make it louder or quieter. With several hits selected (Ctrl-drag
  a box; Shift adds to it), they all change together.
- **Step 1/16** in the editor's bar sets the length of a step: 1/4 to 1/32, and triplets.
- Steps past the clip's end make the clip longer. To repeat a bar, select its hits and press
  Ctrl+D: they come again in the next bar (or the next beat, when they fit in one).
- **Right-click a drum's row**, or its name, to fill every 2, 4 or 8 steps, move the whole row a step
  earlier or later (what leaves one end comes in at the other), or clear it. Right-click selected
  hits for the same menu as in the piano roll.
- **Quantize** and its swing move the hits onto the steps, or off them.

The steps are ordinary notes. **Notes**, beside **Steps**, switches to the piano roll, where hits can
be moved, and placed off the grid with Alt. A hit you played a little early or late keeps its timing:
the step grid shows it in the nearest step, and the piano roll exactly where it is.

## Which note plays what

Notes are named as the piano roll names them, with their MIDI number.

| Note | Drum | Note | Drum |
| --- | --- | --- | --- |
| C2 (36) | Kick | G♯2 (44) | Pedal hi-hat |
| C♯2 (37) | Rim | A2 (45) | Low tom |
| D2 (38) | Snare | A♯2 (46) | Open hi-hat |
| D♯2 (39) | Clap | B2 (47) | Low mid tom |
| E2 (40) | Tight snare | C3 (48) | High mid tom |
| F2 (41) | Low floor tom | C♯3 (49) | Crash |
| F♯2 (42) | Closed hi-hat | D3 (50) | High tom |
| G2 (43) | High floor tom | D♯3 (51) | Ride |

This is the General MIDI order. Importing a MIDI file puts its drums (channel 10) on a Drums track,
and exporting MIDI puts a Drums track on channel 10, so the drums stay drums in other programs.
A drum clip shows only the kit's rows, as a note anywhere else is silent. If a clip has such notes already
(an imported file with more percussion than the kit), their rows show too, hatched, with the notes as
outlines: drag them to a drum, or delete them.

## Your own sounds

The kit's card (D) shows its sixteen pads, the lowest note at the bottom left. Press one to hear it
and choose it; the arrow keys move between them.

- **Put a sound on a pad**: drop an audio file on it, from the browser (B) or from the computer's
  own file window, or choose the pad and press **Load Sound…**. Several files fill the pads after it
  too. The files are copied into the song, so it plays on another computer; saving the kit as a
  preset keeps them with the preset.
- **The part that plays**: a pad with a file shows its waveform. Drag the two ends, or move them with
  the arrow keys (Shift: finer), to skip a slow start or fix a slice that was cut late.
- **Level**, **Pan** and **Tune** are the pad's own, on top of the kit's. **Decay** shortens the
  sound; all the way right it plays as recorded. Double-click a knob to put it back.
- **Stops with**: pads in the same group stop each other, as the hi-hats do.
- **Stop when the note ends**: for loops and long sounds; off, a hit rings to its end.
- Click the pad's name to change it. **Reset** brings back the kit's own sound and settings.
- A sound longer than 30 seconds is cut there.

## Slice a loop onto the pads

Right-click an audio clip → **Slice to Drum Pads**. Label finds the clip's hits, puts each on a pad
of a new drum track below it, and adds a clip that plays them in the loop's order. At the loop's own
tempo it sounds as before; now you can move, swap, repeat or leave out hits in the piano roll, play
them from the keyboard, or change the song's tempo without stretching the sound.

- The audio clip is muted, not removed. One undo takes everything back.
- It slices what the clip plays: trim it first to use part of a file.
- With more than sixteen hits, the loudest are cut at and the quiet ones stay in the slice before.
- The slices stop each other. For hits that ring over the next, set their pads' **Stops with** to none.
- The drum track starts with a plain fader and no effects; the clip's gain and pitch go along.
- A take folder is flattened first, and a reversed clip has **Reverse** turned off first.

## Turn a beat into notes

Beatbox a beat, tap it on a table, or use a drum loop: right-click the audio clip → **Beat to Drum
Track**. Label writes a kick, snare or hi-hat for each hit on a new Drums track below, so you can
change the kit and edit the beat. The recording is muted, not removed.

- The harder a hit, the harder its note.
- It writes one drum per hit: a hi-hat played together with a kick is left out. Toms and cymbals
  become the nearest of the three. A hit that got the wrong drum can be dragged to the right row.
- The notes keep your timing. **Quantize** in the piano roll moves them onto the grid.

## How it plays

- A hit rings to its end, however short its note is. Velocity sets how loud it is.
- The closed and pedal hi-hats stop the open one, as on a real pair.
- **Level** and **Tune** (12 semitones up or down) on the instrument's card (D) change the whole
  kit, and both can be automated. A hit keeps the tuning it started with.
- Add effects after it as on any track.
