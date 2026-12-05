# M5 Pro DAW: plan (19 Oct 2026)

Scope from architecture.md: recording + comping, automation modes, stem export, CLAP, ASIO, plugin
crash isolation, macOS and Linux builds with CI. Each step ends with something the owner can try,
lands with tests, and is pushed. Order: what a daily user feels first, and what protects work
(the #1 complaint, feature-spec.md) before what only widens compatibility.

1. **Recording.** Built 19 Oct 2026. Arm a track (the round button; the first time opens the
   Windows default microphone and gives the track a free input), its input and monitor switch in
   the header, Audio Settings > Input, record button + R key, count-in (a bar of clicks, saved with
   the song), a red take that grows on its lane while recording. Recording runs past the song's
   end marker instead of looping back. Takes are written into the song's audio/ folder and named
   like their files ("Audio 1 Take 2"). Crash-safe takes: while recording, a journal next to the
   recovery snapshot lists each take; after a crash, recovery repairs the take's WAV header and
   puts it back on its track where it was recorded. Privacy: a microphone opened for arming
   closes again when nothing is armed, and only an input chosen in Audio Settings opens at launch.
   Not saved with the song: a track's input (device names belong to one computer; arming picks
   one again) and arming. Tests: tests/unit/RecordingTests.cpp (real recording through Tracktion
   with a simulated input), tests/e2e/record-test.mjs (the laptop microphone, a hard kill mid-take).
   Found on the way: Tracktion names recorded takes with a path one folder off from where it
   looks for them (fixed in Project's filePathResolver), and JUCE's WAV reader can crash on a
   take cut off by a crash (so recovery repairs takes before anything opens them).
   Accepted by the owner 19 Oct 2026.
2. **Takes and comping.** Built 19 Oct 2026. A range on the ruler (drag its top strip; click it
   to loop, double-click to remove) that looping plays; loop recording over it makes one take per
   pass; punch records only inside it. Takes pile up in a take folder (engine/daw/Takes.h): one
   clip on the track that holds its takes and the comp, made whenever a recording overlaps audio
   already there (punch in, loop passes, recording over a clip), so an earlier take is never lost.
   The Takes editor (double-click a folder; docked like the piano roll, ui/src/takes) shows the
   comp and every take: swipe across a take to use it there, click for a phrase, drag a join,
   click a name for the whole take; joins crossfade (10 ms, equal power). Folders move, trim,
   split, copy and delete like clips; Flatten makes ordinary clips. Tracktion's own take/comp
   system needs its project database, which Label doesn't use, so the folder is Label's: it lives
   on the track's state (undoable) and plays as ordinary clips, one per comp segment, rebuilt
   from the folder after every change. project.json version 7 ("takeFolders"; "playback.range",
   "punch"). Tests: tests/unit/TakesTests.cpp (comp maths, crossfades, a comp's sound, save,
   undo, punch over a clip, loop recording through Tracktion), tests/ui/comp.test.ts,
   tests/e2e/takes-test.mjs.
3. **Automation.** Built 19 Oct 2026. Lanes under each track (A, or the curve button on the track
   header) for volume, pan, sends and every built-in effect and instrument parameter; click to add
   a point, drag to move, double-click or Delete to remove, Shift-drag a line to bend it (Tracktion's
   curve shapes; ui/src/automation/curve.ts is a port of its maths, checked against it in
   AutomationTests.cpp so a lane draws what plays). Read/touch/latch/write per track, from the lane
   header or the mixer strip; a control moved while playing is recorded by Tracktion's
   AutomationRecordManager (Session::setParameter hands it the gesture). Faders and knobs follow
   their curves. engine/daw/Automation.h holds the lane model. project.json: an optional
   "automation" per track (no version bump). Found on the way: during playback Tracktion writes
   automated values back into the song's state, which made a song look unsaved after just playing;
   Label now saves the value the user set, finding each parameter's state property by asking
   Tracktion's parameter itself (its property names don't follow parameter ids, so guessing broke
   a reverb's on/off switch in testing). The master has lanes too (volume, pan, built-in effects;
   drawn, not recorded: Tracktion keeps the master's volume and effects outside any track, so no
   track's mode applies), under the tracks, opened from the mixer's master strip. Not yet: VST3
   parameters, automation that moves with clips. Tests: tests/unit/AutomationTests.cpp,
   tests/ui/automation.test.ts, tests/e2e/automation-test.mjs.
4. **Export, more.** Built 19 Oct 2026. The Export dialog chooses the song, the ruler range
   (exactly), or stems (a file per track with clips and per bus something sends to, into a new
   "<song> Stems" folder; a track's stem is its own sound without its sends, a bus's is what is
   sent to it; together they add up to the mix, checked in ExportTests.cpp), and a loudness:
   as mixed or normalised to -14 / -16 / -23 LUFS with true peak held under -1 dBTP (not for
   stems, which keep the mix's levels). Dither below 32-bit as before. After every export each
   file is measured (integrated LUFS, true peak, loudness range; EBU R128 / ITU-R BS.1770) and
   the dialog reports it with what streaming services will do with it. All of it is Tracktion's:
   te::RenderSpecification + RenderQueue render (Label's Exporter fills them in), te::analyseAudioFile
   measures. Found on the way: Label silences a muted track's sends (engine behaviour), which also
   silenced the tracks a stem render mutes to feed a bus; Exporter::sendsWhileMuted lets only those
   through, and the unit-test engine now uses the same rule as the app. Tests: ExportTests.cpp,
   tests/ui/export.test.ts, tests/e2e/export-test.mjs.
5. **Plugin crash isolation.** Third-party plugins run in a helper process (one per plugin, or
   shared, setting per plugin); audio crosses via shared memory with a fixed buffer, so the audio
   thread never waits on a lock. A crashing plugin goes silent with a message and can be reloaded;
   Label and the song keep going. Sandboxed scanning (a plugin that crashes the scan is
   blocklisted). The biggest step; design note to the owner before coding.
   Built 21 Oct 2026 (owner's decisions: a helper per plugin, a "Run inside Label" switch, isolation
   before CLAP): engine/isolation (IsolatedPlugin stands in for the plugin through Tracktion's
   PluginManager::createPluginInstance hook; LabelPluginHost runs it; SharedMemory, Protocol).
   Finished 23 Oct 2026: scanning runs in a helper on a background thread (isolation::HelperScanner,
   PluginLibrary); a file that crashes the helper (twice: a fresh helper tries once more) or takes
   longer than a minute is skipped and listed in the Plugins dialog with why, with Try Again; a
   scan can be stopped. Tracktion's own out-of-process scanner wasn't used: it starts a second
   copy of the app (Label is single-instance) and has no time limit. MIDI a plugin sends out comes
   back through shared memory, one block behind like its audio, to the next plugin on the track.
   Tests: PluginHostTests (test plugins that crash, hang, and send MIDI: tests/fixtures).
6. **ASIO.** Built 19 Oct 2026. JUCE_ASIO with the SDK headers JUCE already ships (ASIO SDK 2.3.4,
   Steinberg's dual licence, used under its GPLv3 option; THIRD_PARTY.md). Audio Settings offers
   ASIO next to the WASAPI modes; one interface is input and output (no Windows default to follow),
   all its inputs open so each track can take one, "Main outputs" picks the pair the master plays
   through (any device with more than two outputs; Tracktion's default wave output follows it), and
   the driver's own settings window opens from the dialog. Tested with the laptop's Realtek ASIO
   driver: tests/e2e/asio-test.mjs (skips without an ASIO driver), output pairs in settings-test.
7. **CLAP.** Neither JUCE 8 nor Tracktion hosts CLAP, so Label adds a CLAP host (headers MIT) as a
   Tracktion plugin type, inside the same isolation as VST3.
   Built 23 Oct 2026: engine/clap/ClapFormat is a JUCE plugin format (as JUCE has for VST3), so
   Tracktion, the helpers, scanning, saving and the "Run inside Label" switch treat CLAP like VST3
   without special cases. It translates JUCE buffers/MIDI to CLAP ports and events (notes as CLAP
   note events when the plugin prefers them, MIDI otherwise, both ways), parameters (CLAP's plain
   values and ranges as JUCE's 0..1, texts from the plugin), state, latency, tail, timers, the
   plugin's main-thread callbacks and its window (a native child window of its own on Windows).
   CLAP headers 1.2.10 (MIT) fetched by cmake/clap. Tests: a test .clap with three plugins
   (tests/fixtures/clap: gain, synth, octave note effect), PluginHostTests, vst3-test.mjs; checked
   by hand with Surge XT's CLAP (plays, window draws). Not yet: CLAP-only extras (per-note
   modulation, polyphonic expression, note names, presets), and the window on macOS and Linux
   (step 8).
8. **macOS and Linux builds.** Both already compile in CI; this step makes them run: CoreAudio and
   ALSA/JACK, packaging (signed DMG with the library-validation entitlement so third-party VST3s
   load, AppImage), macOS CI per push once the repo is public or budget allows.
   Linux done 30 Nov to 5 Dec 2026 (PRs #6, #7, #10, #11, #13 to #16): Label runs and passes every
   test under WSL (`tools/wsl/linux-e2e.ps1`); a stalled output is reopened; one-file AppImage
   (`tools/package/linux-appimage.sh`, needs glibc 2.38+, WebKitGTK from the system), checked on a
   clean Ubuntu with no -dev packages. Tried on a friend's real Linux Mint desktop twice: the first
   build showed a white window (fixed: JUCE asked for GTK/WebKitGTK by -dev-only names, patches/juce
   0003); the second played, exported and saved, with dropouts at small buffers (fixed: 2 channels
   at 48 kHz on PipeWire) and no scrolling, probably the touchpad (not yet confirmed). A third build
   is ready if the friend has time again. **macOS moved to M7** (owner, 5 Dec 2026).

Owner decisions needed along the way: the isolation design (step 5) and whether to make the repo
public for macOS CI minutes (step 8).

## M5 closed (6 Dec 2026)

Every step is built and pushed; steps 1 to 7 and Linux are reviewed by the owner (4 Dec: export
report, MP3, plugin scan, CLAP and protected plugins; ASIO with an audio interface untested, the
owner has none). Carried over, none of it blocking:

- macOS (step 8): M7, with signing and the DMG.
- Linux scrolling on a touchpad: waits for another round with a tester (third build ready).
- Automation of VST3/CLAP parameters, and automation that moves with clips (step 3).
- CLAP-only extras: per-note modulation, polyphonic expression, note names, presets (step 7).
- A rare test flake: song-end "looping off stops at end" stopped at 3.58 of 4 s once.

Next: M6 DiffSinger, plan in `docs/plan-m6.md`, after the owner's go-ahead.
