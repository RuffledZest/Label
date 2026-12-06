# Plugin crash isolation: design note (M5 step 5)

Written 19 Oct 2026 for the owner's decision before any code (docs/plan-m5.md asks for this).
Nothing here is built yet. The three questions at the end are what I need from you.

## The problem

Today every VST3 plugin runs inside Label's own process. If a plugin crashes (a bad update, a
cracked or abandoned plugin, a bug in a free synth), Windows ends the whole process: Label closes
and anything since the last autosave (1.5 s) is lost; recovery brings the song back, but the
session stops dead, mid-take or mid-mix. User research put "the DAW crashed and I lost my work"
first (feature-spec.md), and third-party plugins are the most common cause in every DAW.

## The idea in plain terms

Run third-party plugins in a separate helper program, `LabelPluginHost.exe`. Label sends it the
audio for each block and gets the processed audio back. If the plugin crashes, only the helper
dies: Label notices, makes that plugin silent, shows "Serum crashed. Reload", and the song keeps
playing. Reloading starts a fresh helper with the plugin's last saved settings.

Built-in effects, the 4OSC instruments and vocal tracks stay inside Label: they are Label's (or
Tracktion's) own code, and keeping them in-process costs nothing.

## How audio crosses between the processes

The audio thread must never wait for anything (CLAUDE.md rule). A plugin in another process can
only process a block after Label hands it over, so there are two ways to do it:

1. **Wait for the helper each block** (what Bitwig does). No added latency, but Label's audio
   thread waits for another process every block: if Windows is slow to wake the helper, the whole
   song glitches, not just that plugin. It breaks the audio-thread rule.
2. **One block behind** (proposed). Label writes block N into shared memory and reads the helper's
   result for block N-1, which the helper finished during the last block. The audio thread never
   waits; if the helper is late or dead, that plugin outputs silence for the block and everything
   else plays on. The cost is one buffer of latency per isolated plugin (480 samples at 48 kHz =
   10 ms, with Label's current buffer). Tracktion's plugin delay compensation already shifts the
   other tracks to match, so the mix stays in time; you only feel it when playing a VST instrument
   live from a MIDI keyboard.

Shared memory: a fixed ring of audio and MIDI buffers per plugin, allocated when the plugin loads
(no allocation on the audio thread), with atomic counters instead of locks. Parameter changes and
automation travel through the same shared block; loading, saving state, the editor window and
"the plugin crashed" use JUCE's child-process messaging on a normal thread.

The plugin's own window opens from the helper (on Windows a window from another process looks and
behaves the same).

## Scanning

Scanning already happens in the background; it would move into the helper too. A plugin that
crashes the scan is put on a blocklist (shown in the Plugins dialog with "Try again"), and the scan
carries on with the next one. Today a crashing plugin can take the scan, and Label, down.

## What it costs

- Memory: each helper is a small process (about 20-40 MB plus the plugin itself).
- CPU: copying audio between processes is cheap (well under 1 % at normal buffer sizes).
- Latency: one buffer per isolated plugin in a chain (two isolated plugins in a row add two).
- Work: roughly a week: the helper program, the shared-memory transport, a Tracktion plugin type
  that stands in for the remote plugin, crash detection and reload, scanning, and tests (a test
  plugin that crashes on purpose, as we already have test plugins in tests/fixtures).

## Decisions for you

1. **How plugins share helpers.** (a) every plugin in its own helper: a crash takes down only that
   plugin, costs the most memory; (b) one helper for all plugins: cheapest, but one crash silences
   every third-party plugin until reloaded; (c) one helper per plugin maker (Bitwig's default, a
   middle ground). **My recommendation: (a) by default, with a per-plugin "share with others"
   switch later if memory becomes an issue.** Most songs have a handful of third-party plugins.
2. **Live instruments.** One buffer of latency (10 ms now) when playing a VST instrument from a
   keyboard. Offer a per-plugin "Run inside Label (faster, no crash protection)" switch?
   **My recommendation: yes, off by default; isolated is the safe default.**
3. **Scope now.** Build isolation for VST3 now and let CLAP (step 7) use the same helper, or do
   CLAP in-process first? **My recommendation: isolation first, then CLAP inside it, as planned.**

## Built (21 Oct 2026)

- `engine/isolation/IsolatedPlugin`: the stand-in Tracktion sees (a juce::AudioPluginInstance),
  installed through Tracktion's `PluginManager::createPluginInstance` hook, so the rest of Label
  (mixer, automation, saving, export) is unchanged. A song saved with a plugin inside Label opens
  with it isolated and the other way round: the saved state is the plugin's own.
- `engine/isolation/HostMain.cpp`: LabelPluginHost, one per plugin, next to Label.exe. It quits
  when Label goes, even if Label crashed.
- `engine/isolation/Protocol.h`, `SharedMemory`: the shared block (audio rings, MIDI, transport,
  parameters with gestures, so automation recording works from the plugin's own window) and the
  request messages (load, prepare, state, parameter texts, window).
- Exports wait for the helper (nothing is live then), so a render never has gaps. Since M7 step 3
  (protocol version 3) the plugin is also told it is rendering offline (`setOffline`, and `offline`
  on `load` for a restarted helper), so a plugin that renders ahead (Label Vocal) finishes its audio;
  a block waits up to two minutes, and a helper slower than that is given up on for the rest of the
  render.
- Settings are copied out of the helper at load and within two seconds of any change in the
  plugin's window, so a crash never loses them; Reload starts a fresh helper with them.
- The mixer: a crashed plugin says so and reloads on a click; a third-party plugin's ⋯ menu has
  "Run inside Label (faster, no crash protection)", remembered per plugin (format, maker, name).
- Tested with the test plugins (unit: tests/unit/PluginHostTests.cpp; e2e: vst3-test.mjs, which
  kills the helpers as a crash would) and with Surge XT.

Lessons: JUCE's goodbye to a crashed helper waits seconds on Windows (done on a background thread
now); plugins must be released before they're prepared again at a new block size (a plugin kept
its old buffers and wrote past them); counts shared with the helper never reset, because Tracktion
can prepare a plugin while another graph still plays it; Tracktion's ExternalPlugin rewrites a
plugin's identifier and file path once it's loaded in-process.

Not yet: scanning inside the helper (a plugin that crashes the scan still takes Label down), MIDI
a plugin sends out, macOS packaging of the helper (it compiles; the app bundle copy is untested).

## Decided (owner, 21 Oct 2026)

All three as recommended: (1) every third-party plugin in its own helper; (2) a per-plugin
"Run inside Label (faster, no crash protection)" switch, off by default; (3) isolation first, then
CLAP inside the same helper.
