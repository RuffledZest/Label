# End-to-end tests

These drive the real app the way a person does: commands over the bridge, real mouse and keyboard events, real file drops. On Windows they connect through WebView2's DevTools port.

```powershell
cmake --build --preset windows-debug
node tests/e2e/run-all.mjs
```

**Linux.** WebKitGTK has no DevTools port the tests can use, so a debug build started by the tests (`LABEL_TEST_DRIVER=ws://127.0.0.1:<port>`, set by `cdp.mjs`) connects out to the test runner instead (`hook.mjs`; the page side is `ui/src/testing/testDriver.ts`; release builds never do this). Mouse and keys are real X11 input through `xdotool` (`linux-input.mjs`). Closing the window sends it the close request a window manager would (`x11-close.py`). Needs an X display (a desktop session, WSLg, or `xvfb-run`), `xdotool` and `python3`:

```bash
sudo apt install xdotool python3
cmake --preset ci-unix && cmake --build --preset ci-unix
node tests/e2e/run-all.mjs --no-mic
```

**Linux in WSL on a busy Windows PC:** `pwsh -File tools/wsl/linux-e2e.ps1 -Branch <branch>` builds and runs everything in WSL and pauses instead of running Windows out of memory: when free memory gets low the tests stop after the current suite (`run-all.mjs --state <folder>` keeps finished suites; a `pause` file in that folder stops the run), WSL shuts down, and the run carries on once memory has been free for a while. See the script's header for the thresholds.

Dropping files from another app can't be simulated on Linux, so those two checks skip there; `asio-test` skips without ASIO. `LABEL_E2E_DRIVER=hook` runs the hook on Windows too (DevTools still does the input), which is how it's checked there. What differs between the systems (paths, finding and closing the app) is in `platform.mjs`.

**Checking one change:** `node tools/verify.mjs` builds and runs only the suites mapped to the files the branch changed (plus the unit and UI tests); see its header. Suites call `shot(app, "name")` from `cdp.mjs` at the moments a reviewer should see; the screenshots are written only when `LABEL_E2E_SHOTS` names a folder, which `verify.mjs` sets (`tests/e2e/.shots/<time>/`, kept across runs: run-all clears `.work`).

**They close any running Label and clear its recovery file.** Save your work first; the runner refuses to start while Label is open (pass `--force` to override).

| Suite | Checks |
| --- | --- |
| `engine-test.mjs` | Import two WAVs, arrange, tempo undo/redo, waveform peaks, Save As, reopen identically, playback and master meter (the M1 "done when"). |
| `ui-test.mjs` | Drag (snaps to grid), drag between tracks, trim, ruler seek + S to split, Delete, Ctrl+Z, dropping a file from disk, Space. |
| `crash-test.mjs` | Edit, hard-kill, relaunch, recover: the work and tempo come back. |
| `record-test.mjs` | Recording (needs a microphone): arm opens the default input, R records, the take grows on its lane, stop keeps it; a hard kill mid-take, then recovery puts the cut-off take back; disarming closes the microphone. |
| `takes-test.mjs` | Takes and comping (needs a microphone): punch in over a clip makes a take folder (the clip stays a take), the Takes editor (swipe across a take, drag a join, click a take's name, undo, Esc), loop recording makes a take per pass, split and move a folder, save and reopen, flatten, and the ruler range (drag, click, double-click). |
| `asio-test.mjs` | ASIO (skips without an ASIO driver): switching to it, playback with meters, arming opens the interface's inputs, a recorded take, the driver's settings button; puts the machine's audio settings back. |
| `automation-test.mjs` | Automation: A opens a Volume lane; click adds points, drag moves one (one undo step), Shift-drag bends a line, double-click deletes; the lane menu switches to Pan in place; + opens another lane; the export follows a curve; the mixer fader follows it while playing; Touch mode records the fader moved during playback; playing leaves a saved song saved; save and reopen; a master fade-out drawn from the mixer's master strip exports faded and reopens. |
| `dialog-test.mjs` | Closing with unsaved work asks first; Don't Save quits cleanly; the crash-recovery dialog restores. |
| `drums-test.mjs` | The Drums instrument: from the + Track menu, a beat exported, the hi-hats choke, saved and reopened. |
| `pads-test.mjs` | The drum kit's pads: the user's own sounds from the browser and by command, their settings, undo, export, reset and reopening. |
| `steps-test.mjs` | The step grid on a drum clip: hits on and off, dragging along a row, loudness, step sizes, undo, and the Notes tool. |
| `m2-beat-test.mjs`, `m3-song-test.mjs` | The M2 and M3 "done when" checks (a beat exported as 24-bit WAV; a typed lyric line sung in time with it). |
| `m4-editor-test.mjs` | The M4 "done when": a verse pasted, shaped and tuned entirely in the Vocal Editor (note drags with sung audition, ruler seek, pitch pen, volume/gender lanes, Alt-drag reset, per-note vibrato, auto pitch, undo/redo, expand), then saved, reopened and exported with all of it intact. |
| `sounds-test.mjs` | Vocal Pro step 1: the Sounds lane. A consonant's start dragged, another sound picked from the voice's list (search, Enter), keyboard nudges and Delete, Escape, double-click reset, undo, save and reopen, and a lyric change that makes the note sing automatically again. |
| `export-test.mjs` | Export: Ctrl+E opens the dialog (the range choice only with a range set, the loudness targets), a background export with progress and a loudness report, the range exactly, normalising to -14 LUFS, stems (a file per sounding track and bus, mutes and the saved state untouched), playback after exporting. |
| `tempo-test.mjs` | Vocal Pro step 6: tempo changes. The tempo lane under the ruler (double-click and type to add, drag to move, Up/Delete keys, the + at the playhead), the ruler, grid and transport readout on the map, the piano roll's playhead on a note across a change, an export with every note on its beat, an automation point kept on its beat, undo, save and reopen. |

Other suites (`song-end-test`, `edit-test`, `selection-test`, `vocal-test`, `pianoroll-test`, `mixer-test`, `sends-test`, `vst3-test`, `settings-test`) cover the features their names say. The curve maths of the Vocal Editor has fast logic tests in `tests/ui` (`node --test tests/ui/curves.test.ts tests/ui/comp.test.ts tests/ui/automation.test.ts`, also run in CI).

Window-level checks (PowerShell, screen sampling):

- `flash.ps1 -Exe <Label.exe>`: no white frames while launching.
- `close.ps1 -Exe <Label.exe> -How close|kill`: films the whole window over a black backdrop as it closes, or is
  ended by force, and prints how white it got. `close-flash-test.mjs` runs both.

`makewav.mjs` generates the test audio, so no audio files are committed. Everything temporary goes in `tests/e2e/.work/` (ignored by git).
