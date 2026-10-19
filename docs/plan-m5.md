# M5 Pro DAW: plan (19 Oct 2026)

Scope from architecture.md: recording + comping, automation modes, stem export, CLAP, ASIO, plugin
crash isolation, macOS and Linux builds with CI. Each step ends with something the owner can try,
lands with tests, and is pushed. Order: what a daily user feels first, and what protects work
(the #1 complaint, feature-spec.md) before what only widens compatibility.

1. **Recording.** Arm a track, pick its input (mono/stereo, from the audio settings device),
   input monitoring, record button + R key, count-in (uses the metronome), punch in/out on the loop
   range, a waveform that grows while recording. Tracktion Engine records (WaveInputDevice); Label
   wires it to Session, the UI and project.json. Takes are written into the song's audio/ folder.
   Crash-safe takes: after a kill mid-take, recovery finds the take and repairs its WAV header so
   nothing recorded is lost. Tested with a loopback input in unit tests (no microphone in CI).
   Done when: record a vocal over the M2 beat with the laptop mic, kill Label mid-take, reopen,
   and the take is there.
2. **Takes and comping.** Loop recording makes one take per pass; a clip shows its takes as lanes;
   swipe across lanes to pick the best part of each (quick comping), crossfaded at the joins.
3. **Automation.** Lanes under each track for volume, pan, sends and plugin parameters; draw and
   edit points, curve shapes; read/write/touch/latch modes recorded live from the mixer. Tracktion
   provides the curves and modes; the work is UI and tests.
4. **Export, more.** Stems (one file per track or bus), export a range, normalise and dither, and a
   loudness report after every export (LUFS integrated and true peak, ITU-R BS.1770),
   with targets for streaming platforms.
5. **Plugin crash isolation.** Third-party plugins run in a helper process (one per plugin, or
   shared, setting per plugin); audio crosses via shared memory with a fixed buffer, so the audio
   thread never waits on a lock. A crashing plugin goes silent with a message and can be reloaded;
   Label and the song keep going. Sandboxed scanning (a plugin that crashes the scan is
   blocklisted). The biggest step; design note to the owner before coding.
6. **ASIO.** Steinberg's ASIO SDK (GPLv3 since 2025, so it fits Label's AGPLv3) through JUCE's
   ASIO support; multiple inputs and outputs in the audio settings.
7. **CLAP.** Neither JUCE 8 nor Tracktion hosts CLAP, so Label adds a CLAP host (headers MIT) as a
   Tracktion plugin type, inside the same isolation as VST3.
8. **macOS and Linux builds.** Both already compile in CI; this step makes them run: CoreAudio and
   ALSA/JACK, packaging (signed DMG with the library-validation entitlement so third-party VST3s
   load, AppImage), macOS CI per push once the repo is public or budget allows.

Owner decisions needed along the way: the isolation design (step 5) and whether to make the repo
public for macOS CI minutes (step 8).
