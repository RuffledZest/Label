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

## In progress (engine done, UI coming next)
- Instrument tracks with built-in sounds (Keys, Bass, Lead, Pad) and MIDI clips with notes.
  The engine plays them and the tests check the sound; the UI to add them and draw notes is next.

## Notes for you
- Bug found and fixed tonight: preset sound settings weren't being applied (they were written
  where the synth didn't read them), and two memory-safety bugs in brand-new code were caught by
  the new tests before they reached you.
