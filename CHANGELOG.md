# What's new

## Next release (not yet released)

- **No connections of its own**: on Windows, the Edge component that draws Label's window contacted Microsoft
  in the background. Label now gives it no network access. [PRIVACY.md](PRIVACY.md) says what can send data, and when.
- **Your music is yours**: a page in the guide says it plainly. Release and sell what you make, Label's own sounds included.
  The demo song is free to use too.
- Fixed: after switching back to Label from another program (Alt+Tab, the taskbar), Space and the other
  shortcuts did nothing until a click in its window. They work at once now, and right after opening it.
- Fixed: a sustain pedal still down where a clip ended, or where the song stopped, kept its notes ringing, also
  through the next clip. It comes up there now.
- **The Chorus widens**: its new Width lets the left and right sides move apart. New ones start at 50%; in songs you already have
  it's at 0%, so they sound as they did.
- Fixed: a track panned to one side played twice as strong there (+6 dB). Panning now keeps the loudness
  even (3 dB louder at a side, the centre unchanged). Songs made before this that pan anything keep the
  old way, so they sound as they did.
- **AI voices sing all their languages**: a DiffSinger voice that knows more than Japanese and English (Chinese, Korean)
  has them under Lyrics in the Vocal Editor. Type one syllable per note, with spaces between, or Chinese characters.
- **The assistant works with your own plugins**: it can find the VST3, CLAP and Audio Unit plugins you have, add them,
  read their controls and set them to what they should read ("threshold to -18 dB"), each as one undo step.
- Fixed: Label could crash as the assistant finished answering, with AI providers that end by saying how much
  was used.
- **Rest Now**, in a track's right-click menu, has it play a recording of itself at once to save processor time, with
  no waiting. Click the moon by its name to have it play live again.
- **Freeze** and **Bounce in Place** say so before they start when there isn't enough room on the disk, and how much they need.
- Fixed: a waveform saved while the disk was full could stay cut off for good. It is drawn again.
- **Ear protection**: if an effect goes wrong and the sound gets dangerously loud, Label turns it off
  and says which track is the loudest. Turn Sound On, or play again, brings it back. Exports aren't
  touched, and Settings → Audio switches it off.
- The audio load panel says why a heavy track plays live instead of resting: the song isn't saved, the track is selected, its
  sound differs each time, and so on.
- **Heavy tracks go back to rest while the song plays**, at a moment when they are silent. Going to rest, or playing live again,
  no longer makes the other tracks jump.
- Fixed: Label's window flashed white as it closed. While it starts it now shows Label's mark, not an empty
  window.
- Fixed: a UTAU voicebank with a recording missing sang silence there without a word. The track now says how many sounds are
  silent and which files they need, and a click shows the notes.
- **Japanese instruments**: koto, shamisen, biwa, shakuhachi, shinobue and taiko drums, in the browser and in
  Change Sound. The flutes play joined notes in one breath, and their Breath knob goes from none at all to very
  airy. The strings have Buzz and Ring.
- **Stronger track colours and three track heights**: clips are filled with their track's colour, and the track list is
  tinted with it. Small, Medium and Large tracks are beside the zoom buttons (or Ctrl+Shift+scroll). Medium is the new
  usual height, a quarter lower than before; Large is the old one.
- **A drawn pitch bend is smooth** instead of moving in steps of the grid.
- **Humanize** keeps repeated notes of one pitch in order and doesn't make them overlap.
- Fixed: clips copied in one song and pasted in another could land after the place they had in the first, not at the playhead.
- Fixed: the Limiter let go one sample too early, which cut the top off the loudest peaks. It is a touch cleaner now.
- **Label's own instruments follow Volume and Expression** (CC 7 and 11), so a MIDI file's fades and swells are heard, and
  so is a keyboard's slider. Songs that already have such a lane play as they did.
- Fixed: clicking the middle of a short audio clip could do nothing. The space around its gain is the clip's now.
- The Compressor's Output is called **Makeup**, which is what it does. Songs, presets and automation stay as they were.
- Fixed: Settings could say that kept sung phrases use more than their 1 GB.
- Fixed: a Reverb or Delay turned off and on again played the rest of its old tail, even in another part of the song.
- **Add Harmony… explains itself**: what a harmony is, what "third above" counts, and how each part sounds.
- Fixed: soloing a track took away its reverb and delay (the buses it sends to). They are heard with it now, with only
  its sound in them. Soloing a bus plays what the tracks send it.
- Fixed: a drum or sampler plugin set to send a sound to its second output or later was silent there. All its outputs
  play on its track now.
- Fixed: a mono effect with a sidechain input took the track's right side as its sidechain.
- Fixed: Windows could slow Label and its plugin helpers down as background work, even while a song played.
- Fixed: Label's synth sounded a little different each time a song was played or exported. The same notes now come out the same
  every time, and layered sounds no longer get louder or softer from note to note.
- **Look ahead while the song plays**: scroll away and the timeline stays there. The Follow button, or F,
  goes back to the playhead.
- Fixed: an exported range left out the reverb and echo still sounding from before it. It is now that part of
  the song as you hear it.
- **Hear earlier versions**: File → Earlier Versions… has a Listen button for each version, and for the song as it is now. It plays 20
  seconds from the playhead without opening anything. Change between them and it goes on from the same place, all equally loud.
- Fixed: moving a send's level, or automating it, while the song played could click. It glides now.
- **Sound delay**: the bottom bar shows how late the sound reaches your ears. For Bluetooth headphones, click it and
  line up a click with a flash: the playhead then waits for the sound. Remembered for each output.
- Fixed: the End flag jumped to the start of the song when it looped while the flag was being dragged.
- **Saturation is cleaner** when driven hard: bright sounds no longer get false, out-of-tune tones on top. They
  are at least 30 dB quieter than before.
- **What's causing this?**: when a part sounds too loud, boomy, muddy, nasal, harsh or sharp, Edit → What's Causing
  This?… (or a right-click on the ruler) names the tracks behind it. It works out how the mix would measure without each
  track, and shows when two of them cancel each other. Set a range on the ruler to look at one part.
- **Cleaner samples**: audio files at another sample rate than the output (a 44.1 kHz loop in a 48 kHz export) lost
  treble and gained distortion on the way. They come out clean now, and so do clips played faster or slower
  without stretching.
- **What a key just did**: a short message at the bottom right names it ("Pitch pen", "Loop on", "Undid: Move
  Clip"). Edit → Undo History… → Keys pressed lists every shortcut key since Label started, to find one pressed
  by mistake. Settings → Shortcuts switches the messages off.
- **Headphones that come and go**: when the output chosen in Settings is unplugged, Label says what it plays
  through instead, and goes back to it when it is there again.
- **A disk almost full**: recording says how many minutes there is room for, and why it stopped if the disk
  fills up. A save that fails with room on the disk no longer blames the disk.
- **The assistant can measure your song**: ask it how loud the mix is, which track is too loud, or where two parts
  crowd each other. Label renders the song and gives it the figures: loudness, peaks, tone from sub to air, and stereo.
  It can measure again after a change to see whether it helped. Agents such as Claude Code can too.
- **Agents choose voices**: the assistant, and agents such as Claude Code, can list your voices and choose which one
  a vocal track sings with. An agent that crashes no longer keeps the next one waiting for minutes.
- **Songs outlive their plugins**: Label keeps the sound of tracks that use your own plugins. If one is missing when a
  song opens, its track still plays as it did. Settings → Editing switches it off.
- **Heavy tracks rest**: a track whose plugins need a lot of processor time plays a recording of itself until you
  touch it, so songs break up less. Nothing is locked, and exports still use the plugins.
- **Long voice lists**: Choose voice folder…, Install voice from ZIP… and Terms… stay in sight at the bottom
  while the voices scroll.
- Fixed: changing the tempo left the loop range and a placed end marker behind; they stay on their bars now.
- Fixed: Remove Unused Audio took a recording for unused when its name had an apostrophe ("Bob's Vox Take 1").
- Closing a song that was never saved says how many recordings Don't Save deletes with it.
- **Voices show their picture**: the one a voice comes with is beside its name on the track and in the voice
  lists.
- **Voices straight from their ZIP**: Install voice from ZIP… in a vocal track's voice list, or a drop on the
  window, unpacks a voice with its Japanese file names right and gives it to the track.
- Fixed: a song whose name or folder has a # , ; or @ in it recorded into a new folder beside the song, not into it.
- **Voice colours**: a DiffSinger voice with several (Soft, Power...) can sing in any of them, chosen in the
  voice's list for the track or for one clip. Until now Label always used the first.
- **A drum clip shows just its drums**, in taller rows, not the whole keyboard: a note where the kit has no
  drum made no sound. Ones already there show as outlines.
- Fixed: a recording deleted before a song's first save came back silent with Undo after it, and a clip copied
  from a song that was never saved was silent in the next one.
- Fixed: Capture MIDI pressed while a note was still held could make that note far too long, or a hundredth of a second.
- **Remove unused audio**: File → Remove Unused Audio… lists the recordings and sounds nothing in the song
  plays any more, with their size, and moves them to the computer's bin.
- **DiffSinger songs open already sung**: what a voice sang is kept on the disk, so opening a song, undoing an edit or
  exporting again doesn't sing it all over. Only what changed is sung. (At most 1 GB; Settings → Editing shows how much, and turns it off.)
- Selecting notes: Ctrl-drag selects just the notes in the box, so part of a group you moved can be picked
  again. Shift-drag adds to what is selected.
- Fixed: a chord in the key, written on a note outside the key, kept that wrong note. It starts from the
  key's note below now.
- In Japanese, the undo steps of faders, pans, sends and written automation are in Japanese too.
- Fixed: after a double-click on a knob, fader or send (its normal value), automation in Touch kept writing it.
- **Right-click menus**: tracks, clips and the empty space on a track each have one. A clip's has
  cut, copy, duplicate, split, rename and delete, and an audio clip's tools too; empty space can
  paste, or add a clip or marker, right where you clicked. The ruler's plays from there, loops the
  bar or ends the song there; below the tracks, a right-click or double-click adds a track. The
  keyboard's menu key opens them too.
- Fixed: a fader or slider moved quickly could jump back when let go: the level went back towards where
  the drag began, and the strip stopped following undo and automation.
- **MIDI files with everything on one track** open as one track per instrument, each with its own pedal and bends. Tempo
  and time-signature changes after the start land where the file has them.
- **Your keyboard's knobs and faders move Label's**: right-click a fader, pan, send or effect
  slider → Learn MIDI Control…, then move a knob. Saved with the song; the moves are undoable, and
  record as automation in Touch, Latch and Write.
- **See what isn't sung yet**: phrases of a vocal track still being rendered are hatched on the clip and
  in the Vocal Editor, and in red if the voice couldn't sing them.
- **Label's Discord server**: Help → Join the Discord opens the invite, and Report a Problem can copy the
  report for a message there, for anyone without a GitHub account.
- **A "?" on each panel**: the mixer, effects, browser, piano roll, Vocal Editor, Takes editor and the audio
  load window each explain themselves on a small card, with the way to the guide's page.
- **Crash notes that say where**: a note now has the reason and the exact place, also from an installed
  Label, and Report a Problem includes a plugin's or a voice's crash on Windows too.
- **Vocals render from where you are**: the phrases after the playhead are ready first, on every
  track, not the song's first ones. It helps most with AI singing voices, which take their time.
- **Exporting a song with vocals** now shows how many phrases are still to be sung, and Cancel works while
  it waits for them (it used to export anyway). A long song on a slow PC no longer gives up after ten
  minutes.
- Fixed: two fingers on a touchscreen could enlarge the whole window like a web page.
- Fixed: a MIDI keyboard that another program was using when Label started (a browser, another DAW) was
  switched off for good. Label now says who has to let go of it, and uses it as soon as it's free. If yours
  went silent, turn it back on in Settings → MIDI.
- Label no longer holds the computer's MIDI outputs, which it doesn't use and other programs may need.
- **Quitting on a very busy PC**: Label, or a music program with the Label Vocal plugin, could stay
  open without a window after closing a song with vocals.
- Fixed: closing Label while it asked "Restore unsaved work?" threw that work away. It now asks again the next
  time, until you restore or discard it, also when Label was started by opening a song.
- Fixed: closing Label, or opening another song, while recording into a saved song threw the take away without
  asking. It now asks, and Save keeps the take.
- Fixed: opening another song while recording from a MIDI keyboard, and choosing Save, sometimes saved the song
  without that take. The Record button shows at once now that it records.
- Fixed: Save As while big files were still being copied into a song left them out of it. Label now says to wait.
- Fixed: a Save As that failed partway (a full disk, a file in use) left a folder behind, and trying the same
  name again said it already exists.
- **Smoother in big songs**: while a song of 60 tracks plays, the window now draws nearly every frame on time
  (it missed every other one), and the slowest steps of a zoom take under half as long.
- **Editors that fit a small window**: with the browser and the assistant open, the piano roll's,
  Vocal Editor's and mixer's buttons no longer run off the window. What doesn't fit moves into a
  **More** menu (…), the master strip stays in sight, and the mixer shows its faders at any size.
- Fixed: saving to a full disk could replace a good song file with half of one and say it was saved. The last
  save now stays, and Label says it couldn't write the new one.
- **Plugin windows behave**: they stay above Label only, not above your browser and everything else, and hide with it.
  Space, Home, Save, Undo and Redo work from them too, when the plugin has no use for the key.
- **See what slows a song down**: click the audio load in the status bar for each instrument's and effect's
  share of the time, and the latency it adds. Click one to select its track.
- **Delete a track with the Delete key**: click its header, then press Delete. A track with something on it
  asks first, from its × and its menu too.
- **Duplicate Track**: a copy right below the track, with its clips, takes, instrument, effects,
  sends and automation. It's in the track's right-click menu and the colour bar's.
- **Layer your takes**: Copy to a New Track, beside each take in the Takes editor, puts it on a track of its own
  to play along with the others.
- **Harmonies and doubles for vocal tracks**: right-click one → Add Harmony… and tick a third, a fifth,
  a sixth, an octave or a double. Each part sings the words on its own track, in the song's key.
- The status bar says what is going on: how to finish a recording (it goes on past the End) or get takes, and
  to keep tapping while you tap the tempo. A phrase still being prepared by the voice says so on its hatching.
- **Shift+S** and **Shift+M** solo and mute the current track. Adding a voice is in the track's right-click
  menu too.
- **Track commands by name**: Ctrl+Shift+P also duplicates, bounces, freezes or deletes the current
  track.
- Fixed a crash: opening another song, or closing Label, while a song was being exported.
- Fixed: Quantize with swing pushed the first note of every second bar late in 7/8, 3/4 and other odd
  time signatures. It now counts from each bar.
- **Play a drum kit by hand**: with musical typing (Ctrl+K) on a Drums track, A is the kick, S the
  snare, and the pads show their keys. Pads pressed on screen are recorded and captured as well, louder
  near the top.
- **AI singing voices on a busy computer**: their helper gets 30 seconds to start and to answer, not 10, so
  a slow start isn't taken for a crash. Closing Label no longer waits for a voice that is still starting.
- Fixed: stopping in the middle of a drawn pitch bend and playing from before it, or looping, left the notes bent. The same
  for mod wheel, expression and pedal lanes.
- Fixed: with an arpeggiator before it, a drum kit lost its computer keys (a held key made no sound).
  Key to sound can be measured on a kit, and says that Bluetooth headphones add a delay of their own.
- Capture MIDI takes only your latest try: with the song stopped, a pause of five seconds starts a new one.
  It used to bring every earlier try along.
- **Key touch**: if your MIDI keyboard sounds too quiet or too loud, Settings → MIDI makes its keys
  lighter or heavier, or plays every note equally loud.
- **You hear what you export, on Windows**: Label's output skips the computer's own sound effects (Dolby
  and the like), which boosted and squashed songs until loud parts broke up, and added delay.
  Settings → Audio → Sound effects turns them back on.
- **Clearer vocals**: consonants and breaths lost a little treble and gained some roughness on the way to the
  output, most at 48 kHz. Voices play as they were sung now. Voicebanks recorded at 48 or 96 kHz are read at the
  right moment (it was up to 2 ms late).
- **Breaths for vocals**: right-click notes in the Vocal Editor → Breathe Before This Note, or Breathe
  Between Phrases. The lyric `br` is a breath in every voice that has one.
- **Move a line's words along its notes**: right-click a note in the Vocal Editor → Lyrics One Note
  Later, or Earlier, to hold a syllable you forgot or take out one too many, in the whole phrase.
- Fixed: the EQ's and the compressor's lower knobs were cut off in the effects panel.
- **Damaged WAV files import**: a recording cut off by a crash in another program could crash Label,
  and one with a wrong length in it became a clip hours long. The song now gets a repaired copy, on
  pads and in the sampler too; the file itself isn't changed.
- **Voices that moved**: choose a missing voice where it is now, once, and Label finds it for the whole song,
  with the voices still beside it.
- **See the sound in the EQ**: while the song plays, the EQ draws which frequencies the track is made of behind its
  curve, after the EQ, so a boomy or harsh spot can be found by eye.
- **Presets for every effect**: the Presets menu of Label's own effects starts with some for common
  jobs: an even vocal, punchy drums, a hall on a bus, dub echoes, a phone line, notes that repeat.
- Fixed: a panel under the song could show a sliver of the one before it along its top edge, and the
  arpeggiator's card cut off its longer names and the Hold button.
- Fixed: a new or opened song kept the last one's scroll position, so its first clips could be out of
  sight.
- **Phone recordings and videos**: M4A, AAC and 3GP recordings, and the sound of MP4 and MOV videos, can be
  imported, previewed and put on drum pads (Windows and macOS).
- **Controls of Label's own**: the mixer has rotary knobs for trim and pan and proper faders with a
  dB scale, sliders fill in the track's colour (from the middle for pan and tuning), and lists open
  in the same style as the menus.
- **Play tracks into a bus**: the arrow at the bottom of a mixer strip sends the whole track to a bus
  instead of the master, so all the drums can go through one compressor and one fader. A folder or
  another bus can play into one too. The assistant can set it, and DAWproject files carry it both ways.
- **Mute a clip** (0): it stays in the song and makes no sound; again to unmute.
- **Send a song as one file**: File → Export Song as ZIP… has the song and all its audio, and File → Open
  Song from ZIP… (or a drop on the window) opens one.
- **A demo song** to open from the start screen (or File → New from Template): a minute of music made
  with Label's own sounds, to play, look into and change.
- Fixed: in a song in 6/8 (or any time signature that doesn't count quarter notes), audio that
  follows the tempo played at the wrong speed.
- **Quantize recordings**: Quantize Audio… in an audio clip's menu finds the hits and pulls them to the
  grid, as much of the way as you choose, without cutting anything. With several clips selected they
  all move together, so the microphones on a drum kit stay in step.
- **Join clips** (Ctrl+J): MIDI and vocal clips on a track become one, and so do audio pieces that
  were split. A held note the split had cut in two is whole again.
- **An icon and a new start screen**: an empty song offers its first track in one click (Vocal, an
  instrument, or audio to record), your recent songs, the templates, and files to bring in.
- **Rename a clip**: right-click it → Rename.
- **In Japanese, messages too**: why something couldn't be done now reads in the window's language
  instead of English.
- **Your voices, one press away**: a vocal track's voice name lists the voices you've used before, the
  last one first, and so does a clip's Voice menu. Choose voice folder… finds a new one.
- **Panels you can resize**: drag the top edge of the piano roll, mixer or effects panel, or the
  inner edge of the browser and the assistant. Label remembers each size; double-click an edge for
  the usual one.
- **Repeat a clip**: drag the top of its end to the right and it plays again and again; or Ctrl+L to
  repeat up to the next clip. Edit the notes once and every repeat changes. Separate Repeats makes
  each a clip of its own. Songs with such a clip need this version of Label to open.
- **Help → Report a Problem…** asks what happened and fills in the version, the computer, its audio device
  and the last crash. It shows all of it before you continue to GitHub.
- **A drum kit**: + Track → Instrument: Drums (or Instruments in the browser) adds a track whose
  notes play sixteen drums: kick on C2 (note 36), snare on D2, hi-hats on F♯2, G♯2 and A♯2, then
  claps, toms and cymbals up to note 51, as on most drum machines and keyboards. Hits ring to their
  end however short the note is, and closing the hi-hat stops the open one. Level and Tune for the
  kit can be automated. A MIDI file's drums (channel 10) come in on a Drums track instead of being
  left out, and go out on channel 10. The assistant can write drum parts now. Label calculates the
  sounds itself: no samples to download. Older versions of Label can't play these tracks.
- **Larger or smaller**: Ctrl+= and Ctrl+- draw everything in the window larger or smaller, Ctrl+0
  puts it back; or pick 80% to 200% in Audio Settings… → Display. Label remembers it. In a window
  too small for the size, it draws as large as fits. A shortcut you put on Ctrl+F, G, P, R or U
  works now too.
- **Your own drum sounds**: drop audio files on the drum kit's pads (D), from the browser or the
  computer's file window, or press Load Sound…. Each pad has its own level, pan, tuning, decay and
  name, can stop with its note, and can share a group whose pads stop each other. The sounds are
  copied into the song, and travel with presets and track templates. The piano roll names each
  row after its drum.
- **A sampler**: + Track → Instrument: Sampler, then drop any audio file on its card (D) and play it
  from the keyboard, higher and lower. Choose the part that plays on its waveform, loop it under a
  held note, set its root note, and shape it with attack, decay, sustain and release. The sound is
  copied into the song, and travels with presets and track templates. Older versions of Label can't
  play these tracks.
- **A step grid for drums**: a drum track's clip opens with a row for each drum. Click a step on or
  off, drag along a row to fill or empty several, and drag a hit up or down for its loudness. Steps
  go from 1/4 to 1/32, with triplets. They are the clip's ordinary notes: the Notes tool beside it
  moves and resizes them as before.
- **Changes made in a plugin's own window are autosaved**: turning a knob there, or drawing notes in
  a Label Vocal inside Label, now marks the song as edited and goes into crash recovery within a few
  seconds. Before, a crash lost them unless something else in the song had changed too.
- A plugin that is slow for a while on a busy computer is no longer taken for a crashed one, and one
  that did crash shows at once instead of after five seconds.
- **Tap the tempo** (T, or click BPM): tap in time with the music and the tempo at the playhead
  follows once you stop.
- **Recent songs** in the File menu: the last five opened or saved.
- **Label in Japanese, first part**: Settings → Language switches the window to Japanese at once.
  The main window, the mixer, the editors, the browser, Settings, the keyboard shortcuts, the
  dialogs and the automation lanes are translated; the assistant and the messages about files are
  still in English. English stays the
  default. Typing Japanese lyrics and names: the Enter that accepts the characters no longer also
  closes the text box.
- **Twenty more instrument sounds** in the browser, by group: electric piano, organ, basses, leads,
  pads, plucks, strings, bells and more. **Change Sound…** in a track's menu puts another one on a
  track you already have. The Bass and Lead lose a hiss that was never meant to be there, on
  new tracks; songs you have sound as they did.
- **A track's effects side by side** (D, or Effects in the status bar): a panel under the song with
  the current track's instrument and effects in the order the sound passes them, their controls
  and presets on each card. Drag a title to reorder (Alt: copy), drop an effect in from the
  browser, click a title to fold its card.
- **Slice a loop onto drum pads**: right-click an audio clip → Slice to Drum Pads. Each hit gets a
  pad on a new drum track, with a clip that plays them as the loop did: rearrange the beat, play
  the hits yourself, or change the tempo without stretching them.
- **Hum a tune, get the notes**: right-click a recording → Melody to Instrument Track, or Melody to Vocal
  Track for a voice to sing it. Label writes the melody it hears on a new track.
- **Beatbox a beat, get the drums**: right-click a recording or a drum loop → Beat to Drum Track.
  Label writes its kicks, snares and hi-hats on a new Drums track.
- **Choose the part of a file a drum pad plays**: its waveform is on the kit's card (D), with a handle
  at either end to drag. Handy after slicing a loop.
- **How long each sound is**, in the browser, in place of its size (which is in its tooltip).
- **Three more drum kits**: Boom, Dance and Lo-Fi, under Kit on the Drums card (D) or in the browser.
  They have the same drums on the same notes, so a beat you have can change kits. Older versions of
  Label play the standard kit instead.
- **Measure a song's loudness without exporting it**: Measure Loudness in the Export window (Ctrl+E)
  gives the song's or the range's loudness and peaks, and what streaming services will do with it.
- **A browser in the window** (B, or the button at the left of the transport bar): files,
  instruments and effects in a panel on the left. Go through your folders (Music, Documents,
  Desktop, Downloads and any you add), hear an audio file by choosing it, and drag it onto the
  song, or press Enter to add it at the playhead. Instruments and effects, Label's own and your
  plugins, are listed by maker with a search; drag an effect onto a track to add it there.
- **Split without selecting**: S with no clip selected splits every clip under the playhead. Splitting
  several clips is one undo step now.
- **Find a command** (Ctrl+Shift+P): type part of a name to do anything in the menus, add an effect
  or an instrument, or go to a marker. Each one shows its key. Sections of the user guide are
  listed too, and open at the right place.
- **Tracks named after what's on them**: an audio track still called Audio 1 takes the name of the
  first file put on it. A track you named keeps its name.
- **The toolbars fit the window**: at its first size the window cut off the Save button, and
  narrower ones hid Import, Assistant and Mixer too. The transport bar now closes up, then shows
  those buttons as icons, down to the narrowest window. Tune All and Flatten Drift in the pitch
  view are no longer cut off either.
- **The song's key in the piano roll**: choose it in the editor's bar (the pitch view uses the
  same one). Rows outside the key are dark and its root is tinted. With Keep in key, new notes
  land in it, and dragging or the arrow keys move notes along it, so a chord stays one of the key's.
- **Other tracks' notes behind yours**: Other notes in the piano roll's bar shows what the song's
  other clips play at the same time, in their tracks' colours. Drum kits are left out.
- **Whole chords in one click**: choose a chord in the piano roll's bar, or one that fits the song's
  key, and each click writes all its notes.
- **Right-click notes in the piano roll**: join, legato, chop, reverse, make chords, strum, humanize,
  louder and quieter. On a drum's row: fill every 2, 4 or 8 steps, move the row a step, or clear it.
- **Lyrics you can read in the Vocal Editor**: taller notes with larger words, in front of the pitch
  line. The sound a note starts is written above it only when it differs from the lyric.
- **Taller or lower rows** in the piano roll and Vocal Editor: Ctrl+Shift+scroll.
- **Zooming the piano roll stays where you point**: Ctrl+scroll keeps the beat under the pointer in
  place. Recording from the top now restarts the loudness reading, as playing from the top does.
- **The user guide inside Label** (Help → User Guide), with a search. The new Help menu also has the
  shortcuts, Find a Command and a way to report a problem.
- **Correct the pitch of a recording**: Edit Pitch… in an audio clip's menu finds the notes sung
  or played in it and shows them over a keyboard, with the pitch line. Drag a note to move it to
  another semitone (Alt: freely), double-click it to tune it, or Tune All to a key's scale by
  100%, 75% or 50% (notes outside the scale are striped; the key is saved with the song); Flatten Drift (or F on a note) holds a
  wandering note on its pitch and leaves its vibrato; each change is one undo step, and the
  clip plays the corrected audio, same timing, with the voice's vowels kept. Compare plays the
  recording as sung. Songs with pitch corrections need this version of Label to open.
- **Clips keep their beats when they move to another tempo**: in a song whose tempo changes, a clip
  of notes moved, pasted or duplicated into a slower part lost its last notes, and one trimmed at
  its start played different ones. Its length and notes now stay the same in beats, as does the
  space between clips moved together. Audio that doesn't follow the tempo lasts as long as before.
- **Song notes** (File → Song Notes…): a page for ideas, chords or what's left to mix, saved with the
  song.
- **Warp markers**: on an audio clip that follows the song's tempo, double-click the waveform to
  pin that moment of the file, then drag the marker's handle to move where it plays: the audio on
  either side stretches to meet it, at the same pitch. A selected clip shows the hits found in its
  audio (drum hits, note starts) as faint handles; click one to make it a marker. Arrow keys nudge
  a marker, double-click or Delete removes it, and the clip's menu has Remove Warp Markers. Songs
  with warp markers need this version of Label to open.
- **Tempo detection**: put an audio file into an empty song and Label listens for its tempo, then
  offers it in the status bar ("Set Song to 120 BPM"); Settings → Editing turns the offer off.
  Clip Tempo… (in an audio clip's menu) shows what the file sounds like, with a button to use it.
  A detector often hears half, double or two thirds of the real tempo: ÷2, ×2, ×2/3 and ×3/2
  buttons next to a detected tempo change it before it's used.
- **Earlier versions of a song** (File → Earlier Versions…): each save keeps the one before it. Open one
  to look or go back; the saved song stays as it is until you save.
- **Stretch and pitch audio clips**: Ctrl+drag an audio clip's edge to stretch it (it plays
  faster or slower at the same pitch, 25% to 400%). The clip's menu has Pitch and Speed…:
  semitones and cents (up to 24 semitones either way, at the same length), speed, and quality
  (Best, or Faster for many stretched clips). A badge on the clip shows its speed and pitch.
  A clip that follows the song's tempo gets a new tempo of its own when stretched. Songs with
  stretched or pitched clips need this version of Label to open.
- **Audio clips can follow the song's tempo**: Follow Tempo in a clip's ▾ menu makes it play
  faster or slower so its beats stay on the song's beats, and it keeps up when the tempo changes.
  Clip Tempo… sets the tempo the file was played at (the dialog mentions the file's own tempo when
  it has one). A badge shows the clip's tempo while it follows. Loops from a loop library (an ACID
  chunk) follow at their own tempo when imported; other files play as recorded, as before. Songs
  with clips that follow the tempo need this version of Label to open.
- **Pitch Shift works**: the effect passed sound through unchanged. It now shifts the pitch, in
  new songs and in songs saved with it.
- **The assistant knows every sound and effect**: it could only add five of the instrument sounds. It can
  use all of them now, change a track's sound, and add the arpeggiator.
- **Faster edits in big songs**: in a 200-track song an edit took over a second to show; it now
  shows in under half a second. The window gets only the tracks an edit changed, and "Edited" in
  a big song can appear a moment after the edit.
- **Automate VST3 and CLAP plugins**: a plugin's controls get automation lanes like Label's own
  effects. The lane menu offers the control last moved in the plugin's window, so move it there
  first; touch, latch and write record those moves, and the curves play on time.
- **Save New Version** (Ctrl+Alt+S): keeps the song as it was last saved and goes on in the next
  number, "My Song 2".
- **Clearer names**: the window with every setting is called Settings (it was Audio Settings), the
  built-in synth is Synth in the mixer, and a send has room for its bus's name.
- **Freeze a track** (Freeze Track in the track menu): Label renders the track's clips through its
  instrument or voice and effects in the background, then plays that file, so its plugins stop
  using the CPU. Its fader, pan, sends, mute and solo still work. A snowflake by the track's name
  unfreezes it. While a track is frozen its clips and effects can't be edited, and tempo, time
  signature and section changes are refused until it's unfrozen.
- **Sidechain keys**: the Compressor and the Gate can listen to another track or bus (Key in the
  effect's editor), to duck a bass under the kick or open a pad with each kick. Tracks that would
  feed back into their own key aren't offered.
- **Exports without a click at the start**: an export, stem or bounce with an effect that adds
  latency (the Limiter, many plugins) started late and jumped with a click about 10 ms in. It now
  starts in time.
- **Chords with one finger** (+ Effect → Chords, on an instrument track): each key plays a whole chord
  that fits the song's key. Choose the chord and its shape, strum it, add a bass note. Before an
  arpeggiator, one key plays an arpeggio.
- **An arpeggiator** (+ Effect on an instrument track): it plays the notes of a chord one after
  another in time with the song. Choose the rate, the order, one to four octaves, how long the notes
  are, swing, and Hold to keep a chord going. It works on clips and on what you play.
- **Gate, De-esser and Saturation**: three new effects in + Effect, with automation, presets and
  A/B like the others.
- **Audio load** in the status bar: how much of its time Label needs to make the sound, and how many
  gaps there were since you pressed play. Click it for the buffer size.
- **Export in mono**, and choose how long the file goes on after the last clip (from nothing to 20
  seconds). The Export window starts with the choices of your last export.
- **Title, artist and album in exported files** (WAV, FLAC and MP3), for music players to show.
- **Export a file per section, or only some stems**: Sections in the Export window saves the mix as
  one numbered file from each marker to the next, and stems can leave tracks out.
- **Bounce in Place** (in a track's colour-bar menu): renders the track to a new audio track right
  below it, with the same fader, pan and sends, so the mix sounds the same. The original is muted
  and kept. One undo step.
- **VCA folders, and faders that move together**: a folder can be a VCA (its strip's VCA button):
  its fader moves its tracks' faders instead of summing their sound, so their sends follow. In the
  mixer, Ctrl+click strip names (Cmd on a Mac) to select several; dragging one of their faders
  moves the others by as much.
- **Songs keep the automation of plugins you don't have**: saving a song on a computer without one
  of its plugins used to drop that plugin's automation (its settings were kept). Now everything is
  there when the plugin is back. Opening such a song says what is missing, and so does the mixer.
- **Delete a preset** you no longer want: the Presets menu on an effect or instrument has Delete a
  Preset….
- **Chorus and Phaser**: two new effects in + Effect, with automation, presets and A/B.
- **Effect presets and A/B compare**: a bar at the top of an effect's editor saves and loads
  presets for any effect, built-in or VST3/CLAP, and A/B switches between two versions of its
  settings. For a plugin with its own window, the ⋯ menu opens the bar.
- **Knobs for the drum pads and the sampler**, with an envelope to drag on the sampler; the whole kit's
  settings are in sight beside its pads.
- **A new compressor** that works in decibels, with a knee, parallel mix and a low cut for what it
  listens to. It, the limiter, the gate and the de-esser show how far they turn the sound down as
  the song plays. Songs with the old compressor sound as before.
- **A delay that keeps time with the song**: from 1/32 to a whole note, dotted and triplet, or a time
  you set. Ping-pong, and cuts that make each echo softer. **The filter** is now low-pass, high-pass,
  band-pass or notch, 12 or 24 dB, with resonance. Songs with the old ones sound as before.
- **Label's own effects have proper controls**: knobs in place of rows of sliders. The EQ shows its
  curve: drag a band's point to move it, scroll over it to make it wider or narrower. The compressor
  shows what it does to each level.
- **A panel for the built-in synth** (D, or click it in the mixer): choose each oscillator's wave and
  voices and the filter's kind, shape both envelopes by dragging them, and turn its drive, chorus,
  delay and reverb on. It was a list of sliders, and the waves could only come from a preset.
- **Move effects in the mixer**: drag an effect's slot to another place, or onto another track or
  bus (hold Alt on release to copy it). Alt+Up/Down moves a focused effect. One undo step each.
- Fixed: each scan for plugins turned the order of the plugin menus around. They're in order of name.
- **Loudness on the master strip**: integrated loudness (LUFS) while you play, with momentary,
  short-term and true peak. True peak turns red above -1 dBTP. Starting from the top, or clicking
  the readout, starts it again.
- **Find the lyrics a voice can't sing**: click "1 lyric missing" on a vocal track to open the clip with
  those notes selected.
- **Input trim, phase invert and pre-fader sends**: each strip has a trim knob (±24 dB, before the
  effects, with its own automation lane) and a Ø button that flips the track's polarity, and each
  send has a Pre switch so the fader doesn't change what it sends.
- **Ripple, nudge and slip**: a Ripple switch in the transport bar. With it on, moving a clip,
  trimming its end, or deleting or cutting it moves what comes after it on that track (other
  tracks stay put), all in one undo step; it's saved with the song. The arrow keys nudge the
  selected clips a grid step (Alt+arrow: 10 ms). Ctrl+Alt+drag a clip to slide its content inside
  it without moving the clip.
- **Find missing audio**: when a song's audio files were moved or renamed, Label says so in the status
  bar. Choose a folder and it looks for them by name, or point to a file yourself; it copies them back.
- **Folder tracks**: + Track > Folder, or "New Folder With This Track" on a track's colour bar.
  A folder holds tracks and plays them through its own fader, pan, mute and solo (it has a strip
  in the mixer too). Put tracks in by dragging them onto it, with Alt+Up/Down (they step into and
  out of folders), or from the colour bar's menu. The arrow on the folder hides its tracks (they
  still play) and its lane shows their clips at a glance. Unpack a folder to keep its tracks, or
  delete it with them. A folder's volume and pan can be automated too: the A button on its
  header opens its lanes (drawn, not recorded live, like the master's), and sections carry its
  curves along. Songs with folders need this version of Label to open.
- **Track order and colour**: drag a track's header up or down to move the track (a line shows
  where it lands; Escape cancels), or press Alt+Up/Down on its name. Click the colour bar on a
  track's left edge to pick one of eight colours, or to move the track. The mixer and the saved
  song follow the new order, and each change is one undo step.
- **Sections**: the stretch from a marker to the next one can be duplicated, moved or deleted
  as a whole, from the marker's editor (Enter or double-click on it) or with keys on the marker:
  Ctrl+D duplicates it, Alt+Left/Right moves it before the previous section or after the next.
  Every track's clips (take folders too), automation, tempo and time-signature changes and markers
  in it go along, what follows moves to make room or close the gap, and Ctrl+Z undoes it in one
  step. The AI assistant can do it too ("repeat the chorus").
- **Markers**: a Markers lane above the tempo lane. Double-click it (or press M at the playhead)
  to add one and type its name; click a marker to go there, drag it to move it, double-click it
  or press Enter to rename it or pick one of nine colours, Delete to remove it. The , and . keys
  jump to the previous and next marker. Markers stay on their bars when the tempo changes, are
  saved with the song, go into exported MIDI files, and the AI assistant can see and set them
  ("mark bar 17 as the chorus").
- **Time-signature changes along the song**: a Signature lane under the tempo lane. Double-click
  it to add a change at a bar (type 3, or 3/4), drag it to another bar, double-click or press
  Enter to change it, Up/Down for a beat more or less, Delete to remove it. The ruler, grid,
  snapping, bar numbers, MIDI import and export and the AI assistant all count bars on them.
  A change keeps the song's beat note (the bottom number), so nothing moves in time; only the
  bar lines do.
- **Capture MIDI keeps the pedal and the wheels**: the sustain, sostenuto and soft pedals, the
  modulation wheel, breath, expression and pitch bend you played are in the captured clip. Played
  over a clip, a capture goes into it or replaces it, as "Over a clip" in the MIDI settings says.
- **Loops no longer play silent**: audio files with a tempo in their name ("Kick 120bpm.wav") or
  loop data from a loop library (an ACID chunk) played nothing, and exporting a song with them
  could hang or crash. They now play as recorded, at their own speed.
- **Tempo changes along the song**: a tempo lane under the ruler (add, drag, delete changes); the
  ruler, grid, clips, the piano roll and the Lyric sheet follow it, and the BPM box shows the tempo
  at the playhead. Vocals, MIDI and automation stay on their beats.
- **Small grey text is easier to read**: hints, units and lane names were too dim on the dark panels.
- **Fades, clip gain, Normalize and Reverse on audio clips**: drag the handles at a clip's top
  corners to fade it in or out, and pick each fade's curve (linear, convex, concave, S) in the
  clip's ▾ menu. The clip's gain badge drags up or down (double-click to type a value), and the
  waveform follows it. Normalize sets the gain so the clip peaks at -1 dB; Reverse plays it
  backwards. Overlapping audio clips crossfade, and every clip's edges get a 5 ms fade so cuts
  never click; both can be turned off in Settings → Editing.
- The AI assistant counts bars and beats on the tempo map, and can add, change and remove tempo
  changes at a bar. In 6/8 and other x/8 time signatures its beats are eighth notes, as in the
  timeline.
- **A voice's terms of use**: the first time a song sings with a voice, the status bar offers its readme,
  terms, licence and credits files (also from the Vocal Editor's Voice menu). A DiffSinger voice's
  vocoder is included, and a vocoder whose licence says non-commercial is pointed out. Readmes
  saved as UTF-16 now read correctly.
- **Import songs from UTAU, OpenUtau and MIDI**: File → Import… (or drop the file) takes UST,
  USTX and MIDI files: a track per part with its notes, lyrics, tempo changes and time signature,
  and the voice the file names when it's on this PC. MIDI tracks without lyrics come in as
  instrument tracks.
- **UTAU's pitch bends** (Mode2: PBS, PBW, PBY, PBM) now import as the Vocal Editor's pitch
  curve, so a UST sings with the bends its author drew; the track's automatic pitch is turned off
  for them (turn it back up in the Vocal Editor's Track panel).
- The mixer opens taller, so its faders have room (their M and S buttons were cut off in an
  800-pixel-high window). The Vocal Editor's title names the track only when the clip has a name
  of its own.
- **Play and record from a MIDI keyboard**: the selected instrument track plays whatever MIDI
  keyboard is connected, and Record (R) writes what you play into a MIDI clip on it, without arming
  it. Clicking a track's header or one of its clips selects it (it's tinted), and a new track is
  selected as it's added. The round arm button is on instrument tracks too: armed tracks keep
  playing when you select another one, so several can play together. Audio Settings → MIDI →
  "Selected track: Plays MIDI without arming" turns the first part off, if you'd rather arm every
  track yourself.
- **Play and record vocal tracks from a MIDI keyboard**: a selected (or armed) vocal track plays
  a soft tone for the notes you play on a MIDI keyboard or with musical typing (the voice can't
  sing a note before it's rendered), and Record or Capture MIDI writes them as notes for the voice
  to sing. Add the lyrics after, in the Vocal Editor or the Lyric sheet.
- **Capture MIDI** (Edit → Capture MIDI, Shift+R): played something good without recording? Label
  keeps what you play on a MIDI keyboard or with musical typing, and Capture MIDI turns the latest
  take into a MIDI clip on the selected (or armed) instrument track. Played along with the song,
  the notes land where you played them; played while stopped, they start at the playhead.
- **Sustain pedal in musical typing**: hold Tab, as in Logic. **Edit → MIDI Panic** stops every
  note on every track at once (a note stuck after a plugin or keyboard went away).
- **Levels in the track list**: every track, bus and folder has a meter beside its name, so it's plain
  which ones make sound with the mixer closed. An icon says what each track is: audio, instrument,
  drums, vocal or bus.
- **A MIDI light** in the status bar blinks when a note comes in from a MIDI keyboard or musical
  typing, so it's plain whether Label hears your keyboard. Click it for the MIDI settings.
- **Key to sound**: Audio Settings → MIDI → Measure times how long a key takes to sound through
  the selected track: in Label (measured, five notes) and in the audio device (as it reports it).
- **Quantize on input**: Audio Settings → MIDI → Quantize snaps the notes you record or capture to
  1/4, 1/8, 1/8-triplet, 1/16 or 1/32 notes as they come in. Off (as played) by default.
- **MIDI keyboards in Audio Settings**: Audio Settings → MIDI lists every MIDI keyboard or
  controller connected, each with a switch to turn it off (kept for next time), and "Look again"
  finds one just plugged in.
- Recording MIDI over a MIDI clip merges the new notes into it, as before; Audio Settings → MIDI →
  "Over a clip" can make it replace what was there instead.
- **Musical typing** (Ctrl+K, or Edit → Musical Typing): the computer's keys play the selected (or
  armed) instrument tracks, A to K the white keys and W E T Y U O P the black ones; Z/X change the octave, C/V the
  velocity. The status bar shows it's on; letter shortcuts wait until it's off.
- Fixed: on short notes with a long glide, the sung pitch could jump where one glide ran into the
  next. It now moves smoothly through both.
- **File → Export MIDI…**: the song's instrument and vocal notes as a MIDI file, with the tempo
  changes, the time signature, track names and the vocal lyrics, for other DAWs, notation programs
  and singing tools.
- **Open songs from other DAWs**: File → Import… (or a drop on the timeline) takes DAWproject files,
  which several of them can export. Tracks, folders, buses, sends, notes, audio clips, automation,
  tempo and markers come in; plugins don't, and Label says what else was left out.
- **File → Export DAWproject…**: the song as a .dawproject file, the open format Bitwig Studio, Cubase
  and Studio One read: tracks, folders, buses and sends, notes, audio clips, automation, markers and
  tempo. Instruments and effects don't go along, and vocal tracks go as notes; Label says so when a
  song has any.
- **File → Song Credits**: every voice the song sings with, from the voices' own credits files, to
  copy or save next to a release.
- **Speed up or slow down gradually**: right-click a tempo on the tempo lane → Glide to the Next Tempo.
  Clips, notes and automation keep their beats; exports, the assistant and sections know about it.

## 0.9.0: first early release (December 2026)

The first version you can install instead of building from source. Windows is the main platform;
a Linux AppImage comes with it; macOS builds from source but hasn't been tried yet.

**A DAW**
- Audio, instrument and vocal tracks on a timeline; buses and sends; a mixer with built-in effects
  (EQ, compressor, limiter, reverb, delay, filter, pitch shift).
- MIDI clips and a piano roll; four built-in instruments, or your own VST3 and CLAP plugins. Each
  plugin runs in its own helper program, so a crashing plugin can't take your song down.
- Recording with loop and punch, count-in, takes and comping; automation (read, touch, latch, write).
- Export to WAV, FLAC or MP3: the song, a range, or stems, with loudness targets and a report.
- Autosave and crash recovery, also for a recording cut off by a crash.

**Singing**
- A vocal track's Vocal Editor: type lyrics (Japanese kana or romaji, or English), shape the pitch
  with a pen, vibrato and glides, and Volume, Gender, Tension and Breath lanes.
- UTAU voicebanks (CV and VCV), sung by Label's own renderer; DiffSinger voices, sung by ONNX Runtime
  in a helper program. Bring your own voices: Label never bundles or downloads any.
- **Label Vocal**: the same engine as a VST3/CLAP plugin with its own Vocal Editor, for other DAWs
  (tested in REAPER).
- **The Sounds lane**: see which sounds (UTAU) or phonemes (DiffSinger) each note sings, drag where
  they start, change a crossfade, pick another sound, or spell a DiffSinger word yourself.
- **The Lyric sheet**: a track's words, one line per phrase; edit a whole line at once.
- **A voice per clip**: a clip can sing with its own voice, so one track can hold a duet.
- **Native English**: English UTAU voicebanks recorded in ARPAsing sing with their own English
  sounds, and English DiffSinger voices spell words the CMU dictionary knows. UTAU sounds are
  levelled to one loudness, so no syllable jumps out.
- DiffSinger notes are heard as you place or drag them (a soft tone stands in until the voice is
  ready).

**An AI assistant (optional, your own key)**
- A chat panel that edits the song for you as one undo step, with Anthropic or any OpenAI-compatible
  provider (a model on your own computer works too), and LabelMCP for your own agent (Claude Code,
  Codex...). Off until you set it up.

**Since the last source snapshot**
- A zoom bar (−, Fit, +) and Z to see the whole song; a sheet of every keyboard shortcut (? or F1);
  mixer faders in line; Count-in and Punch as words; each plugin listed once; new clips named after
  their track; the voice shown in the Vocal Editor; File → About.
- Fixed: a crash when a song or plugin closed while a voice was still being analysed; a plugin
  bounce that came out silent on a very busy PC; a song moved between Windows and macOS/Linux losing
  its voicebank path; on macOS and Linux, the voice helper not ending; quiet, breathy UTAU vowels
  sung as noise.

**Known limits**
- Unsigned: Windows SmartScreen says "Windows protected your PC" the first time. Click
  **More info → Run anyway**.
- macOS hasn't been tried yet (help welcome: `docs/mac-guide.md`).
- English on a Japanese voicebank is sung with its Japanese sounds; native English needs an English
  (ARPAsing) UTAU voicebank or an English DiffSinger voice.
