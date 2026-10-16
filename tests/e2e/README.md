# End-to-end tests

These drive the real app the way a person does: commands over the bridge, real mouse and keyboard events, real file drops. They connect through WebView2's DevTools port.

```powershell
cmake --build --preset windows-debug
node tests/e2e/run-all.mjs
```

**They close any running Label and clear its recovery file.** Save your work first; the runner refuses to start while Label is open (pass `--force` to override).

| Suite | Checks |
| --- | --- |
| `engine-test.mjs` | Import two WAVs, arrange, tempo undo/redo, waveform peaks, Save As, reopen identically, playback and master meter (the M1 "done when"). |
| `ui-test.mjs` | Drag (snaps to grid), drag between tracks, trim, ruler seek + S to split, Delete, Ctrl+Z, dropping a file from disk, Space. |
| `crash-test.mjs` | Edit, hard-kill, relaunch, recover: the work and tempo come back. |
| `dialog-test.mjs` | Closing with unsaved work asks first; Don't Save quits cleanly; the crash-recovery dialog restores. |

Window-level checks (PowerShell, screen sampling):

- `flash.ps1 -Exe <Label.exe>`: no white frames while launching.
- `close.ps1 -Exe <Label.exe>`: no white frames while closing.

`makewav.mjs` generates the test audio, so no audio files are committed. Everything temporary goes in `tests/e2e/.work/` (ignored by git).
