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
  **Alt+↑** and **Alt+↓** move it.
- An instrument stays first in its strip, and effects stay before the fader. The master's
  effects don't move.
- **Presets**: the bar at the top of an effect's editor has **Presets ▾** to load one and
  **Save Preset…** to save the current settings under a name. This works for every effect,
  built-in or VST3/CLAP. A preset holds the settings only, not the effect's bypass or automation.
  **Delete a Preset…**, at the end of the list, deletes one for good.
- **A/B**: the first switch makes B a copy of A; after that each switch swaps them. Your edits
  change the side that's playing.
- For a VST3/CLAP plugin, whose window is its own, the same bar is under **Presets and A/B…** in
  its menu on the strip.

Loading a preset, switching A/B, moving and copying are each one undo step.

Label's own effects come with presets for common jobs, below yours in the menu: an even vocal, punchy
drums, a hall on a bus (only the reverb, for a send), dub echoes. The arpeggiator's **Repeat the notes**
plays a held drum pad or chord again and again in time.

The built-in effects in **+ Effect** are EQ, Compressor, Limiter, Reverb, Delay, Chorus, Phaser,
Gate, De-esser, Saturation, Filter and Pitch Shift.

- **EQ**: drag a band's point on the curve to move it, scroll over it to make it wider or narrower,
  double-click it for 0 dB.
- **Compressor**: turns down what is louder than **Threshold**, by **Ratio**. **Knee** makes that
  gradual, **Makeup** brings back the level it took, **Low cut** keeps the bass from setting it off,
  and **Mix** blends in the plain sound. It, the Limiter, the Gate and the De-esser show how far they turn the sound down as the song plays.
- **Delay**: set **Note** to keep the echoes in time with the song, or a **Time** of your own.
  **Ping-pong** sends them left and right in turn; **Low cut** and **High cut** make each echo softer.
- **Filter**: low-pass, high-pass, band-pass or notch, 12 or 24 dB. Drag on its picture for the cutoff
  and the resonance.
- **Chorus** and **Phaser**: Rate, Depth, Feedback and Mix, plus Delay and Width (Chorus) or Centre
  (Phaser). **Width** lets the Chorus's left and right move apart, which makes a mono sound wide; at 0% they move
  together, and it only thickens. Songs made before Width have it at 0%, so they sound as they did.
- **Gate**: Threshold, Attack, Hold, Release and Range. Both channels open and close together.
- **De-esser**: Frequency, Threshold and Range. It turns down a band around Frequency when that
  band gets loud, and never boosts anything.
- **Saturation**: Drive and Output. Drive changes the tone and rounds off the peaks; quiet sound
  keeps its level.

### A track's effects side by side

Press **D** (or **Effects** in the status bar) for a panel under the song with the current track's
instrument and effects as cards, in the order the sound passes them. It follows the track you
choose, and takes the mixer's place while it's open.

- Each card has the effect's controls, presets and A/B. A plugin's card opens the plugin's own
  window.
- Drag a card's title to reorder (Alt: copy), or press **Alt+←** or **Alt+→** on it. The instrument stays
  first.
- Click a title to fold its card; the dot bypasses the effect.
- A built-in effect turned back on starts afresh: a Reverb or Delay doesn't play the rest of the tail
  it had when you turned it off. VST3 and CLAP plugins keep what they held.
- **+ Effect** adds one at the end, and so does dragging one in from the browser (B).

## Sidechain: let another track drive an effect

The **Compressor** and the **Gate** can listen to another track or bus instead of their own
track, for a bass that ducks under the kick or a pad that opens with each hit. In the effect's
editor, pick that track under **Key** (**None** goes back to the effect's own track). It's one
undo step.

- The key track's level after its fader counts. A muted key track still drives the effect, so a
  silent trigger track works.
- The list leaves out the effect's own track and any track its sound already reaches, by sends
  or other keys, since that would feed its sound back into its own key.
- Deleting the key track takes the key away in the same undo step.
- Keys work on Label's Compressor and Gate on a track or bus, not on the master or on VST3/CLAP
  plugins.

## Knobs and sliders

- Drag a knob (trim, pan) up or right to turn it up; hold Shift for finer steps.
- A track panned to a side keeps its loudness: what leaves one side makes the other up to 3 dB louder.
  Songs from earlier versions of Label that pan anything keep the panning they were mixed with (up to
  6 dB louder).
- Double-click a knob, fader or send for its normal value.
- The arrow keys move the one you clicked last. Right-click links it to a knob on your keyboard.

## VCA folders, and faders that move together

A folder can be a **VCA**: press the **VCA** button on its strip, or choose **VCA Fader** in the
folder's menu. Its tracks then play straight to where they go instead of being summed through
the folder, and the folder's fader moves each of their faders by the same number of dB, so their
post-fader sends follow. A VCA has no pan and no meter; its mute and solo act on its tracks.
Switching either way keeps the fader's level and its volume curve.

To move several faders at once, **Ctrl+click** strip names in the mixer (Cmd+click on a Mac) to
select them, then drag one of their faders: the others move by as many dB, so their levels stay
the same relative to each other. A fader at the bottom stays there. A plain click on a name
clears the selection. While recording automation, only the fader you drag moves.

## When the sound breaks up

The percentage in the status bar is how much of its time Label needs to make the sound. Near 100% the
sound breaks up, and the gaps since you pressed play are counted beside it. Click it to see which
instruments and effects use the most, and the latency each adds; click one to select its track. Then
freeze that track (below), or choose a larger buffer size with **Audio Settings…** there. A plugin in its own process works
beside Label, so the rows can add up to more than the percentage in the status bar.

## If the sound gets dangerously loud

An effect that goes wrong, or a feedback loop, can grow louder without end, and headphones play
whatever they get. If what goes to your speakers stays far over full scale (eight times, or 18 dB)
for a few milliseconds, Label fades it out at once and keeps it off. A message says so and names
the loudest track if that track is far too loud itself.

- Turn that track down, or take its effect off, then press **Turn Sound On** in the message, or play
  or record again. If the sound is still far too loud, it goes off again.
- A loud mix or a single spike doesn't set it off. Exports are never touched.
- **Settings… → Audio → Safety** switches it off.

## Find out what's causing it

When a part sounds too loud, boomy, muddy, nasal, harsh or sharp and you can't tell which track does it:

1. Drag along the top of the ruler over the part. Without a range, Label looks at the whole song.
2. Choose **Edit → What's Causing This?…**, or right-click the ruler. Playback stops while Label renders each track.
3. Choose what sounds wrong. Label names the tracks behind it, the most important first.

The figure beside a track is how the mix would change without it: **−4.2 dB** under Muddy means 4.2 dB less mud. A
**+** and a striped bar mean the mix gets louder without it, because the track cancels part of another. **Mute** and
**Play** let you hear whether it's right; the mute stays until you take it off.

- The master's effects aren't counted. A track's reverb on a bus is in the bus's own row.
- Differences under 1 dB are greyed: some synths vary that much from one render to the next.

## Mix several tracks as one

At the bottom of each strip in the mixer, below its sends, an arrow says where the track plays: **Master**
at first. Click it and choose a bus, or **New Bus**. Do the same for the other tracks of the group (all
the drums, all the harmonies), and put a Compressor on the bus: it hears them together, and the
bus's fader, pan, mute and solo act on all of them.

- A bus can play into another bus: the drums and the percussion into one rhythm bus, say.
- A send gives a bus a copy, for a shared reverb. An output moves the whole track there.
- Solo a track and the buses it sends to stay on, with only its sound in them, so it keeps its reverb
  and delay. The tracks the solo silences send nothing.
- Solo a bus to hear what its tracks send it, without the tracks themselves. A muted track sends
  nothing, and sends that reach the bus through another bus aren't heard.
- A folder can play into a bus too, from its own strip. (Not a VCA: no sound goes through it.)
- A track in a folder plays into the folder. One in a VCA folder can still choose a bus.
- Exported as stems, each of these tracks goes through its bus's effects on its own.

## Open the song in another program

**File → Export DAWproject…** saves the song as a .dawproject file, which Bitwig Studio, Cubase and
Studio One read. Tracks, folders, buses, sends, notes, audio clips, automation, markers and the tempo
go along. Instruments and effects don't, and a vocal track goes as its notes: export stems too
(Ctrl+E) for how those sound.

## Bring in a song from another program

**File → Import…** (Ctrl+I), or dropping the file on the timeline, takes a .dawproject file: in the
other program, look for an export with that name. Its tracks come in after yours, in one undo step:
folders, effect tracks as buses, sends, volume, pan, mute and solo with their automation, notes and
controllers, and audio clips with their fades and stretching. The audio is copied into the song.

- A song without clips takes the file's tempo, time signatures, markers and master volume as well. One
  with clips keeps its own.
- Plugins don't come along. Tracks with notes play Label's Keys, or its Drums if they are drums, until
  you choose another sound.
- A clip that repeats comes in with its repeats written out.
- Label says what it had to leave out.

## Export sections, or some of the tracks

In the Export window (Ctrl+E):

- **After the last clip**: how long the file goes on after it, so reverbs and long notes finish. A
  song with an end marker stops exactly there instead.
- **Channels**: Mono mixes left and right into one channel.
- The window starts with the choices of your last export.

- **The range** saves exactly the stretch set on the ruler (see [Arranging](arranging.md#the-range)),
  with what still sounds from before it, such as a reverb or an echo. Label plays the song from its
  start to get it, so a range late in a long song takes longer.
- **Sections** saves the full mix as one file per section, from each marker to the next, numbered in
  order. They are cut exactly at the markers, so played one after the other they are the song
  (with Loudness on **As mixed**; a target sets each section to that level on its own). What
  comes before the first marker is a file of its own if anything starts there.
- **Stems** saves a file per track and bus. Open **Every track** under it to untick those you don't
  need.
- **Stems by folder** saves a file per folder, its tracks together through the folder's fader, and
  one for each track outside a folder and each bus.

**Title and artist**, near the bottom, are written into the files for music players to show, in every
format. The title starts as the song's name, and the artist is remembered. Sections and stems get
their own name after the title.

Sections and stems go in a new folder, and the report shows how loud each file came out.

An export sings the song's vocals first: every phrase not sung yet, and a DiffSinger voice's quick,
lower-quality phrases again at full quality. The window counts the phrases ("Singing the vocals
first: 12 of 300 phrases."), and **Cancel** stops the export at once, before any file is written.
A long song on a slow computer takes as long as it needs: the export gives up only if not one
phrase is finished in ten minutes.

## Measure loudness

The master strip shows the mix's loudness while you play: integrated loudness in LUFS (large),
**M** (momentary, the last 0.4 s), **S** (short-term, the last 3 s) and **TP** (true peak). TP
turns red above -1 dBTP, the headroom streaming services ask for.

- Integrated loudness and the true peak start again when you play or record from the top,
  or when you click the readout.
- It measures everything Label plays out, the click and monitored inputs included.
- Silence shows dashes. After you stop, M and S clear once the sound has left their windows.
- With 32 or more outputs open, loudness isn't measured: choose an output pair in
  **Settings…** (Ctrl+,).

To measure the whole song at once, press **Measure Loudness** in the Export window (Ctrl+E). It
renders the song, or the range, without saving a file, and says how loud it is, how high its peaks
go and what streaming services will do with it.

## Bounce a track in place

Choose **Bounce in Place** in a track's colour-bar menu to render it to audio, which frees the
CPU its instrument, voice or effects use. Label renders the track's sound before its fader (its
clips through its input trim and effects) into a new audio track right below it, in the same
folder. The new track keeps the original's fader, pan and sends, so the mix sounds the same. The
original is muted and kept, and its solo moves to the new track. It's one undo step.

You can't bounce a bus, a track with no clips, or a track that is muted or silenced by another
track's solo, and only one bounce runs at a time.

## Freeze a track

Choose **Freeze Track** in the same menu to render its sound once, in the background, and play
that instead of its instrument (or voice) and effects. Its fader, pan, sends, mute and solo stay
live. A snowflake by the track's name shows it's frozen.

- While a track is frozen, anything that would change its sound is locked: its clips and notes,
  voice, trim and effects, and recording onto it. Tempo, time-signature and section changes are
  refused while any track is frozen.
- Click the snowflake, or choose **Unfreeze Track** in the menu, to play it live again, exactly as
  it was.
- With too little room on the disk for the recording, Label says so and doesn't start.
- Freezing and unfreezing are one undo step each. A frozen track stays frozen when you save and
  reopen the song.

### Heavy tracks rest by themselves

A track whose own plugins (VST3, CLAP or Audio Unit) take more than a tenth of the time Label has plays a
finished recording of itself while you work on other tracks. A small moon by its name shows it. Unlike
freezing, nothing is locked: edit it, select its instrument to play it, or open one of its plugins, and it
plays live again.

- Label measures while the song plays. Then save, stop, and leave Label alone for a little while: it renders
  the track twice, and only uses the recording if both are equally loud throughout. A plugin that plays
  differently each time stays live.
- **Rest Now**, in a track's right-click menu, does it without the measuring, for any saved track that uses your
  own plugins, even a light one or one that plays differently each time. Click the moon (or **Play Live** in the
  menu) and the track plays live, and stays so until you choose **Rest Now** or open the song again.
- A track goes to rest while the song is stopped. If its recording is ready, it also does while the song plays, at a
  moment when the track is silent, so you don't hear it change.
- Changing a resting track's sound means the next save, and another quiet moment, before it rests again.
- An instrument track you have selected or armed stays live, so you can play it. So do vocal tracks, buses,
  the master, tracks with a sidechain, and tracks writing automation.
- Click the audio load in the status bar to see which heavy tracks still play live, and why.
- Exports, bounces and freezes always use the plugins themselves.
- **Settings → Editing → Your plugins** switches it off, together with the kept sounds it uses
  ([Your plugins](plugins.md#a-song-with-a-plugin-you-dont-have)).

## Use your keyboard's knobs and faders

Right-click a fader, pan, send or effect slider → **Learn MIDI Control…**, then move a knob, fader
or wheel on your MIDI keyboard. From then on it moves that control, over its whole range. Esc
cancels while Label waits.

- Dotted lines around a slider mean a MIDI control moves it. Right-click it again to learn another
  one, or to forget it.
- One knob can move several controls: teach it to each.
- The control goes to where the knob is as soon as you move the knob.
- Turning knobs is one undo step until you rest for half a second. While the song plays, a track
  in Touch, Latch or Write records the moves as automation.
- The links are saved with the song.
- The keyboard must be on in Settings → MIDI. The knob keeps working for the instrument too (a mod
  wheel still adds vibrato).

## Automate a VST3/CLAP plugin

A plugin's parameters can have automation lanes like Label's own effects. Since a plugin can have
hundreds of them, the lane menu offers those that already have automation or an open lane, and
the control you last moved in the plugin's window, marked "(last moved)". Until you move one, the
menu says to move a control in its window. Touch, Latch and Write record the moves you make in the
plugin's window while the song plays.

This works for plugins running in their own helper process, as they do by default. A plugin
switched to run inside Label gets no new lanes, though one that already has curves keeps them.

## Opening songs in older versions

Songs with VCA folders, frozen tracks or sidechain keys open in older versions of Label, with
some differences: a VCA folder plays as an ordinary folder at the same level (the same mix
unless its tracks send to buses), a frozen track plays live, and a Compressor keyed to another
track listens to its own track.
