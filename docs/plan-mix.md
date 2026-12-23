# Mixing and routing: plan (14 Dec 2026)

The stage after arranging and editing (`docs/plan-m7.md` "Decided", item 4: "sidechain, pre/post
sends, LUFS meters, de-esser/gate/saturation/chorus, vocal pitch correction, the instrument
browser, a drum machine"). This stage covers the mixing and routing half: a full song should be
mixable without leaving Label. Instruments, the browser and a drum machine come with sounds,
later; vocal pitch correction on recorded audio needs time-stretch and comes with it.

## What's there today

- **Channel strip:** fader, pan, mute/solo, meter, inserts (built-in effects, VST3, CLAP), sends to
  buses. Sends are always post-fader (`daw/Sends`: the Aux Send sits after volume/pan).
- **Buses and folders:** buses with effects; folder tracks sum their tracks through their fader
  (arranging step 4b) and have volume/pan lanes.
- **Automation:** volume, pan, sends and built-in effect parameters; read/touch/latch/write.
  Third-party plugin parameters can't be automated (they run in helper processes).
- **Meters:** peak meters per strip and on the master; loudness (LUFS, true peak) only in the
  export report.
- **Effects:** EQ, Compressor, Limiter, Reverb, Delay, Filter, Pitch Shift. (Chorus and Phaser
  came in step 6a, #136; Gate, De-esser and Saturation in step 6b, #139.)
- **No** sidechain, pre-fader sends, phase invert, input trim, VCA faders, plugin presets or A/B,
  effect reordering by drag, freeze or bounce in place.

## Steps (recommended order)

1. **Channel basics.** Per send: pre- or post-fader (a toggle on the send; post by default).
   Per track: input trim (-24..+24 dB, before the inserts) and phase invert (Ø), in the strip's
   header. Saved per track; automation of trim like volume.
2. **Effect chain.** Drag inserts to reorder (also between tracks with Alt: copy). Bypass shown on
   each slot. Plugin presets: save/load a plugin's state by name (Label's own preset folder, any
   format), and an A/B compare per plugin window. Channel-strip presets (the whole insert chain
   and sends layout) saved and applied like track templates.
3. **Sidechain.** The Compressor (and the new gate, step 6) gets a sidechain input picked from any
   track or bus ("Key: Kick"). Third-party plugins with a sidechain bus get the same picker when
   they run inside Label; in a helper process it follows once the helper carries a second input.
4. **VCA faders and groups.** A folder can be a VCA (its fader scales its tracks' faders without
   summing them), a setting on the folder. Selecting several faders moves them together (relative).
5. **Live loudness.** Momentary/short-term/integrated LUFS and true peak on the master strip (and
   in a bigger meter panel), reset on play-from-start.
6. **New effects, to the standard of the existing ones.** Chorus and Phaser (as built in #136:
   Label's own, on JUCE's `dsp::Chorus` and `dsp::Phaser`, because Tracktion's keep their settings
   outside automatable parameters), a gate (with sidechain), a de-esser and a saturation (Label's
   own DSP, golden audio for each).
7. **Plugin automation.** Any VST3/CLAP parameter gets a lane: parameter changes go to the helper
   as timestamped events per block; touch/latch/write read the plugin's own gestures back.
   First part as built: a plugin in a helper offers lanes for its automated parameters and the
   one last moved in its own window (it may have hundreds); curves play and record like a
   built-in effect's (the helper reports the plugin's gestures). Each block Label hands the helper
   carries the parameter changes Label made before it (protocol v4: a ring of changes in shared
   memory), applied just before that block, so automation lands with its block however far
   behind the helper runs; changes in blocks it skips arrive with the next one it plays. An automated plugin saves its settings
   as of its last real change (IsolatedPlugin::settledState), so playing doesn't change the saved
   song; lanes are saved under the plugin's own parameter ids. Plugins run inside Label have no
   lanes yet (their saved settings would follow playback).
8. **Freeze and bounce in place.** Freeze a track (render it with its inserts, play the file,
   unload the plugins; unfreeze brings them back). Bounce in place makes a new audio track or
   replaces the clips.
   Freeze as built (`daw/Freeze`, Tracktion patch 0005): the file is the bounce's (clips through
   trim and effects, before the fader), rendered in the background into the song's `freeze/`
   folder and played for its whole length, effect tails included; the fader, pan, sends, mute and
   solo stay live. While frozen the track's clips, instrument, voice, trim and effects are locked
   (the engine refuses the edits; the mixer shows them greyed). Frozen plugins are left out of
   playback and exports; a plugin running in a helper process keeps its helper until unfrozen.
   Saved with the song and copied by Save As; a song whose freeze file is missing opens with the
   track live.
9. **Done when:** a song is mixed in Label from start to finish using the above; a 200-track
   session's CPU and dropout figures are recorded; latency compensation nulls with plugins in
   helpers and inside Label; every format change ships a migration.
   Tools as built: `audio.stats` reports, since its last `reset`, the time Tracktion took per
   block (mean and longest) against how long a block lasts, the callback's CPU share, blocks
   slower than real time (JUCE counts these with every driver), the driver's own dropouts (ASIO,
   ALSA, Core Audio; WASAPI counts none) and blocks plugin helpers didn't finish in time. Label's
   log gets a line every 10 s while either kind happens. `tools/perf/session-perf.mjs` builds a
   200-track song (audio tracks with EQ, Compressor and a send; Keys tracks with EQ and Delay;
   4 Reverb buses; 10 plugins in helpers), measures it stopped and playing, and writes the figures
   to `build/<preset>/perf/`. The null test (PluginHostTests) sums a tone through the test delay
   plugin (300 samples of latency) with an inverted dry copy: silent with the plugin in a helper,
   inside Label, and one of each on the two tracks (exported audio; playback uses the same
   compensation).
   Figures (16 Dec 2026, Release build, i5-13450HX laptop, 16 threads, 16 GB; WASAPI at 96 kHz,
   buffer 960 = 10 ms; 118 audio tracks, 78 Keys, 4 Reverb buses, 10 plugins in helpers):

   | | Time per block (of 10 ms) | CPU | Slow blocks | Helper blocks late |
   | --- | --- | --- | --- | --- |
   | Stopped, 5 s | 2.1 ms mean, 5.1 ms longest | 32% | 0 | 0 |
   | Playing, 30 s | 6.9 ms mean, 13.8 ms longest | 89% | 62 | 0 |

   200 tracks play at the edge of this machine: about two blocks a second run late (WASAPI
   counts no dropouts of its own). Not yet known: how much is 96 kHz (twice 48 kHz's work) and how
   much the 78 synths. (Tracktion already spreads the graph over every CPU thread: its default,
   EngineBehaviour::getNumberOfCPUsToUseForAudio, which Label keeps.) Building the song
   took 535 s: after every edit Label sends the UI the whole song again, and that grows faster
   than the song. Timed inside the page (what the UI waits for): `project.state` 0.17 s at 50
   tracks, 0.44 s at 100, 0.65 s at 150, 1.2 s at 200 (2 MB); an edit and the refresh it sets
   off, 0.24 s, 0.61 s, 1.25 s and 1.5 s. Most of it was each Compressor's list of tracks
   that can key it, worked out with a search of the whole song per track; one search per
   Compressor (16 Dec) halved it: 0.63 s and 0.74 s at 200 tracks (0.12 s and 0.14 s at 50).
   What's left is sending the whole song after every edit: sending only what changed is the
   next step for big sessions.
   16 Dec, later (`tools/perf/edit-latency.mjs`: an edit timed from the command to its state
   arriving in the page, Release, 200 tracks, median of 8): ~1,000 ms on main after one refresh
   per edit (#152). Sending the state as the JSON text already made, escaped in one pass, rather
   than through JUCE's emit (which wrote it again and escaped it with `String::replace`, once per
   backslash): ~630–800 ms. Working out "Edited" after the refresh rather than in it in a big
   song (it writes and compares the whole song, ~0.2 s): ~575–605 ms. Sending only the tracks
   that changed ("project.patch", numbered sends; ~10 KB per edit instead of 2.1 MB, of which
   MIDI notes ~0.95 MB and effects' parameter lists ~0.77 MB): ~350–420 ms. Still in each
   refresh: describing every track (~0.1 s) and turning each into JSON text to compare (~0.2 s);
   next, only the tracks an edit touched.
   17 Dec: Label's own JSON writer (#157): ~140 ms. A refresh describes only the tracks the edit's
   tree changed in, and those whose state can change outside it (a missing file or peaks still
   coming, a vocal track, a plugin in a helper, a freeze rendering); routing changes, tempo and
   anything outside a track still describe them all; a touched track is described once more
   100 ms later (Tracktion finishes some effects of an edit on its own just after it): **~7 ms**
   for a track rename (median of 8; 6-19 ms). The e2e tests check every such refresh against
   describing all the tracks.

## Questions, and the defaults used until decided

Each is built with the default below and a setting where it is a behaviour choice; anything can
be changed later.

1. **Order of the steps**: as listed (channel basics first: small, used in every mix).
2. **New sends: post-fader** (as now); pre-fader is a per-send toggle.
3. **Phase invert and trim in the strip's header** (not a plugin), so they're always there.
4. **Plugin presets in Label's own folder**, readable by any format, rather than each format's own
   preset files (those can still be loaded from the plugin's window).
5. **VCA is a folder setting** rather than a separate track kind.
