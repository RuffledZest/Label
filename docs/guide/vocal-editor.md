# The Vocal Editor

How to make a vocal track sing: give it a voice, write notes and lyrics, and shape how each note
is sung. Label sings with voices you already have, a UTAU voicebank or a DiffSinger voice; it
never bundles or downloads any.

## Start a vocal

- Add a vocal track with **+ Track → Vocal Track**, or **Vocal** on the start screen.
- Click **Choose voice…** on the track's header and pick the voice's folder: a UTAU voicebank
  (with `oto.ini`) or a DiffSinger voice (with `dsconfig.yaml`). Label remembers it: next time, the same
  button (and the voice's name, to change it) lists the voices you've used, the last one first.
- **Add a Voice from a Folder…** is also in the track's right-click menu and the command finder
  (**Ctrl+Shift+P**).
- Moved your voices, or opened a song from another computer? The voice's name says **(not found)**. Click
  it and choose the voice where it is now, once: Label finds it for the song's other tracks and clips,
  and the voices that are still in the folder beside it.
- A voice you downloaded as a **ZIP** needs no unpacking: choose **Install voice from ZIP…** in the same list,
  or drop the ZIP on a vocal track (elsewhere in the window it gets a new one). Label keeps the file names
  right, also Japanese ones, and puts the voice in **Label Voices** in your Documents folder. Programs in the
  ZIP are left out.
- A voice that comes with a picture shows it beside its name.
- A DiffSinger voice with several **colours** (Soft, Power...) lists them at the top of the same list.
  The track sings in the one you pick; a clip can have another, from its **Voice** menu.
- Double-click empty space on the track to add a one-bar clip, then double-click the clip to open
  it in the Vocal Editor. **Esc** selects nothing, then closes the editor; the expand button beside
  its close button gives the editor the whole window.

The voice sings each phrase once it has been rendered, in the background, starting with the ones
after the playhead. While you place or drag
a note you hear it: a DiffSinger voice sings it at a quick, lower quality, with a soft tone at the
note's pitch until it's ready.

A **hatched** phrase, in the editor or on its clip, is silent because the voice is still singing it.
Hatched in red, the voice couldn't sing it: the voice's row by the track's name says why.

## Notes and lyrics

The editor has two tools in its bar: **Notes** (**N**) and the **Pitch** pen (**P**).

- With Notes, click to add a note, drag to move it, and drag an edge to change its length. **↑**
  and **↓** move the selected notes a semitone (Shift: an octave). **Quantize** (**Q**) snaps the
  selected notes, or all of them, to the grid; the **▾** beside it sets strength and swing.
- **Double-click a note** to type its lyric. Enter keeps it; **Tab** and **Shift+Tab** keep it and
  move to the next or previous note.
- When the voice has no sound for a lyric, its track says **1 lyric missing**. Click that to open the
  clip with those notes selected; click again for the next clip that has some.
- **Ctrl+Shift+scroll** makes the rows taller or lower, and the words with them; **Ctrl+scroll**
  zooms in time.
- **Lyrics…** fills a whole line at once: type or paste it, and it fills the selected notes (or
  all of them) in time order, one syllable per note. With **Add notes for extra syllables** on,
  syllables beyond the last note get new notes after it.
- **Words one note off?** Right-click the note that should have held the word before it → **Lyrics One
  Note Later**: it holds (`+`), and every word from there to the end of the phrase moves to the next
  note. **Lyrics One Note Earlier** takes a word too many out and closes the gap. With several notes
  selected, only their words move.
- **Breaths**: right-click a note → **Breathe Before This Note**, or select a whole line or clip →
  **Breathe Between Phrases** for one in every gap. A breath is a note with the lyric `br`, to move,
  shorten or make quieter like any other. Every AI voice has a breath. A UTAU voicebank has one only if
  its maker recorded it: if not, the note is silent and counts under "lyrics missing".
- **"1 sound silent"** on a UTAU track: the voicebank lists that sound, but its recording is missing or can't be
  read. Hover it for the file's name, or click it to show the notes. Put the recording back in the voicebank's
  folder, and the next edit sings it.
- Japanese lyrics can be kana (さくら) or romaji (sakura). `+` holds the note before.
- For English, choose **English** under Lyrics in the editor's Track panel. Type one word per
  note, and give each further syllable its own `+` note ("amazing" is 3 notes). An English UTAU
  voicebank recorded in ARPAsing, or an English DiffSinger voice, sings with its own English
  sounds; a Japanese voicebank sings English with its Japanese sounds.
- A DiffSinger voice that knows other languages too (Chinese, Korean) lists them there. Type one
  syllable per note with spaces between ("ni hao"), or Chinese characters, as the voice spells them.

You can also play notes in from a MIDI keyboard or with musical typing (**Ctrl+K**): a selected or
armed vocal track plays a soft tone for what you play, and Record or **Capture MIDI** (Shift+R)
writes the notes for the voice to sing. Add the lyrics afterwards.

## The Lyric sheet

**Lyric sheet** in the editor's bar opens a panel with the track's words, one line per phrase, in
time order across all its clips. A phrase ends at a rest or a gap of at least a beat.

- Choose a line to select its notes; clicking it also moves the playhead there. A line in another
  clip opens that clip.
- Edit a line, then press Enter or click away: its notes change in one undo step, one syllable per
  note. With fewer syllables than notes, the notes left over hold the last one (a Japanese line
  shows them as ー); with more, the line's last note is split for them. **Esc** cancels.

## Pitch, vibrato and expression

- **Auto pitch**, in the Track panel, sets how much glide, vibrato and natural wobble Label adds:
  0% sings flat steps, 100% is Label's default, 200% exaggerated. For a DiffSinger voice it sets
  how expressive the voice's own pitch is: lower sings plainer, 100% and up as it was trained.
- Select notes to set their **Vibrato depth**, **Vibrato rate**, **Vibrato delay** and **Glide
  in** in the Note panel. A value you haven't set shows Label's automatic choice, marked Auto;
  **Auto** beside a slider, or **Reset to automatic**, puts it back. A DiffSinger voice sings its
  own vibrato and glides: reshape them with the pitch pen instead.
- With the **Pitch** pen, drag to draw the pitch line. Alt-drag or right-drag makes that part
  automatic again.
- The lanes under the grid are **Volume** (dB), **Gender** (younger to deeper), **Tension** (soft
  to pressed) and **Breath** (clean to breathy), plus **Velocity**. Drag to draw a curve; Alt-drag
  or right-drag resets it. A DiffSinger voice shows only the lanes it supports.

## The Sounds lane

The **Sounds** lane shows what each note sings: each sound (UTAU) or phoneme (DiffSinger) as a
block. Sounds you've changed have an accent border.

- **UTAU voices**: drag a block's left edge to start its consonant earlier or later (the vowel
  still lands on the note), and drag the dot at the end of its ramp to change the crossfade with
  the sound before. Click a block to pick another sound from the voice's list, closest first.
  **←** and **→** move the start by 5 ms, **Ctrl+←** and **Ctrl+→** the crossfade (Shift: 25 ms).
- **DiffSinger voices**: drag a phoneme's left edge to move where it starts. Click a phoneme to
  spell its whole word from the voice's phonemes; **Automatic** goes back to the dictionary's
  spelling.
- Double-click a block, or press Delete, to make it automatic again. Typing a new lyric into a
  note starts it from automatic.

## Harmonies and doubles

Right-click a vocal track → **Add Harmony…** and tick the parts you want: a third above or below, a
fifth above, a sixth below, an octave either way, or a double. Each becomes a track of its own
below, singing the same words.

- The number counts notes along the key, starting from the one you sing: in C major, a third above C is
  E, and a fifth above is G. An **octave** is the same tune, much higher or lower.
- For a first try, tick **Third above**. Add **Third below** or a **double** for a fuller chorus.
- The parts stay in the song's key, chosen in the same window. With no key chosen Label goes by the
  song's notes, and says which key it took.
- They are ordinary notes. Where a part clashes with a chord, open it and move that note.
- A part starts 6 dB quieter than the lead and to one side: set its fader and pan to taste. For a
  harmony in the chorus only, delete its other clips.
- A **double** sings the same notes with slightly different timing and pitch, which thickens a voice
  where an exact copy would only make it louder.
- Change the lead's melody afterwards and the parts stay as they are: delete them and add them again.

## A voice per clip (duets)

The **Voice** menu in the editor's bar shows which voice the open clip sings with. Pick another
voice there, or **Choose voice folder…**, to have this clip sing with its own voice while the
rest of the track keeps the track's voice: one track can hold a duet. On the timeline, such a clip
shows its voice's name after the clip's name. Each change is one undo step.

## Import songs

**File → Import…** (Ctrl+I), or dropping a file on the window, takes UTAU (UST), OpenUtau (USTX) and MIDI files. Each part becomes a track with its notes and
lyrics, in one undo step; a MIDI track without lyrics comes in as an instrument track. A song with
no clips yet takes the file's tempo changes and time signature; a song with clips keeps its own,
and a warning says when the file's tempo was different. The voice the file names is used when it's on this PC; otherwise a warning
names it. A UST's pitch bends come in as the pitch line, with the track's Auto pitch set to 0% so
they sing as drawn (turn it back up in the Track panel).

What becomes of a MIDI file:

- A file with the whole song on one track, a channel for each instrument (a type 0 file), comes in as a track
  per channel, named after the channel, each with its own pedal and bends. An instrument that plays on many
  channels at once (MPE, when the file says so) stays one track.
- Drums on channel 10 go to a Drums track (see [Drums](drums.md)), also in a file with lyrics, where they
  aren't sung.
- In a song with no clips yet, the file plays at 120 BPM in 4/4 until it sets its own tempo and time
  signature, as MIDI does. A tempo set within a sixteenth of a beat after the start counts as the start's.
- A song keeps one beat note throughout (the 4 of 4/4), taken from the file's first time signature. A later
  change on another beat note comes in as a bar of the same length on the song's beat: 6/8 in a song in 4 is
  3/4, with the bars in the right place but the beats grouped in threes, not in two halves. A change that has
  no such bar, such as 7/8 in a song in 4, is left out, and a warning names it; the changes after it stay
  where they are in the music.

DAWproject files from other DAWs come in the same way: see
[Bring in a song from another program](mixing.md#bring-in-a-song-from-another-program).

## A voice's terms of use

When a song sings with a voice whose terms you haven't read on this PC, the status bar offers its
readme, terms, licence and credits files. **Terms of …** in the Vocal Editor's Voice menu opens
them later. For a DiffSinger voice, its vocoder's files are shown too, and a vocoder whose licence
says non-commercial is pointed out.
**File → Song Credits…** lists every voice the song sings with, from the voices' own credits
files, to copy or save next to a release.

## Where DiffSinger singing is kept

What a DiffSinger voice has sung is kept on this computer, so a song opens with its vocals already sung
and doesn't sing them all again. Each phrase is used again only while its notes, lyrics, curves, voice and
vocoder files and Label's version are the same; change any of them and that phrase is sung again. A new
version of Label sings everything once more. UTAU voices, and the Label Vocal plugin, sing again each time.

- **Where**: `%LOCALAPPDATA%\Label\Sung` on Windows, `~/.config/Label/Sung` on Linux. The files hold the
  lyrics and the singing and are never uploaded (see [PRIVACY.md](../../PRIVACY.md)).
- **How much**: at most 1 GB, shared by all songs; the phrases not used for longest go first. Nothing is kept
  on a disk with less than 2 GB free.
- **Turning it off**: **Settings → Editing → DiffSinger voices** shows how much room they take. Untick **Keep
  what they sang on this computer** to delete them and keep no more. It is on at first.
- Everything in the folder can be sung again, so you can also delete the folder yourself while Label is
  closed. A damaged file is sung again too.
