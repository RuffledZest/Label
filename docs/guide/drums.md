# Drums

How to add a drum kit, which note plays which drum, and how the hi-hats behave.

## Add a drum track

- **+ Track → Instrument: Drums**, or drag **Drums** from the browser (B, Instruments) onto the
  song.
- Double-click the track's lane to make a clip, open it, and draw notes in the piano roll. A MIDI
  keyboard or musical typing plays the drums too.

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
Notes outside the table are silent.

## How it plays

- A hit rings to its end, however short its note is. Velocity sets how loud it is.
- The closed and pedal hi-hats stop the open one, as on a real pair.
- **Level** and **Tune** (12 semitones up or down) on the instrument's card (D) change the whole
  kit, and both can be automated. A hit keeps the tuning it started with.
- Add effects after it as on any track.
