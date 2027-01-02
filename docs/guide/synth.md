# The synth, chords and the arpeggiator

Label's own **Synth** plays the keys, bass, lead and pad tracks. Select the track and press **D**, or
click **Synth** on its strip in the mixer, for its panel. To start from a finished sound, pick one
under Instruments in the [browser](browser.md) (B).

## Build a sound

- **Oscillators**: up to four, one tab each. Choose the wave (sine, triangle, saw, square, noise) or
  **Off**. **Tune** and **Fine** set its pitch, **Level** and **Pan** its place in the sound.
  **Width** is for the square wave.
- **Voices** plays several copies of the wave together; **Detune** and **Spread** set how far apart
  they are in pitch and between the speakers.
- **Filter**: low-pass, high-pass, band-pass or notch, 12 or 24 dB. **Cutoff** and **Resonance** set
  what it takes away. **Envelope**, **Key** and **Velocity** say how much the filter envelope, the
  note and how hard you play move it.
- **Envelopes**: one for the volume, one for the filter. Drag the points on the picture, or turn
  Attack, Decay, Sustain and Release.
- **Playing**: **Poly** for chords, **Mono** for one note at a time, **Legato** to slide between
  joined notes. **Glide** sets how long the slide takes.
- **Drive**, **Chorus**, **Delay** and **Reverb** each have a switch.

Save a sound with **Save Preset…** at the top. The knobs work as in [Mixing](mixing.md#knobs-and-sliders).

## Play chords with one finger

Add **Chords** with **+ Effect** on an instrument track. Each key you press, or each note in a clip,
plays a whole chord.

- **Chord**: **Triad in key** and **Seventh in key** use the notes of the **Song's key**, so every key fits,
  and a black key outside it plays the note below. The others (Major, Minor 7th, Suspended 4th…) are the
  same chord on every key.
- **Shape**: **Close together** keeps the notes near each other from one chord to the next, as a pianist's hand
  would. The others put the root at the bottom, or turn the chord over once or twice.
- **Strum** plays the notes one after another, like a guitar. **Bass note** adds the key you press an octave
  lower.

It goes before the arpeggiator, so with both, one finger plays an arpeggio. Clips keep the notes you
played: change the chord or the song's key afterwards and the whole part follows.

## Play a chord as an arpeggio

Add **Arpeggiator** with **+ Effect** on an instrument track. It plays the notes you hold, or a
chord in a clip, one after another in time with the song.

- **Rate**: from 1/2 to 1/32, with triplets. **Swing** makes every second note late.
- **Order**: up, down, up and down, as played, random, or the whole chord on each step.
- **Octaves** repeats the notes one to four octaves up. **Length** makes them short or joined.
- **Hold** keeps the chord going after you let go, until you play another.

## Volume and expression

All of Label's own instruments, the drums included, follow MIDI's **Volume** (CC 7) and **Expression**
(CC 11): a keyboard's slider or pedal, the fades in a MIDI file, or a lane you draw under the piano roll
(**Expression** is a tab there, Volume is under **More**). Volume at 100 leaves the sound as it is, and so does
Expression at 127. After you stop or jump, the next note starts from those again unless the clip says otherwise.

A song saved by an older Label that already has such a lane keeps playing as it did, without them.

## Japanese instruments

The browser's Instruments, and **Change Sound…**, have a koto, a shamisen, a biwa, a shakuhachi, a
shinobue and [taiko drums](drums.md). Label calculates their sound; they aren't recordings. Their knobs
are on the instrument's card (D), and each can be automated:

- **Breath** (shakuhachi, shinobue): the air in the sound. At 0% there is only the tone; 50% is a player's
  normal; 100% is very airy.
- **Vibrato** (shakuhachi, shinobue): comes in by itself on long notes. A keyboard's mod wheel adds more.
- **Buzz** (koto, shamisen, biwa): the string rattling against the bridge or the neck, which the biwa and
  the shamisen are known for. The koto starts without it.
- **Ring** (koto, shamisen, biwa): how long the strings sound.
- **Room**: the space it plays in. At 0% it is dry, for effects of your own.
- **Level**: how loud it is.

The flutes play one note at a time, as real ones do. Notes that touch are played in one breath, sliding
from one to the next; leave a small gap for a new breath. For two parts, use two tracks. All of them follow
pitch bend, two semitones each way.
