# Plugins

How to use your own VST3 and CLAP instruments and effects in Label, and what happens when one crashes or
isn't installed.

## Find your plugins

1. Open **File → Plugins…** and press **Scan for Plugins**. Label looks in the standard VST3 and CLAP
   folders. **Stop Scan** ends it early; what was found so far is kept.
2. Installed somewhere else? **Add Folder…** adds that folder and scans again. **Folders scanned** lists
   every folder Label looks in.

Label checks each plugin in a helper program, so a plugin that crashes or freezes while it is checked
can't take Label down. It is listed under **Skipped** instead and not offered. An update from its maker
may fix it; **Try Again** checks the skipped ones once more.

## Add one

- **Instruments**: in **+ Track**'s menu, below Label's own instruments, or drag one from the browser
  (**B**, Instruments) onto the song.
- **Effects**: **+ Effect** in a mixer strip or the effects panel, or drag one from the browser onto a
  track.

A plugin installed as both VST3 and CLAP is offered once, as VST3. Songs that use the CLAP one still
open with it.

## Its window

Click the plugin's name in the mixer to open its own window, or press **Open Window** in its **⋯** menu,
in the mixer or on its card in the effects panel. In the mixer that menu also has **Presets and A/B…**
(see [Mixing](mixing.md)). Changes you make in the plugin's window count as edits: they are saved with
the song and kept by crash recovery.

On Windows the window stays above Label, not above every program: another program in front covers it along
with Label, and it hides while Label is minimised. On macOS and Linux it stays on top of everything. Closing
it gives the keyboard back to Label.

Keys the plugin has no use for still reach Label while its window is in front. Six commands act from there:
play or stop (Space), go to the start (Home or Enter), **Save** (Ctrl+S), **Save New Version** (Ctrl+Alt+S),
**Undo** (Ctrl+Z) and **Redo** (Ctrl+Shift+Z or Ctrl+Y), on the keys you gave them in **Settings → Shortcuts**
if you changed them. They don't act while a dialog is open in Label, and keys that change clips or tracks
don't act from a plugin's window. Some plugins keep every key for themselves, web-page windows such as
Label Vocal's among them: click Label's window first.

## If a plugin crashes

Each plugin runs in its own helper program, so a crash silences that plugin and nothing else. The song
keeps playing, a message says which plugin crashed, and its name shows **· crashed** in the mixer. Click
the name, or **Reload** on its card, to start it again.

**Run inside Label (faster, no crash protection)**, in the plugin's **⋯** menu, runs it in Label's own
program instead. Then a crash in it closes Label, and it gets no new automation lanes (see
[Automate a VST3/CLAP plugin](mixing.md#automate-a-vst3clap-plugin)).

## A song with a plugin you don't have

Opening a song that uses a plugin not installed on this computer says which ones are missing. The
plugin shows **· missing** in the mixer, and its settings and automation are kept with the song, so
everything is there again on a computer that has it. Its **⋯** menu then has only **Remove**.

The track itself goes on playing as it did. When a song has been saved and you leave Label alone for a few
seconds, it renders each audio or instrument track that uses your plugins, and keeps the sound in the song's
folder. Without the plugin, the track plays that sound: it shows the snowflake of a frozen track, its fader,
pan and sends work, and its notes and effects are locked. Click the snowflake to play it live without the
plugin instead. Where the plugin is installed, the song opens as usual.

- A message says when the track was changed after its sound was kept, so what you hear is a little older.
- Vocal tracks, buses, the master and tracks with a sidechain aren't kept yet.
- The files go with the song when you copy its folder, use Save As or make a ZIP. They take about 23 MB per
  minute for each track, 1 GB per song at most.
- **Settings → Editing → Your plugins** switches it off. Files made before that stay in the song.

## Good to know

- Plugins don't go into a song's ZIP: a note in it lists the ones the song needs (see
  [Arranging](arranging.md)).
- A drum machine or sampler that sends sounds to its second output or later plays them all on its
  track, through its one fader. There is no mixer strip for each output yet.
- Label's own singing engine also comes as a plugin, **Label Vocal** (VST3/CLAP), for other music
  programs. It is described in [README.md](../../README.md).
