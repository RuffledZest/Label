# Things to try (written for the owner, updated as work lands)

Build first: `cmake --build --preset windows-debug`, then run
`build\windows\engine\LabelApp_artefacts\Debug\Label.exe`. Test audio is in
`C:\Users\Asus\Music\Label Test Audio`.

## Ready now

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

## Notes for you
- Tonight's biggest catch: undo had never covered volume, pan or effect changes (Tracktion writes those
  values back with undo switched off). Every one of them is undoable now, a whole drag as one step.
- The Limiter is Label's own (a look-ahead peak limiter); Tracktion's compressor let peaks through.
- Bug found and fixed tonight: preset sound settings weren't being applied (they were written
  where the synth didn't read them), and two memory-safety bugs in brand-new code were caught by
  the new tests before they reached you.
