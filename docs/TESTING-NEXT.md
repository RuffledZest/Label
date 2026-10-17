# Things to try (written for the owner, updated as work lands)

Build first: `cmake --build --preset windows-debug`, then run
`build\windows\engine\LabelApp_artefacts\Debug\Label.exe`. Test audio is in
`C:\Users\Asus\Music\Label Test Audio`.

## Ready now

### Fixed after your M2 review (17 Oct)
- [ ] **Paste no longer piles up.** Ctrl+V pastes at the playhead. Press it again without moving the
      playhead and the next copy goes right after the last one (copy → V V V lays clips end to end).
      Holding Ctrl+V no longer fires repeated pastes.
- [ ] **Select several clips:** Ctrl-click or Shift-click adds/removes a clip; drag a box from empty
      space to select everything it touches (Ctrl/Shift + box adds); Ctrl+A selects all.
      Drag any selected clip to move them all; Delete, Ctrl+C/X/V and Ctrl+D work on the whole
      selection, each as one undo step. A paste keeps the clips' spacing and their tracks.
- [ ] **Clips snap to each other:** drag a clip near another clip's edge and it butts up against it
      (within 10 px), instead of only snapping to the grid. Alt still moves freely.
- [ ] **Longer MIDI clips:** hover a clip and grips appear on its edges; drag the right edge. In the
      piano roll, drag the ▸ marker in the ruler, or just draw a note past the end (the clip grows
      to that bar).
- [ ] **Q quantize** now snaps note starts *and* ends, works on all notes when none are selected, and
      tells you what it did ("Quantized 3 notes to 1/16", or "already on the grid"). The grid size is
      shown in the piano roll's header and gets finer as you zoom in (Ctrl+scroll).

**M2 is built and waiting for your review.** Start by listening to `Downloads\LabelOutputFiles\M2 Beat.wav`.
The M2 "done when" test made it: drums (audio loops), the built-in Bass, and a VST3 synth sent to a reverb bus,
with a Limiter on the Master, exported as a 24-bit WAV. The synth is a plain test sine, so it sounds basic.
The `M2 Beat.label` song next to it opens, but its synth is a test plugin that isn't in your plugin list,
so that track may be silent. Build your own beat with Surge XT instead (see VST3 below).

### Audio settings (File → Audio Settings…, or Ctrl+,)
- [ ] Switch Output between "Windows default" and a specific device while a song plays.
- [ ] Try each Driver. Exclusive may not work with the CMF Buds (Bluetooth). It should explain and keep playing on the previous driver.
- [ ] Change the buffer size and listen for crackles at the smallest size.
- [ ] Restart Label: your choices should still be there.

### Clipboard and opening songs
- [ ] Ctrl+C / Ctrl+V, Ctrl+X then Ctrl+V twice, Ctrl+D.
- [ ] File → Open Song…, and dragging a `.label` folder onto the window.

### Old songs still open (save format v2)
- [ ] Open a song you saved before today (e.g. `Downloads\LabelOutputFiles\My Song.label`). It should open
      exactly as before. Saving it upgrades the file to version 2 (it then won't open in older builds).

### Instrument tracks (new)
- [ ] **+ Track** → pick "Instrument: Keys / Bass / Lead / Pad". A track with that sound appears.
- [ ] Double-click empty space on that track: a one-bar MIDI clip appears at that bar.
- [ ] Move, trim, copy/paste and split MIDI clips like audio clips.
- [ ] **Piano roll:** double-click a MIDI clip. Click to add a note (you hear it), drag to move
      (snaps; Alt for free), drag its right edge to resize, Shift-click to select several,
      Delete, ↑/↓ transpose (Shift = octave), Q quantize, Ctrl+A, Ctrl+scroll to zoom.
      Click piano keys to hear them. Drag bars in the Velocity lane. Esc closes.
- [ ] Press Space with the piano roll open: the notes play with the instrument.
- [ ] Save, close and reopen a song with instrument tracks: the sound and clips come back.

### Export (new)
- [ ] **File → Export…** (Ctrl+E): try WAV 24-bit and FLAC. A progress bar shows while it renders and you
      can keep working. "Show in Folder" opens Explorer at the file.
- [ ] Export the same song twice to the same file name (overwrite): the second file must play correctly.
- [ ] After exporting, press Space: playback still works.

### Mixer and effects (new)
- [ ] Press **X** (or the Mixer button): a strip per track plus Master.
- [ ] **+ Effect** on a strip: EQ, Compressor, Limiter, Reverb, Delay, Filter, Pitch Shift. Click an effect to
      open its controls; drag sliders while playing and listen. The dot bypasses it, × removes it.
- [ ] Drag a fader or pan while playing, then Ctrl+Z: one undo puts the whole drag back.
- [ ] Put a **Limiter** on the Master, turn tracks up, export: the file never goes over -1 dB.
- [ ] Meters move per track while playing.

### Buses and sends (new)
- [ ] In the mixer, **+ Send** on a track → **New Reverb Bus**. A "Bus 1" track with a Reverb appears;
      the send starts at -6 dB. Drag the send slider while playing: more or less reverb.
- [ ] Send a second track to the same bus (+ Send → Bus 1).
- [ ] **+ Track → Bus** makes an empty bus; put any effect on it.
- [ ] Mute a track: its reverb goes too. Pull its fader down: the send follows (post-fader).
- [ ] Delete the bus: the sends to it go too; one Ctrl+Z brings everything back.
- [ ] Save, close, reopen: buses, their effects and the send levels come back.
- [ ] Songs saved before today still open (the file format is now version 3).

### VST3 plugins (new)
You have no VST3 plugins installed yet (the standard folder `C:\Program Files\Common Files\VST3` does not exist).
Free ones to try: **Surge XT** (synth), **Vital** (synth), **TDR Nova** (EQ), **Valhalla Supermassive**
(reverb). Their installers put them in the standard folder.
- [ ] **File → Plugins… → Scan for Plugins.** A progress bar shows each file, then they're listed.
- [ ] **+ Track** lists VST3 instruments under the built-in ones. Pick one, add notes, press Space.
- [ ] In the mixer, **+ Effect** lists VST3 effects under a divider. Clicking one opens the plugin's own window.
- [ ] Save, close and reopen: the plugin and its settings come back.
- [ ] If a plugin crashes Label during a scan, the next scan skips it (Label remembers).
- [ ] **Add Folder…** for plugins installed somewhere else.

## Notes for you
- Two undo bugs found while building sends, both fixed with tests:
  1. Every save and autosave of a song with a built-in instrument left an invisible step on the undo
     stack (Tracktion's synth rewrote part of its settings through undo). So the first Ctrl+Z after an
     autosave or export seemed to do nothing, and redo history was lost.
  2. After dragging any fader or slider, Space and Ctrl+Z stopped working until you clicked elsewhere
     (the slider kept keyboard focus, and shortcuts ignored focused inputs). Now only text fields keep keys.
- Tonight's biggest catch: undo had never covered volume, pan or effect changes (Tracktion writes those
  values back with undo switched off). Every one of them is undoable now, a whole drag as one step.
- The Limiter is Label's own (a look-ahead peak limiter); Tracktion's compressor let peaks through.
- Bug found and fixed tonight: preset sound settings weren't being applied (they were written
  where the synth didn't read them), and two memory-safety bugs in brand-new code were caught by
  the new tests before they reached you.
