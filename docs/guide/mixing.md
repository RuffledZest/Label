# Mixing

How to set levels, shape sound with effects, route tracks to each other, and measure the mix.
Most of this happens in the mixer: press **X** to show or hide it.

## A channel strip's basics

- **Input trim**: the knob on each strip sets the level going into the track's effects, from
  -24 to +24 dB. It comes before every effect, so the effects, the fader and pre-fader sends all
  hear the trimmed level. Double-click it for 0 dB. It can have its own automation lane, **Trim**.
- **Phase invert (Ø)**: next to M and S. It flips the track's polarity, for example for a mic
  that cancels another.
- **Pre-fader sends**: each send has a **Pre** switch. A pre-fader send takes the sound after the
  effects and before the fader, so moving the fader doesn't change what it sends (a headphone
  mix, or a reverb send that keeps its level). Sends are post-fader unless you switch them.

Changes made while the song plays are smoothed, so they don't click.

## Effects

Add an effect with **+ Effect** on a strip, and click an effect to open its editor.

- **Move an effect** by dragging its slot to another place in the strip, or onto another track's
  or bus's strip. A line shows where it will go; **Esc** cancels. Hold **Alt** when you let go to
  put a copy there instead (its settings, not its automation). With an effect focused,
  **Alt+Up** and **Alt+Down** move it.
- An instrument stays first in its strip, and effects stay before the fader. The master's
  effects don't move.
- **Presets**: the bar at the top of an effect's editor has **Presets ▾** to load one and
  **Save Preset…** to save the current settings under a name. This works for every effect,
  built-in or VST3/CLAP. A preset holds the settings only, not the effect's bypass or automation.
- **A/B**: the first switch makes B a copy of A; after that each switch swaps them. Your edits
  change the side that's playing.
- For a VST3/CLAP plugin, whose window is its own, the same bar is under **Presets and A/B…** in
  its menu on the strip.

Loading a preset, switching A/B, moving and copying are each one undo step.

The built-in effects in **+ Effect** are EQ, Compressor, Limiter, Reverb, Delay, Chorus, Phaser,
Gate, De-esser, Saturation, Filter and Pitch Shift.

- **Chorus** and **Phaser**: Rate, Depth, Feedback and Mix, plus Delay (Chorus) or Centre
  (Phaser). The Chorus moves both channels together, so it thickens a sound but doesn't widen it.
- **Gate**: Threshold, Attack, Hold, Release and Range. Both channels open and close together.
- **De-esser**: Frequency, Threshold and Range. It turns down a band around Frequency when that
  band gets loud, and never boosts anything.
- **Saturation**: Drive and Output. Drive changes the tone and rounds off the peaks; quiet sound
  keeps its level.
