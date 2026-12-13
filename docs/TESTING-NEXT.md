# Things to try (written for the owner, updated as work lands)

Build first: `cmake --build --preset windows-debug`, then run
`build\windows\engine\LabelApp_artefacts\Debug\Label.exe`. Test audio is in
`C:\Users\Asus\Music\Label Test Audio`.

## Arranging step 5: slip, ripple, nudge (13 Dec): try it

- [ ] Put three clips in a row on a track. Turn on **Ripple** (transport bar), drag the first one
      later: the other two follow. Trim its end shorter: they move up. Delete it: the gap closes.
- [ ] Click a clip, press → and ←: it moves a grid step. Alt+arrow: a tiny step.
- [ ] Ctrl+Alt+drag an audio clip: the sound slides inside the clip, the clip stays.

## Arranging step 4b: folder tracks (13 Dec): try it

- [ ] + Track > Folder. Drag a track's name onto the folder's lower half: it goes in. Alt+Up on the
      track just below the folder also puts it in; Alt+Down takes it out again.
- [ ] Play: pull the folder's fader down or press its M. Everything in it follows.
- [ ] Click the arrow on the folder: its tracks hide but keep playing. Open the mixer (X).
- [ ] Colour bar on the folder: Unpack Folder (Ctrl+Z puts it back). Save, reopen.

## Arranging step 4a: track order and colour (13 Dec): try it

- [ ] Drag a track's header (its name) above another track: a blue line shows where it lands.
      Press Escape mid-drag to cancel. Open the mixer (X): same order.
- [ ] Click a track's name, then Alt+Up / Alt+Down.
- [ ] Click the thin colour bar on a track's left edge: pick a colour, or Move Up / Move Down.
- [ ] Ctrl+Z after each; save, reopen: order and colours kept.

## Arranging step 3b: sections (13 Dec): try it

- [ ] Put markers at the start of each part of a song (Verse, Chorus...). Press Enter on the
      Chorus marker: under the colours, **Duplicate**: a second chorus right after it, with every
      track's clips, and the rest of the song moved along. Ctrl+Z takes it all back in one go.
- [ ] Select a marker and press **Ctrl+D** (duplicate), **Alt+Left / Alt+Right** (swap with the
      section before / after). Listen: it should sound like the parts were cut and pasted.
- [ ] **Delete** a section from the editor: the gap closes.
- [ ] Automation and a tempo change inside a section go with it; a vocal take folder too.
- [ ] Ask the assistant to "repeat the chorus" or "move the bridge before the last chorus".

## Arranging step 3a: markers (13 Dec): try it

- [ ] There's a **Markers** lane above Tempo. Double-click it at bar 5, type "Verse", Enter.
      Press Enter on the marker again and click a colour (the field stays open; Escape closes it).
- [ ] Put the playhead somewhere and press **M**: a marker there, its name field open.
- [ ] From the start, press **.** a few times, then **,**: the playhead jumps marker to marker.
- [ ] Click a marker (the playhead goes there); drag it (snaps to the grid; Alt for free);
      select it and press Left/Right, then Delete. Ctrl+Z undoes each one.
- [ ] Change the tempo: the markers stay on their bars. Save, close, reopen: they're all there.
- [ ] Ask the assistant to "mark the sections" of a song: markers appear at the bars it picks.

## Arranging step 2: time-signature changes (13 Dec): try it

- [ ] Under the tempo lane there's now a **Signature** lane with "4/4" at bar 1. Double-click it
      around bar 5, type 3, Enter: bars from 5 on are 3/4. The ruler's numbers and the grid follow.
- [ ] Drag that "3/4" flag to another bar; click it and press Up/Down (beats), Left/Right (a bar),
      Delete. Ctrl+Z undoes each one.
- [ ] Notes and audio don't move when you add or change one (only the bar lines do).
- [ ] Type 3/8 at a bar in a 4/4 song: it's refused, saying why (the song's beat note stays).
      Double-click the 4/4 at bar 1 and type 6/8: the whole song becomes 6/8.
- [ ] Import a MIDI file with a time-signature change (or Export MIDI and open it in another DAW):
      the changes come through at their bars.
- [ ] Ask the assistant "what's in bar 6?" after a change: it counts the same bars as the ruler.
- [ ] Known gap: the piano roll's bar lines still use one bar length (step 6 fixes it).

## Arranging step 1: fades, gain, Normalize, Reverse (12 Dec): try it

Import any song or loop from the test audio folder.

- [ ] **Fades:** hover an audio clip: small squares appear at its top corners. Drag one inwards:
      the fade is drawn on the clip and you hear it. Ctrl+Z takes it back.
- [ ] **Curves:** the ▾ at the clip's top right: Fade in / Fade out with Linear, Convex (fast),
      Concave (slow), S-curve. Do they sound like the shapes drawn?
- [ ] **Gain:** drag the "0.0 dB" badge up or down (Shift: finer), or double-click it and type.
      The waveform grows and shrinks with it.
- [ ] **Normalize** (▾ menu): the clip peaks at -1 dB; the status line says by how much it moved.
- [ ] **Reverse** (▾ menu): plays backwards after a moment (a reversed copy is made in the background);
      the waveform is mirrored.
- [ ] **Crossfades:** drag one clip so it overlaps another on the same track: the overlap
      crossfades. Settings (Ctrl+,) → Editing turns that and the 5 ms anti-click edge fades off.
- [ ] Save, close and reopen the song: fades, curves, gain and reverse are all still there.

Defaults chosen as recommended in docs/plan-arrange.md (decision 2); each has a setting.

## Playing in from a keyboard (12 Dec, PRs #72 and #76-#80): try it

Musical typing (Ctrl+K) stands in for a MIDI keyboard everywhere below; a real one works the same.

- [ ] **The selected track plays:** add an instrument track (it's selected as it's added: its
      header is tinted), Ctrl+K, play A S D F. Add a second one: it takes over. Click the first
      one's header: it plays again. Arm one (round button) and it keeps playing when another is
      selected. Audio Settings → MIDI → "Selected track: Plays MIDI without arming" off: only
      armed tracks play.
- [ ] **Capture MIDI (Shift+R):** play a phrase without recording, then Shift+R: it's a clip,
      starting at the playhead. Play along with the song (Space), stop, Shift+R: the notes land
      where you played them. Ctrl+Z takes it back.
- [ ] **Over a clip:** record over a MIDI clip: your notes join it (merge, the default). Audio
      Settings → MIDI → Over a clip → Replace: the recorded stretch has only the new notes.
- [ ] **Quantize:** Audio Settings → MIDI → Quantize → 1/8 notes, record a few loose notes: they
      start on eighth notes. Capture snaps too. Off (the default) keeps your timing.
- [ ] **A vocal track from the keyboard:** select a vocal track with a voice, Ctrl+K, play: a soft
      tone (the voice can't sing a note before it's rendered). Record (R) a melody: the voice sings
      it a moment later. Add lyrics in the Vocal Editor or the Lyric sheet.
- [ ] **MIDI keyboards:** Audio Settings → MIDI → Keyboards lists what's plugged in, each with a
      switch. Plug one in, "Look again".
- [ ] **Sustain and panic:** in musical typing, hold Tab while you play: notes ring on until Tab
      comes up. Edit → MIDI Panic silences everything at once.
- [ ] **The MIDI light:** next to the audio device in the status bar. Play a key: it blinks, even
      with no track to play it. Click it: Audio Settings opens on the MIDI tab.
- [ ] **Key to sound:** Audio Settings → MIDI → Measure, with a track selected: on this PC's
      speakers at a 10 ms buffer it read about 28 ms (7.5 in Label + 20 in the device); a plugin
      protected in a helper added about 9 ms. Try it with your audio interface and a smaller buffer.

## Vocal Pro step 6, tempo changes (11 Dec): try it

- [ ] **The tempo lane** is the thin row under the ruler, with a "120" flag at the start.
      Double-click it at a later bar, type a tempo (say 90), Enter: a new flag, and from there the
      ruler's bars, the grid lines and your clips stretch to the new tempo (clips keep their bars).
- [ ] **Drag a flag** to move the change (snaps to the grid; Alt for free). Double-click a flag
      (or Enter on it) to type a new tempo; Up/Down nudge it by 1 BPM (Shift: 10); Delete removes
      it. Ctrl+Z undoes each one. The + in the lane's header adds a change at the playhead.
- [ ] **The BPM box in the transport bar** shows the tempo where the playhead is, and changes as
      a song plays through a change. Typing there changes that part of the song.
- [ ] **Play a song across a change** with a vocal and an instrument: both change speed at the
      flag and stay on the bars. Export it; save, close and reopen it.
- [ ] **A song in 6/8:** notes in the piano roll now line up with the arrangement and the
      playhead (before, they were drawn twice as far apart in x/8 time signatures).

## Vocal Pro step 5, DiffSinger auditions (10 Dec): try it

- [ ] **Drag a note on an Adachi Rei DS or CHiAKi track:** the first time over a pitch you hear a
      soft tone (the voice takes about half a second for one note); drag back over it and you hear
      the voice. No more silence while dragging DiffSinger notes.
- [ ] **Same in the Label Vocal plugin** (REAPER or Label).
- [ ] **Milk's Auld Lang Syne** in `Downloads\LabelOutputFiles\New demo songs (10 Dec)`: "of"
      at 41 s no longer breaks up (file "… (fixed 'of' at 41 s)").

## Vocal Pro step 3, native English (10 Dec): try it

- [ ] **Milk sings English with her own sounds:** add a vocal track, choose the voice folder
      `Downloads\Voicebanks\Milk - English -`, set Lyrics to **English** in the Vocal Editor's
      Track panel, and type a line with **Lyrics…** (e.g. "amazing grace how sweet the sound").
      The Sounds lane should show the English joins (`s ih`, `ih ng`, …), not kana (checked in
      unit tests and the plugin bounce, not yet in the app's window).
- [ ] **Listen for evenness:** with levelling on, no syllable should jump out. Compare with the
      files in `Downloads\LabelOutputFiles\English voices first try (10 Dec)`.
- [ ] **Teto still sounds like Teto** (about 4 dB quieter than before levelling: turn the track up if you miss it).
- [ ] **CHiAKi in English** (when the PC has ~3 GB free): voice folder
      `Downloads\Voicebanks\CHiAKi DiffSinger v1.8.1`, Lyrics English. Heard so far only in the demo file (5 CHiAKi …).

## Release 0.9.0 installer (rebuilt 11 Dec, with Vocal Pro steps 1-5): try it

- [ ] **Install it:** `Downloads\LabelOutputFiles\Label 0.9.0 installer (11 Dec, test build)\Label-0.9.0-Windows-Setup.exe`.
      Windows will say "Windows protected your PC" (it isn't signed): **More info → Run anyway**.
      It installs for you only, no admin. Leave "Label Vocal plugin" ticked to get it in REAPER.
- [ ] **Open it from the Start menu**, check File → About says 0.9.0, open a song, play, export.
- [ ] **Uninstall** (Settings → Apps → Label): your songs and settings stay.
- [ ] **If a friend can try it on another PC**, that's the most useful test: a PC without Visual
      Studio is what users have.

## UX pass (8 Dec): try these

- [ ] **Mixer (X):** every fader starts at the same height, even on a strip with an instrument or
      several effects.
- [ ] **Zoom:** the −, Fit and + buttons beside + Track; **Z** shows the whole song.
- [ ] **? or F1** (or "All shortcuts" at the bottom right, or File → Keyboard Shortcuts…): every
      shortcut on one sheet.
- [ ] **Count-in and Punch** are words in the transport bar now, lit while on.
- [ ] **+ Track** lists Surge XT once (as VST3; songs using the CLAP one still open with it).
- [ ] **A new clip** (double-click a Keys or Vocal track) is named after its track.
- [ ] **Vocal Editor:** the Track panel shows the voice; click it to choose another.
- [ ] **Status bar:** "… 20.0 ms latency"; the start screen mentions DiffSinger voices.

## Label Vocal in REAPER (M7 plugin step 5, 7 Dec): listen

- [ ] **Listen to the four bounces** in `Downloads\LabelOutputFiles\Label Vocal in REAPER (7 Dec)`:
      Sakura sung by Teto and by Adachi Rei DS, each bounced by REAPER from the VST3 and from the
      CLAP build. The test already checked every note's pitch; your ears are for how it sounds.
      The `.rpp` files beside them open in the REAPER copy in `%LOCALAPPDATA%\Label-dev\reaper`
      if you want to try the plugin's window yourself.
- [ ] **Say whether the plugin part is done.** Then REAPER can go (I delete its folder), and the
      AI assistant starts (`docs/plan-ai.md`, your choices recorded there).

## M7 next (6 Dec): five questions

- [x] **M6 accepted** (owner, 6 Dec: "move ahead").
- [ ] **Answer the questions at the end of `docs/plan-m7.md`:** where the plugin's notes live (its own
      Vocal Editor, recommended), which DAW to test it in, signing on macOS ($99/year or not), how Mac
      builds happen, and whether Intel Macs can be UTAU-only. The plugin can start after the first.

## M7 UI fixes (7 Dec): try these

- [ ] **The ruler range:** drag along the thin strip at the top of the ruler to make one, then
      remove it with the × that appears when you hover it (or double-click it, or click it and press
      Delete). Ctrl+Z brings it back; making and moving it can be undone too. A single click still
      turns looping on/off.
- [ ] **A new Keys or Vocal track:** it shows a dashed "+ Add a MIDI clip" / "+ Add notes to sing"
      box at the start. One click makes a four-bar clip and opens the piano roll.

## M6 built (6 Dec): your review

DiffSinger voices sing in Label. Summary, measurements and what carries over: the top of
`docs/plan-m6.md` (Progress). Steps 1-6 are merged; step 7 (measurements, golden checks) is on PR.

- [x] **Listened** to the M3 song sung by Adachi Rei DS (6 Dec): clean, no breaks or odd noises.
- [ ] **Try it in Label yourself** (the release build: `cmake --build --preset windows-release`):
      open `Downloads\LabelOutputFiles\DiffSinger first singing (6 Dec)\Sakura (Adachi Rei DS).label`,
      or + Track -> Vocal Track, Choose voice… -> `Downloads\Voicebanks\足立レイ DS v111.1`, write a few
      notes with Japanese lyrics. Edit a note: it re-sings in a couple of seconds (a draft); export
      sings it in full. Things to notice: is the wait while editing OK? Volume and Gender lanes, the
      pitch pen (P), Auto pitch (how expressive she is).
- [ ] **Say whether M6 is done, or what to change, before M7** (the vocal engine as a plugin for
      other DAWs, and macOS).
- Known: about 1 GB of RAM while a DiffSinger voice is loaded (freed when Label closes); ONNX
      Runtime is Microsoft's official build until its source is back on GitHub (Windows still writes
      4 start-up events into its own event system: details in the plan, step 1).

## M5 closed, M6 next (6 Dec)

- **M5 is closed** (end of `docs/plan-m5.md`: what's done and what carries over). Linux works on
  your friend's computer apart from touchpad scrolling; the third build stays ready in case they
  have time again. macOS is in M7, as you decided.
- [x] **Read `docs/plan-m6.md` and say go (or what to change).** You said go (5-6 Dec).
- [x] **A DiffSinger voice:** Adachi Rei DS v111.1 (tigermeat), downloaded at your request on 6 Dec
      after checking its terms (free use, harm no one; pictures not for image-AI training; its
      bundled vocoder is non-commercial) and a Defender scan: `Downloads\Voicebanks\足立レイ DS v111.1`.
- [x] **Listen: DiffSinger's first singing (6 Dec, M6 step 5).** `Downloads\LabelOutputFiles\DiffSinger
      first singing (6 Dec)`: the M3 song sung by Adachi Rei DS, made and exported in Label
      (`Sakura - Adachi Rei DS, sung in Label.wav`, and the song itself to open), plus one phrase at
      full and draft quality (`sakura-full.wav`, `sakura-draft.wav`): can you hear a difference?
      Try it yourself: + Track -> Vocal Track, Choose voice… -> that folder, write a few notes with
      Japanese lyrics; the header shows Rendering, then plays. Rendering is slower than UTAU (a few
      seconds per phrase on the CPU).
- [ ] **M6 step 3 (6 Dec): load a DiffSinger voice.** Once you have one: + Track → Vocal Track, click
      "Choose voice…" and pick the voice's folder (the one with `dsconfig.yaml`). The header shows its
      name. If it says **Needs vocoder…** (amber), click that and choose the folder you put the
      vocoder's folder in (each vocoder is a folder with `vocoder.yaml`); it then says **DiffSinger ·
      Can't sing yet**: singing comes with step 5. Hover over either for the full message. Worth
      knowing: does your voice load, and does its message make sense?

## Review, 4 Dec

- **Use the release build every day:** `build\windows\engine\LabelApp_artefacts\Release\Label.exe`
  (`cmake --build --preset windows-release`). The debug build is for tests: it's too slow to play
  live at 96 kHz (your headphones' Windows format), so busy parts crackled. Exports were always clean.
- Checked by you: the export report and MP3 vs WAV (below). Checked by the PC session with your
  Surge XT on the release build: the scan, CLAP next to VST3, and protected vs inside Label.
- Still open: ASIO with an audio interface (you don't have one), and the older listening items.

## Linux on your friend's computer (5 Dec)

- [ ] **Hand over the Linux test build.** `Downloads\LabelOutputFiles\Linux AppImage (5 Dec)` has
      `Label-0.0.1-x86_64.AppImage` (17 MB, one file, nothing to install) and `READ ME FIRST.txt`
      for your friend: what their computer needs (Linux from 2024 on, e.g. Ubuntu 24.04; the
      WebKitGTK package), how to run it, ten minutes of things to try and what to send back.
      Pen drive or Google Drive is easiest. Their answers tell us whether Label plays on a real
      Linux desktop (PipeWire), which WSL can't show.
      **Result (5 Dec):** blank white window on Linux Mint 22.2, so the test stopped at step 1.
      Cause: JUCE asked for GTK/WebKitGTK by the names only the -dev packages install (fixed by
      patches/juce/0003). Checked on a clean Ubuntu 24.04 with no -dev packages before sending again.
- [ ] **Second Linux build for your friend.** `Downloads\LabelOutputFiles\Linux AppImage (5 Dec, second)`
      and its zip: same steps, plus what to do if the window is still blank, a count of the
      watchdog's "reopening" lines in the log (step 4), and how smooth the UI feels with software
      drawing (step 9).
      **Result (5 Dec evening):** the window loads (3 s), notes play, export is right, clean at a
      512 buffer; dropouts at 128 (64 channels at 44.1 kHz through PipeWire), no scrolling (a
      mouse wheel scrolls in our X11 test, so likely the touchpad), and the song file lacked the
      notes added after one save (Label deletes recovery only for "Don't Save" or nothing unsaved).
- [ ] **Third Linux build for your friend.** `Downloads\LabelOutputFiles\Label-Linux-test-5Dec-third.zip`:
      2 channels at 48 kHz on PipeWire, dropouts/saves/quits in the log, Ctrl+C keeps work,
      preferences in ~/.config/Label. Its READ ME asks only about scrolling (touchpad, mouse,
      GDK_CORE_DEVICE_EVENTS=1), small buffers, Save then reopen, and Ctrl+C then restore.

## What I need from you (23 Oct)

- [x] **Try the new plugin work** (sections below; done 4 Dec): scanning in a helper, MIDI out, CLAP. The quickest
      check: File → Plugins → Scan for Plugins, then add Surge XT (the CLAP one) to a track.
- [ ] **Port 9222 note.** Your Chrome had remote debugging on port 9222 today, the port Label's tests
      used to drive the app, so the first test run reached Chrome instead (it only read the page;
      nothing was clicked). The tests now use their own port (9339) and refuse to drive any page
      that isn't Label's.

## What I need from you (21 Oct, afternoon)

- [ ] **Listen again: Teto VCV fixes.** `Downloads\LabelOutputFiles\Teto VCV fixes (21 Oct)` has the
      same three phrases as `Teto VCV phrase starts (21 Oct)`, rebuilt: "blind" no longer sings
      "ba-rind", "sweet" no longer sings "sa-weet", and the throat-break at the start of "sweet" and
      of Sakura's last "り" is gone (measured: the vowel stays clean there now). The rest of "the
      sound that saved a wretch like me" still sounds Japanese: that's Teto's Japanese sounds, not
      a bug (English voicebanks or DiffSinger fix it).
- [ ] **ASIO recording.** The Realtek ASIO driver plays again (tests pass), but it offered Label no
      input on 21 Oct (playback fine, "couldn't open a microphone"). Recording through Windows Audio
      with the same mic works. Possibly your dictation app holds the mic; I'll retry when it's idle.
- [ ] **Listen to Adachi Rei:** `Downloads\LabelOutputFiles\Adachi Rei first try (21 Oct)`, the same
      three phrases sung with her bank (in `Downloads\Voicebanks\足立レイ ver3.5.0`).

## Decision needed

- [x] **Plugin crash isolation (M5 step 5):** all three as recommended (owner, 21 Oct); being built.
- [x] **MP3 export:** yes (owner, 21 Oct); built the same day (see "MP3 export" under Ready now).

## Ready now

Ticked boxes below were checked by Label's own tests (unit + end-to-end, driving the real app);
open boxes need your ears, eyes or hands.

### CLAP plugins (M5 step 7, 23 Oct) — ready to try
Label now hosts CLAP plugins as well as VST3, with the same crash protection. Scan for Plugins also
looks in the CLAP folders (`C:\Program Files\Common Files\CLAP` and your user CLAP folder);
CLAP plugins then show in + Track and + Effect like any other.
- [x] A CLAP effect and instrument load, play, export, save and reopen with their settings; a
      CLAP note effect's notes reach the instrument after it. *(checked by tests with a test .clap)*
- [x] Surge XT's CLAP (installed with your Surge XT) is found, plays, and its window opens and
      draws, running in a helper. *(checked by hand, 23 Oct)*
- [x] Try Surge XT (CLAP) for a while next to Surge XT (VST3): play it, open its window, change a
      patch, save and reopen the song. Anything different between the two? *(4 Dec: both play the
      same level, open their window, and the CLAP song saves and reopens with Surge in a helper;
      changing a patch not tried.
      Exports differ a little each time in both formats: Surge starts its oscillators at random.)*
- [x] A plugin installed in both formats is listed twice and says which is which: "Surge XT
      (Surge Synth Team, CLAP)" in + Track, "Surge XT Effects (CLAP)" in + Effect; the Plugins
      dialog shows each one's format. *(checked by tests)*
- Not yet: CLAP-only extras (per-note modulation and expression), the window on macOS/Linux.

### Plugin crash protection (M5 step 5, 21 Oct) — ready to try
Every third-party plugin (VST3) now runs in its own small helper program, LabelPluginHost. If a
plugin crashes, Label keeps playing: the plugin goes silent, a message says so, and its slot in
the mixer reads "crashed". Click it to reload it with its settings.
- [x] Plugins load, play, export and save as before; their windows open as before. *(checked by
      tests, and with Surge XT on your laptop)*
- [x] A crash (tests kill the helper the way a crash would) is reported; Label keeps running;
      clicking the plugin brings it back, sounding the same. *(checked by tests)*
- [x] A plugin's ⋯ menu in the mixer: **Run inside Label (faster, no crash protection)**, for a
      synth you play live from a keyboard (protected plugins add one buffer of delay, about 10 ms).
      *(checked by tests)*
- [x] Use Surge XT (or any plugin you get) for a while: anything slower, missing or different?
      *(4 Dec, release build, a 5-note Surge chord: about 10% of one core while playing and a
      0.77 s export, the same in a helper and inside Label.)*
- [x] **Scanning is protected too (23 Oct).** File → Plugins → Scan for Plugins checks each plugin
      in a helper, in the background: a plugin that crashes or freezes while being checked is
      skipped (Label keeps running, the window stays responsive) and shows under **Skipped** with
      the reason; **Try Again** checks those once more. **Stop Scan** stops a long scan.
      *(checked by tests with test plugins that crash and hang)*
- [x] **MIDI out (23 Oct).** A plugin that sends MIDI (an arpeggiator, a chord or MIDI effect) now
      passes its notes to the plugin after it on the same track, as it would inside Label.
      *(checked by tests: a test plugin moves notes up an octave into the test synth)*
- [x] Scan your plugin folders again (Surge XT, anything new): same plugins found, nothing skipped
      that works? A scan is a little slower than before (each file is checked in a helper).
      *(4 Dec: Surge XT and Surge XT Effects, VST3 and CLAP; nothing skipped.)*
- Not yet: MIDI from a plugin to *other* tracks (Label has no MIDI routing between tracks yet).

### MP3 export (21 Oct) — ready to try
File → Export (Ctrl+E) → Format: **MP3 (for sharing, smallest)**, then a Quality from 128 to 320 kb/s
(constant bit rate) and 44.1 or 48 kHz. Made by LAME, which now ships next to Label.exe
(libmp3lame.dll, with its licence).
- [x] The file is an MP3, about a seventh of the WAV's size at 320 kb/s, and as loud; the report after
      the export measures it like any other. *(checked by tests)*
- [x] Play an exported MP3 on your phone or send it to someone: does it sound like the WAV?
      *(owner, 4 Dec: no difference.)*

### M5 step 6: ASIO (19 Oct) — ready to try
Audio Settings (Ctrl+,) now offers **ASIO (audio interfaces)**, the low-latency driver interfaces
come with. Your laptop has one (Realtek ASIO), so you can try it without an interface.
- [x] Choose ASIO: Label plays through the interface (there's no "Windows default" to follow), with
      the driver's own rates and buffer sizes, and a "<driver> settings…" button opens the driver's
      own window. *(checked by tests, with Realtek ASIO)*
- [x] Arm an audio track: the interface's inputs open (all of them; each track picks one or a stereo
      pair under its name) and recording works. *(checked by tests)*
- [x] **Main outputs** (devices with more than two outputs): the pair the song plays through.
      Your laptop speakers report six channels, so you'll see it there too: leave it on 1-2.
      *(checked by tests: 3-4 plays and back)*
- [ ] With an audio interface: do all its inputs show on a track's input menu, and do the main
      outputs you pick come out of the right sockets?
- Note: while Label uses ASIO, other apps may lose sound on that device (that's how ASIO works).

### M5 step 4: Export, more (19 Oct) — ready to try
File → Export (Ctrl+E) now has **Export**: the whole song, the range on the ruler, or stems; and
**Loudness**: as mixed, or normalised for streaming (−14 LUFS), Apple Music (−16) or broadcast (−23).
- [x] **Range.** Set a range on the ruler, choose "The range": the file is exactly that part.
      *(checked by tests)*
- [x] **Stems.** Choose "Stems", pick a folder: Label makes "<song> Stems" in it with a file per track
      that has clips and per bus that something sends to (muted and empty tracks are left out). A
      track's stem is its own sound without its sends; a bus's stem is what the tracks send it,
      through its effects. Played together they add up to the song (without the master's effects).
      Your mutes are untouched afterwards. *(checked by tests: the stems sum to the mix)*
- [x] Drop the stems into another DAW (or back into Label) and play them together: does it sound
      like the song? *(checked by tests)*
- [x] **Normalise.** Choose "Streaming, −14 LUFS": the export measures −14 LUFS (or less, if its peaks
      would go over −1 dBTP). *(checked by tests)*
- [x] **The report.** After every export: how loud the file is (LUFS), its true peak (dBTP, yellow if
      above −1) and its loudness range, plus a line on what Spotify/YouTube will do with it (turn it
      down by so much, or it'll sound quieter than other songs). Does it read clearly? *(owner, 4 Dec:
      read it on a WAV and an MP3 export of Amazing Grace.)*
- Not yet: AAC, choosing which tracks get stems, master effects on stems.

### M5 step 3: Automation (19 Oct) — ready to try
Volume, pan, sends and effect/instrument settings that change over the song.
- [x] **Open a lane.** Press **A** (or the little curve button next to S on a track): a Volume lane
      opens under the track. A again closes every lane; the button keeps a blue dot when a track
      has automation you can't see. *(checked by tests)*
- [x] **Draw.** Click in the lane to add a point (it snaps to the grid; hold Alt for anywhere),
      drag a point to move it, double-click a point (or click it and press Delete) to remove it,
      ↑/↓ nudge the selected point. Shift-drag a line between two points to bend it. Every edit is
      one Ctrl+Z. *(checked by tests)*
- [x] **Choose what it controls.** Click the lane's name: Volume, Pan, each send, and every
      setting of the track's built-in effects and instrument (a • marks the ones with a curve).
      **+** opens another lane, the bin clears the lane, × closes it (the curve stays and keeps
      playing). *(checked by tests)*
- [x] **Hear it.** Draw a fade-in on Volume, or sweep the Filter's frequency on a synth, and play:
      does it sound smooth (no steps or clicks)? The export follows it too *(checked by tests)*.
- [x] **Record it live.** Set the track's mode to **Touch** (in the first lane's header, or at the
      top of the track's mixer strip), play, and move the mixer fader or pan: what you do is
      written into the curve from where you grabbed the fader until you let go. **Latch** keeps
      writing the last value until you stop; **Write** writes from the start of playback (then
      turns into Latch, as in Logic). Read just plays the curves. *(Touch checked by tests.)*
- [x] Try Latch and Write by hand, and record over an earlier pass: does it replace just the
      part you moved? *(checked by tests)*
- [x] While playing, the faders, pan knobs and send levels follow their curves; stopped, they
      show the value at the playhead. *(checked by tests)*
- [x] Playing a saved song never makes it "Edited", and lanes, curves and modes come back when
      you reopen it. *(checked by tests)*
- [x] **The master.** The curve button on the mixer's master strip (or A, when the master has curves)
      opens the master's lanes under the tracks: draw a fade-out on its Volume, or automate its
      pan and built-in effects. They play and export; the master's lanes are drawn, not recorded
      from the faders. *(checked by tests: a drawn fade-out exports faded, survives reopening)*
- Not yet: automating third-party (VST3) plugin settings, automation that moves along when you
  move clips, recording the master's fader live, and selecting several points at once.

### M5 step 2: Takes and comping (19 Oct) — ready to try
Record several takes of a part, then build the best one from them. All with the laptop microphone.
- [x] **Set a range.** Drag along the thin strip at the very top of the ruler (above the bar
      numbers): a band appears. Drag its middle to move it, an edge to resize it; click it to turn
      looping on or off (blue = looping it); double-click to remove it. With looping on, playback
      repeats the range instead of the whole song. *(checked by tests)*
- [x] **Loop recording.** With a range of a few bars and looping on, arm a track and press **R**: it
      records from the range's start and goes round and round; the lane says "Recording take 2",
      "take 3"... Stop when you're done. You get one clip with a stack icon, "Audio 1 · 3 takes": a
      take folder. The newest take plays. *(checked by tests)*
- [x] **Comp.** Double-click the folder: the Takes editor opens below (like the piano roll). Top row
      is the comp (what plays); below it, every take, newest first. Drag across a take where it sang
      a line best: that part of the take lights up and plays. Click a take to use it for the phrase
      under the pointer; drag a join in the comp row to move it; click a take's name to use all of
      it. Joins crossfade (10 ms), so there are no clicks. Undo works on every swipe. *(checked by tests)*
- [x] **Punch in.** Turn looping off, set a range over a mistake in a clip, press the punch button
      (the brackets right of count-in; the range turns red), start a little before the range and
      press **R**: Label only records inside the range. The clip becomes a take folder: your old
      recording is still there as a take (nothing gets overwritten), and the new bit plays inside
      the range. *(checked by tests)*
- [x] **Folders are clips.** Move, trim, split (S), copy/paste, duplicate and delete a folder like
      any clip. **Flatten** in the Takes editor turns it into ordinary clips that play the comp. *(checked by tests)*
- [x] Recording over audio that's already on the track (without punch) also makes a folder, so an
      earlier take is never lost. *(checked by tests)*
- Not yet: comping MIDI or vocal tracks (audio takes only), choosing the crossfade length.

### M5 step 1: Recording (19 Oct) — accepted 19 Oct ("checked it works")
Recording works with the laptop's microphone (or headphones with a mic); no interface needed.
- [x] **Record a vocal over a beat.** Open a song (e.g. `M2 Beat.label`), add an Audio Track, click
      the round button on its header (the first time, Label opens your Windows default microphone;
      the track shows it below its name), put the playhead where you want, press **R**, sing, and
      press **R** (or Space) to stop. The take grows in red on the track while you record and
      becomes a normal clip named "Audio 1 Take 1". *(checked by tests)*
- [x] **Count-in:** the button right of the metronome (three ticks and a dot) gives a bar of clicks
      before recording starts. *(checked by tests)*
- [x] **Monitoring:** the headphone button on the track: on, you hear yourself while armed; turn
      it off if you hear yourself twice (some headsets already do it). Use headphones, or the
      speakers feed back into the mic. *(checked by tests)*
- [x] **Nothing lost in a crash:** while recording, end Label from Task Manager. Start it again,
      click Restore: the take is back on its track, up to the moment Label died. *(checked by tests)*
- [x] **Privacy:** disarm the track and Windows' microphone-in-use icon goes away; Label never
      opens the microphone at launch unless you chose an input in Audio Settings. *(checked by tests)*
- Not yet: punch in/out, loop recording with several takes, comping (step 2).

### "Amazing" crack (19 Oct) — fixed
**Listen:** `Downloads\LabelOutputFiles\Amazing fix (19 Oct)\Amazing Grace (Teto, English).wav`.
- [ ] The first "amazing" is "a-may-zing", with no extra "i" and no crack where the voice jumps up
      to "zing". The same fix applies to every fast note in any song: a sound squeezed after a
      short note now still starts its vowel on the beat.

### M4 review fixes (18 Oct) — accepted 19 Oct
**Listen first:** `Downloads\LabelOutputFiles\M4 review fixes\` has both demo songs rebuilt with the
fixes. The old WAVs are still one folder up, so you can compare.

- [ ] **The rough "sore throat / radio static" sound is gone.** It came from Label's analysis of
      Teto's recordings, not from her: on some sounds (すぃ si, うぃ wi, ずぃ zi, the ones English uses
      most) a step in the WORLD vocoder decided the vowel was noise and replaced it with a whisper. The
      last "see" of Amazing Grace was almost entirely noise; it's now a clean note. Across all 1,245 of Teto's sounds
      only her breath and whisper sounds still measure as noise, as they should. Listen for any word
      that still sounds hoarse and tell me which.
- [ ] **Clearer English.** Final consonants are now just the consonant ("that" = da-t, not
      da-to; "sweet" = s-wee-t), and "th" in "the/that" is a d. It still has a Japanese accent: Teto
      only ever recorded Japanese sounds. Native English needs an English voicebank (see below).
- [x] **End marker.** The yellow **End** flag in the ruler is where the song ends. Until you move it,
      it sits 4 seconds after the last clip and follows the song. Drag it anywhere (snaps to the grid,
      Alt for free); everything after it is dimmed, doesn't play and isn't exported. Double-click it to
      make it automatic again. Arrow keys move it by a bar when it's focused. *(checked by tests)*
- [x] **Loop** (the ⟳ button next to Play, or L): on by default, playback goes back to the start at
      the End flag. Off: it stops there. *(checked by tests)*
- [ ] **Metronome** (the metronome button next to the tempo, or K): a click on every beat while
      playing. It's never in exports.
- [x] **Time signature:** click 4/4 next to the tempo for 3/4, 6/8, etc. Amazing Grace is now in 3/4,
      so its grid matches the music. *(checked by tests)*
- [x] **New song screen:** an empty song now shows how to start (an instrument, a vocal, or audio). *(checked by tests)*

**English with an English voice (your call, later):** Label can already load any UTAU voicebank,
but only sings it the Japanese way. Supporting English voicebanks (ARPAsing first, it uses the same
dictionary) would give native English with a voice recorded in English. DiffSinger (M6) English
voices would be better still.

### M4: Vocal Editor (new, 17 Oct) — waiting for your review
**Listen first:** `Downloads\LabelOutputFiles\M4 Sakura (Teto).wav` (Japanese) and
`M4 Amazing Grace (Teto, English).wav` (English), both public-domain songs with drums, bass, keys,
pad and Teto shaped with the editor's tools. Their `.label` songs are next to them: open one and
double-click Teto's clip to see how it's tuned. (Built by `tools/demos/make-demo-songs.mjs`.)

Open a vocal clip (double-click it). The piano roll of a vocal track is now the Vocal Editor.

- [x] **English lyrics:** in the inspector, set **Lyrics** to English. Type one word per note; a word
      with more syllables takes the following notes as "+" (Lyrics… does that for you: paste
      "amazing grace how sweet the sound" onto one note). She sings English with her Japanese sounds
      ("sweet" = す うぃ と), so it has a Japanese accent, like UTAU English covers. The sounds each
      note sings are shown above it. *(checked by tests)*

- [x] **See what she sings.** A white line over the notes is the pitch she actually sings (glides,
      vibrato). Behind the notes along the bottom is her waveform. Above each note is the sound it
      starts ("a く"); the tinted bar before a note is its consonant, sung just before the beat. *(checked by tests)*
- [x] **Waveforms in the arrangement:** vocal clips now show the sung waveform behind their notes
      (it appears once a phrase has rendered). *(checked by tests)*
- [x] **Playhead in the editor:** it's the same playhead as the main timeline. Click or drag in the
      editor's ruler to move it (snaps to the grid; Alt for free), then press Space. *(checked by tests)*
- [x] **Hear notes while you drag them:** click a note, drag it up and down; she sings each pitch.
      New notes and the keyboard sing too. *(checked by tests)*
- [x] **Pitch pen (P, or the Pitch button):** drag over the notes to draw the pitch line (a scoop up
      into a note, a fall at the end of a phrase). The dashed line is Label's automatic line. Alt-drag
      (or right-drag) makes a stretch automatic again. N goes back to notes. *(checked by tests)*
- [x] **Lanes under the grid:** Volume, Gender (younger ↔ deeper), Tension (soft ↔ pressed), Breath
      (clean ↔ breathy). Drag to draw, Alt-drag to reset. Velocity is the last tab. *(checked by tests)*
- [x] **Inspector (right):** Auto pitch for the whole track (0% flat, 100% default, 200% very
      expressive). Select notes to set their Vibrato depth, rate, delay and Glide in. Values marked
      "Auto" are Label's choice; "Auto" next to a value you set puts it back. *(checked by tests)*
- [x] **Lyrics… now adds notes:** paste a whole verse onto one note and the extra syllables become
      notes after it (untick "Add notes for extra syllables" to keep the old behaviour). *(checked by tests)*
- [x] **Expand** (⤢ in the editor's header) gives the editor the whole window; again to restore. *(checked by tests)*
- [x] Every stroke and slider drag is one undo step (Ctrl+Z). Save, reopen: it all comes back. *(checked by tests)*

Things to listen for and tell me: does the gender range go far enough, does breath sound like breath
or like noise, is the default vibrato too much or too little, does a drawn scoop sound natural.

Not in M4: editing phoneme timing by hand, English lyrics, splitting/merging notes, more than one clip
in the editor at once (Pro features, see feature-spec.md).

If Label ever crashes, it now leaves a note at `%LOCALAPPDATA%\Label\Crashes` saying where; send it
to me. (M4 found and fixed one: two render threads reading the same voicebank sound could corrupt
memory, more likely while dragging notes.)

### M3: First singing (17 Oct) — reviewed, accepted
**Teto is downloaded** (official site, terms checked: free for personal and doujin use, even paid
streaming; never redistribute the voicebank itself). She's at
`Downloads\Voicebanks\重音テト音声ライブラリー` (CV + VCV + extras, 1,245 sounds), unzipped with
the Japanese file names intact (Windows' own unzip garbles them in these old zips).

Listen: `Downloads\LabelOutputFiles\M3 Song (Teto).wav` is the done-when song sung by Teto.
`M3 Song.wav` is the same song with the built-in synthetic test voice (robotic on purpose).
`M3 Song.label` now uses Teto.

- [x] **+ Track → Vocal Track.** The header says "Choose voice…": pick the folder you unzipped (the one
      with oto.ini, or the folder above it). The header then shows the voice's name. *(checked by tests)*
- [x] Double-click the vocal lane for a clip, double-click the clip for the piano roll, click to add
      notes. New notes sing "a". *(checked by tests)*
- [x] **Lyrics…** (piano roll header): type a line, e.g. `さくら さくら` or `sakura sakura`, Enter.
      It fills the selected notes (or all of them) one syllable per note. Small kana stay together
      (きゃ), ー or + holds the previous note's sound. *(checked by tests)*
- [x] Double-click a note to type its lyric; Tab moves to the next note, Esc cancels. Typing several
      words into one note ("sa ku ra") fills that note and the ones after it. *(checked by tests)*
- [x] Press Space. While phrases render, the header says "Rendering 2/5"; a phrase is silent until it's
      ready (usually well under a second). Edit one note: only its phrase renders again. *(checked by tests)*
- [x] A lyric the voicebank has no sound for shows "1 lyric missing" (hover for which); it's sung on
      its vowel. *(checked by tests)*
- [x] The vocal track has a fader, mute/solo, effects and sends in the mixer like any track
      (try + Send → New Reverb Bus). *(checked by tests)*
- [x] Export (Ctrl+E): it waits for the vocals, and they're in the file. *(checked by tests)*
- [x] Save, close, reopen: the voice and lyrics come back. Move the voicebank folder and reopen: Label
      warns and the track is silent until you choose the voice again. *(checked by tests)*

What M3 doesn't do yet (M4, the Vocal Editor): pitch curve drawing, vibrato/expression controls,
hearing notes while you drag them, phoneme display, English phonemizers. Today's default expression
is a short glide into each note and a gentle vibrato on long notes. A note at exactly 0:00 loses the
start of its consonant (it would have to begin before the song does), so leave a beat of lead-in.

### Fixed after your M2 review (17 Oct)
- [x] **Paste no longer piles up.** Ctrl+V pastes at the playhead. Press it again without moving the
      playhead and the next copy goes right after the last one (copy → V V V lays clips end to end).
      Holding Ctrl+V no longer fires repeated pastes. *(checked by tests)*
- [x] **Select several clips:** Ctrl-click or Shift-click adds/removes a clip; drag a box from empty
      space to select everything it touches (Ctrl/Shift + box adds); Ctrl+A selects all.
      Drag any selected clip to move them all; Delete, Ctrl+C/X/V and Ctrl+D work on the whole
      selection, each as one undo step. A paste keeps the clips' spacing and their tracks. *(checked by tests)*
- [x] **Clips snap to each other:** drag a clip near another clip's edge and it butts up against it
      (within 10 px), instead of only snapping to the grid. Alt still moves freely. *(checked by tests)*
- [x] **Longer MIDI clips:** hover a clip and grips appear on its edges; drag the right edge. In the
      piano roll, drag the ▸ marker in the ruler, or just draw a note past the end (the clip grows
      to that bar). *(checked by tests)*
- [x] **Q quantize** now snaps note starts *and* ends, works on all notes when none are selected, and
      tells you what it did ("Quantized 3 notes to 1/16", or "already on the grid"). The grid size is
      shown in the piano roll's header and gets finer as you zoom in (Ctrl+scroll). *(checked by tests)*

**M2 is built and waiting for your review.** Start by listening to `Downloads\LabelOutputFiles\M2 Beat.wav`.
The M2 "done when" test made it: drums (audio loops), the built-in Bass, and a VST3 synth sent to a reverb bus,
with a Limiter on the Master, exported as a 24-bit WAV. The synth is a plain test sine, so it sounds basic.
The `M2 Beat.label` song next to it opens, but its synth is a test plugin that isn't in your plugin list,
so that track may be silent. Build your own beat with Surge XT instead (see VST3 below).

### Audio settings (File → Audio Settings…, or Ctrl+,)
- [x] Switch Output between "Windows default" and a specific device while a song plays. *(checked by tests)*
- [x] Try each Driver. Exclusive may not work with the CMF Buds (Bluetooth). It should explain and keep playing on the previous driver. *(checked by tests)*
- [ ] Change the buffer size and listen for crackles at the smallest size.
- [x] Restart Label: your choices should still be there. *(checked by tests)*

### Clipboard and opening songs
- [x] Ctrl+C / Ctrl+V, Ctrl+X then Ctrl+V twice, Ctrl+D. *(checked by tests)*
- [x] File → Open Song…, and dragging a `.label` folder onto the window. *(checked by tests)*

### Old songs still open (save format v2)
- [x] Open a song you saved before today (e.g. `Downloads\LabelOutputFiles\My Song.label`). It should open
      exactly as before. Saving it upgrades the file to version 2 (it then won't open in older builds). *(checked by tests)*

### Instrument tracks (new)
- [x] **+ Track** → pick "Instrument: Keys / Bass / Lead / Pad". A track with that sound appears. *(checked by tests)*
- [x] Double-click empty space on that track: a one-bar MIDI clip appears at that bar. *(checked by tests)*
- [x] Move, trim, copy/paste and split MIDI clips like audio clips. *(checked by tests)*
- [x] **Piano roll:** double-click a MIDI clip. Click to add a note (you hear it), drag to move
      (snaps; Alt for free), drag its right edge to resize, Shift-click to select several,
      Delete, ↑/↓ transpose (Shift = octave), Q quantize, Ctrl+A, Ctrl+scroll to zoom.
      Click piano keys to hear them. Drag bars in the Velocity lane. Esc closes. *(checked by tests)*
- [x] Press Space with the piano roll open: the notes play with the instrument. *(checked by tests)*
- [x] Save, close and reopen a song with instrument tracks: the sound and clips come back. *(checked by tests)*

### Export (new)
- [x] **File → Export…** (Ctrl+E): try WAV 24-bit and FLAC. A progress bar shows while it renders and you
      can keep working. "Show in Folder" opens Explorer at the file. *(checked by tests)*
- [x] Export the same song twice to the same file name (overwrite): the second file must play correctly. *(checked by tests)*
- [x] After exporting, press Space: playback still works. *(checked by tests)*

### Mixer and effects (new)
- [x] Press **X** (or the Mixer button): a strip per track plus Master. *(checked by tests)*
- [x] **+ Effect** on a strip: EQ, Compressor, Limiter, Reverb, Delay, Filter, Pitch Shift. Click an effect to
      open its controls; drag sliders while playing and listen. The dot bypasses it, × removes it. *(checked by tests)*
- [x] Drag a fader or pan while playing, then Ctrl+Z: one undo puts the whole drag back. *(checked by tests)*
- [x] Put a **Limiter** on the Master, turn tracks up, export: the file never goes over -1 dB. *(checked by tests)*
- [x] Meters move per track while playing. *(checked by tests)*

### Buses and sends (new)
- [x] In the mixer, **+ Send** on a track → **New Reverb Bus**. A "Bus 1" track with a Reverb appears;
      the send starts at -6 dB. Drag the send slider while playing: more or less reverb. *(checked by tests)*
- [x] Send a second track to the same bus (+ Send → Bus 1). *(checked by tests)*
- [x] **+ Track → Bus** makes an empty bus; put any effect on it. *(checked by tests)*
- [x] Mute a track: its reverb goes too. Pull its fader down: the send follows (post-fader). *(checked by tests)*
- [x] Delete the bus: the sends to it go too; one Ctrl+Z brings everything back. *(checked by tests)*
- [x] Save, close, reopen: buses, their effects and the send levels come back. *(checked by tests)*
- [x] Songs saved before today still open (the file format is now version 3). *(checked by tests)*

### VST3 plugins (new)
You have no VST3 plugins installed yet (the standard folder `C:\Program Files\Common Files\VST3` does not exist).
Free ones to try: **Surge XT** (synth), **Vital** (synth), **TDR Nova** (EQ), **Valhalla Supermassive**
(reverb). Their installers put them in the standard folder.
- [x] **File → Plugins… → Scan for Plugins.** A progress bar shows each file, then they're listed. *(checked by tests)*
- [x] **+ Track** lists VST3 instruments under the built-in ones. Pick one, add notes, press Space. *(checked by tests)*
- [x] In the mixer, **+ Effect** lists VST3 effects under a divider. Clicking one opens the plugin's own window. *(checked by tests)*
- [x] Save, close and reopen: the plugin and its settings come back. *(checked by tests)*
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
