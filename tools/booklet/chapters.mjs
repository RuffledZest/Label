// The booklet's text. In it: {key:record} is that command's key, from the app's own list (ui/src/keys/keymap.ts);
// [[Shift]] a key drawn as one; **bold**; `picture` names one of shots.mjs and `graph` one of graphs.mjs.
// Say what a thing is, then the steps, then an example. The guide (docs/guide) goes further: point to it.

const p = (...words) => ({ kind: "text", words });
const steps = (title, ...items) => ({ kind: "steps", title, items });
const list = (...items) => ({ kind: "list", items });
const example = (title, words) => ({ kind: "example", title, words });
const tip = (words) => ({ kind: "tip", words });
const picture = (name, caption) => ({ kind: "picture", name, caption });
const graph = (name, caption) => ({ kind: "graph", name, caption });
const table = (head, ...rows) => ({ kind: "table", head, rows });
const h = (words) => ({ kind: "heading", words });
/** Starts a new page, where a chapter is best split. */
const onNewPage = (part) => ({ ...part, page: true });

export const chapters = [
  {
    title: "The window, part by part", intro: "Label has one window. The song is in the middle, its controls along the top, and the editors open at the bottom.",
    parts: [
      picture("window"),
      onNewPage(h("The bar along the top")),
      picture("transport"),
      p("Two things to remember: {key:findCommand} finds any command by a part of its name, and {key:undo} takes back anything you did. You can try everything."),
      table(["Word", "What it means here"],
        ["Track", "One player: a drummer, a bass, a singer. It has one row in the song and one strip in the mixer."],
        ["Lane", "The long empty part of a track's row, where its clips lie. Markers, Tempo and Signature have lanes too, at the top."],
        ["Clip", "A piece of music on a lane: notes for an instrument or a voice, or a recording. Some programs call it a pattern or a region."],
        ["Playhead", "The thin line that moves while the song plays. It shows where you are."],
        ["Range", "The part you drag along the top of the ruler. Loop repeats it, Punch records inside it."],
        ["Current track", "The track you clicked last. Your keyboard plays it, and {key:toggleEffects} shows its effects."]),
    ],
  },
  {
    title: "A first song in ten minutes", intro: "A beat, a bass, chords, and then the sound of it all together. Start with File → New Song.",
    parts: [
      steps("1. A beat", "Click **+ Track → Instrument: Drums**.", "Double-click the track's empty lane. A clip of one bar appears.", "Double-click the clip. The step grid opens: a row for each drum.",
        "Click the steps in the picture below, then press {key:togglePlay}."),
      graph("beat", "One bar in sixteen steps. This beat fits pop and rock. More beats are in chapter 6."),
      steps("2. Make it longer", "Press [[Esc]] to close the grid, and click the clip once.", "Press {key:duplicate} three times: the bar plays four times.", "Press {key:togglePlay}: the song starts again at its end while you work. That is Loop, the round arrow at the top; {key:toggleLoop} turns it off and on."),
      steps("3. A bass", "**+ Track → Instrument: Bass**, double-click its lane, double-click the clip.", "Click a low A (A1) at the start of the bar. Drag its right edge to make it half a bar long.", "Add an E or a G in the other half. Low notes sound best alone: one at a time."),
      steps("4. Chords", "**+ Track → Instrument: Electric Piano**, and a clip in the same way.", "Click A3, C4 and E4 at the same place: that is the chord A minor.", "Copy it to the next bars and move it up or down with the arrow keys."),
      steps("5. Balance and save", "Press {key:toggleMixer}. Pull every fader down a little, then bring up the drums first, the bass next, the chords last.", "Press {key:save}. Label also keeps a recovery copy as you go."),
      tip("Prefer to start from something finished? **Open the demo song** is on the start screen: press play, then change one thing at a time and listen."),
    ],
  },
  {
    title: "Time: bars, beats and tempo", intro: "Music is counted. The ruler counts bars; most songs have four beats in each.",
    parts: [
      graph("time"),
      list("**Tempo (BPM)** is how many beats go by in a minute. Ballads are about 70, pop about 100 to 120, house about 125, drum and bass about 174.",
        "**Position** reads bar.beat.sixteenth: 5.3.1 is bar 5, third beat, first sixteenth.",
        "**Snap** makes clips and notes jump to the grid. Hold [[Alt]] while you drag to place them freely."),
      steps("Find a song's tempo by tapping", "Play the music, in Label or on your phone.", "Press {key:tapTempo} on each beat, where you would clap: at least four times, evenly.", "The number settles as you go on. Stop tapping and it stays. Random taps give a random tempo, so follow the beat."),
      h("Where the song ends, and looping"),
      list("Drag the **End flag** to where the song should stop. Without one, it stops after the last clip.", "{key:toggleLoop} repeats: the range if you made one, else the whole song.", "To make a range, drag along the ruler's **top edge**.", "Playing and you scrolled away? The view stays where you put it. {key:followPlayhead} follows the playhead again, {key:zoomToFit} shows the whole song."),
    ],
  },
  {
    title: "Tracks and clips", intro: "Tracks hold the players, clips hold what they play. Most of making a song is copying clips and changing the copies.",
    parts: [
      picture("track"),
      table(["Kind of track", "What goes on it"], ["Instrument", "Notes, played by a synth, a kit, a piano or a plugin"], ["Vocal", "Notes with words, sung by a voice you bring"], ["Audio", "Recordings and sound files"], ["Folder", "Other tracks, together, with one fader for them all"], ["Bus", "Sound from other tracks, for a shared reverb or a group. It's in the mixer"]),
      h("Working with clips"),
      table(["To do this", "Do that"],
        ["Select several", "Drag a box over them on empty space, or [[Ctrl]]-click each"],
        ["Copy it after itself", "{key:duplicate}"], ["Cut it in two at the playhead", "{key:split}"], ["Make it shorter or longer", "Drag its edge"],
        ["Repeat it many times", "{key:repeatClips}, then drag its right edge"], ["Stretch a recording to fit", "[[Ctrl]]-drag its edge"], ["Fade in or out", "Drag the small handle in an audio clip's top corner"],
        ["Silence it for now", "{key:muteClips}"], ["Delete a track", "Click its header, press [[Delete]]. {key:undo} brings it back"]),
      example("Build a song from one loop", "Make 8 good bars. Copy them until you have 48. Now take things away: only the chords in the first 8, no drums before the chorus, no bass in the bar before it. A song is mostly the same loop with something missing."),
      tip("Press {key:addMarker} at each new part and name it Verse, Chorus, Bridge. A marker's menu can move or copy the whole part."),
    ],
  },
  {
    title: "Notes and the piano roll", intro: "Double-click a clip on an instrument track. Time goes from left to right, and higher is a higher note.",
    parts: [
      picture("pianoroll"),
      list("**Add** a note with a click, **delete** it with [[Delete]], **move** it by dragging. {key:notesSelectAll} selects them all.", "**Select a few**: [[Ctrl]]-drag a box around them. Add [[Shift]] to keep the ones you had.", "**↑** and **↓** move the selected notes by one key, with [[Shift]] by an octave (12 keys)."),
      onNewPage(h("Which notes fit together?")),
      graph("keys", "A key is a set of seven notes that fit. The first one feels like home."),
      p("Choose the song's key in the editor's bar (two lists: the first note, then Major or Minor). The rows outside it get darker: stay on the others and little sounds wrong. **Keep in key** does it for you: every note you add or move lands on a note of the key. With **Triad in key** in the bar's Chord list, each click writes a whole chord that fits."),
      h("Make it feel played"),
      list("**Velocity** is how hard a note is hit: louder, and often brighter. Lower every second hi-hat and a stiff beat starts to move.", "**Quantize** ({key:notesQuantize}) pulls notes to the grid. In its ▾ menu, a strength of 50 % goes only half the way and keeps some of the feel. **Swing** makes every second step late, as in hip-hop and jazz.", "**Humanize**, in the right-click menu, does the opposite: small differences in time and loudness."),
      example("Four chords that always work", "In C major, one bar each: C (C E G), G (G B D), A minor (A C E), F (F A C). Play them on the electric piano, and put only the first note of each, two octaves lower, on the bass."),
    ],
  },
  {
    title: "Drums", intro: "A drum clip opens as steps. Each row is a drum, each cell a moment.",
    parts: [
      picture("steps"),
      list("Click to add a hit, click it again to remove it, drag along the row for several.", "Drag a hit **up or down** to make it louder or quieter.", "Right-click a row to fill every 2, 4 or 8 steps at once: hi-hats in two clicks.", "Only the rows with a drum are there. **Notes** shows the same hits in the piano roll, for ones that are off the grid."),
      p("**Kits**: press {key:toggleEffects} and choose Standard, Boom, Dance or Lo-Fi under **Kit**. The beat stays, only the sounds change. Drop your own sound on a pad to use it instead."),
      table(["Style", "Kick", "Snare or clap", "Hi-hat", "BPM"], ["Pop, rock", "1, 9, 11", "5, 13", "every 2", "100–120"], ["House", "1, 5, 9, 13", "5, 13", "3, 7, 11, 15", "120–126"], ["Hip-hop", "1, 8, 11", "5, 13", "every 2, with swing", "80–95"], ["Trap", "1, 7, 11", "9", "every step, some in 1/32", "130–150"]),
      tip("Have a drum loop? Right-click it → **Slice to Drum Pads** puts each hit on a pad. Beatbox into the microphone, and **Beat to Drum Track** writes what you did as kick, snare and hi-hat."),
    ],
  },
  {
    title: "The synth: making sounds", intro: "The Synth makes its sound from simple waves, a filter that takes some of it away, and envelopes that shape each note. Choose a Synth track and press {key:toggleEffects}: it is the first card.",
    parts: [
      picture("synth"),
      h("1. The wave: the raw sound"), graph("waves"),
      p("Two saws a little out of tune with each other (**Voices** and **Detune**) make the wide sound of trance and pop. A sine an octave below makes a bass heavier."),
      onNewPage(h("2. The filter: how bright")), graph("filter", "Resonance lifts the edge, for a sharper, more nasal sound."),
      h("3. The envelope: the shape of a note"), graph("adsr"), graph("shapes"),
      table(["Sound", "Wave", "Filter", "Envelope"], ["Deep bass", "sine or triangle", "low, about 300 Hz", "fast attack, full sustain, short release"], ["Pluck", "saw", "about 800 Hz, Envelope up", "fast attack, short decay, no sustain"], ["Warm pad", "two saws, detuned", "about 1.5 kHz", "attack 0.5 s, release 1 s, Reverb on"], ["Lead", "square, Mono", "open", "fast attack, a little Glide, Delay on"]),
      tip("Start from a finished sound: {key:toggleBrowser} → Instruments. Change one knob at a time, and listen to what it does."),
    ],
  },
  {
    title: "Finding sounds", intro: "The browser has your files, Label's instruments and the effects, in one list beside the song.",
    parts: [picture("browser"), list("Choose an audio file to hear it. **↑** and **↓** go through the list.", "Drag it to where it should go, or press [[Enter]] to add it at the playhead.", "An instrument makes a new track. An effect goes to the current track."),
      tip("**Add Folder…** at the bottom keeps a folder of your sounds in the list, for every song.")],
  },
  {
    title: "Recording and takes", intro: "You don't need one perfect try. Record several, and keep the best part of each.",
    parts: [
      steps("Record a voice or a guitar", "Wear headphones, so the microphone doesn't hear the song.", "Choose your microphone in **Settings… → Input**.", "Add an audio track and click its round arm button. Speak: its meter should move, and never reach the top.", "Press {key:record} to start, and {key:togglePlay} to stop."),
      steps("Several tries in a row", "Drag a range along the ruler's top edge, around the part (at least 2 seconds).", "Check that Loop is on ({key:toggleLoop}), then record. Each time round is a new take.", "Stop. Double-click the clip to open its takes."),
      picture("takes"), graph("takes"),
      list("**You don't have to loop.** Recording again over an old recording makes takes too.", "**Hear two takes together**: right-click a take → **Copy to a New Track**. That is how doubled vocals and stacked guitars are made.", "**Punch** replaces only the range: set it around one bad word, turn Punch on, and record from a bar before."),
      h("Playing notes in"),
      p("{key:musicalTyping} turns the computer's keys into a piano: A to L are the white keys, W to P the black ones. {key:record} records them. Played something good without recording? {key:captureMidi} turns what you just played into a clip. A pause of five seconds starts a new idea, so it gives you the last one only."),
    ],
  },
  {
    title: "Making it sing", intro: "A vocal track sings the notes you write, with a voice you bring: a UTAU voicebank or a DiffSinger voice. Label comes with none.",
    parts: [
      steps("From an empty track to a voice", "**+ Track → Vocal Track**, then click **Choose voice…** on its header and pick the voice's folder. Or drop its ZIP on the track.", "Double-click the lane for a clip, and double-click the clip.", "Click in a few notes. Double-click the first one, type a syllable, and press [[Tab]] for the next.", "Press {key:togglePlay}. A striped part is still being prepared; red stripes mean the voice couldn't sing it, and the track says why."),
      picture("vocal"),
      list("**One syllable per note.** Japanese can be kana or romaji: さくら or sa ku ra.", "**+** holds the syllable before over another note.", "**Lyrics…** spreads a pasted line over the notes.", "English needs an English voice, and **English** as the language in the Track panel. One word per note, and **+** for its other syllables."),
      onNewPage(h("From robot to singer")),
      graph("pitch", "The blocks are what you write. The line is what the voice sings."),
      table(["Control", "What you hear", "Try it on"],
        ["Pitch pen ({key:toolPitch})", "The slide between notes and the swing on a note, as you draw them", "a scoop up into the first note of a line"],
        ["Vibrato", "The pitch swings a little, about five times a second", "long last notes, starting late (Vibrato delay)"],
        ["Volume", "Louder and softer", "a rise into the chorus, a fade on the last word"],
        ["Tension", "Soft and relaxed, or pressed and strong", "up in the chorus, down in the verse"],
        ["Breath", "Clean, or airy", "up for quiet, close lines"],
        ["Gender", "Younger or deeper", "a little down on a harmony, so it sounds like someone else"]),
      example("Backing vocals in a minute", "Right-click the vocal track → **Add Harmony…** and tick a third above and a double. Each is a track of its own. In the mixer, put one to the left and one to the right, and turn them down until you only miss them when they're muted."),
    ],
  },
  {
    title: "The mixer", intro: "Every track has a strip. The sound comes in at the top, passes the effects, and leaves through the fader.",
    parts: [
      picture("mixer"), graph("route"),
      onNewPage(steps("A simple mix, in this order", "Pull every fader down.", "Kick and snare first: loud, but with the master well below the top.", "Bass next, until you feel it more than you hear it.", "Then the voice: every word should be clear.", "Everything else fits around those. If it hides the voice, turn it down.", "Listen quietly. What disappears first is too quiet, what stands out is too loud.")),
      graph("pan", "Keep the low and important sounds in the middle, and the others to the sides."),
      list("**dB**: 0 is the fader's normal place, −6 is about half the signal, +3 is clearly louder.", "**Red at the top** means too loud: the sound will crackle in the file. Turn the tracks down, not the master up.", "**A bus** plays several tracks together: send all the drums to one, and one fader and one compressor act on the kit."),
    ],
  },
  {
    title: "Effects, and what they do to the sound", intro: "Add one with + Effect on a strip, or press {key:toggleEffects} for the track's effects side by side. Each has presets: start there.",
    parts: [
      h("EQ: turn parts of the sound up or down"), graph("frequencies", "Every sound is a mix of low and high. Two sounds in the same place hide each other."), graph("eqMoves"), picture("eq", "The same moves in Label's EQ. Drag a point; scroll over it to make it wider or narrower; double-click for 0 dB."),
      tip("Cut before you boost. If two sounds fight, turn one down where the other is important."),
      onNewPage(h("Compressor: make loud and quiet closer")), graph("compressor"), graph("attackRelease"), picture("compressor", "Label's Compressor. The bar shows how far it turns the sound down while the song plays."),
      table(["On", "Threshold", "Ratio", "Attack", "Release"], ["Voice", "until it shows 3 to 6 dB", "3 : 1", "10 ms", "100 ms"], ["Bass", "until it shows 4 to 8 dB", "4 : 1", "20 ms", "120 ms"], ["Drum bus", "until it shows 2 to 4 dB", "4 : 1", "30 ms", "80 ms"]),
      example("The bass makes room for the kick", "Put a Compressor on the bass and choose the drums under **Key**. Now the drums push the bass down on each hit. This is called sidechain; with a pad instead of the bass, it is the pumping sound of dance music."),
      h("Delay and Reverb: put it in a place"), graph("space"),
      p("Put one reverb on a bus and **send** tracks to it: they sound as if they are in the same room. A little on the voice, more on strings, none on bass and kick."),
      h("The others"),
      table(["Effect", "What it does", "Good for"], ["Limiter", "Nothing gets louder than its Ceiling", "the end of the master"], ["Saturation", "Adds warmth and grit, rounds off peaks", "bass, drums, a thin voice"], ["Chorus", "Thickens, as if several played", "electric piano, clean guitar"], ["Phaser", "A slow sweep through the sound", "pads, funk guitar"],
        ["Gate", "Silence when it's quiet", "room noise between words"], ["De-esser", "Turns down sharp “s” sounds", "recorded and synthetic voices"], ["Filter", "Takes away the highs or the lows", "a build-up before the chorus"], ["Pitch Shift", "Higher or lower, same speed", "special voices"]),
      tip("Use the dot on an effect to switch it off and on. If you can't hear that it helps, take it away."),
    ],
  },
  {
    title: "Automation: controls that move by themselves", intro: "Almost any knob or fader can follow a line you draw over the song.",
    parts: [
      graph("automation"), picture("automation", "A volume lane under its track."),
      steps("Draw one", "Press {key:toggleAutomation} to show the lanes, and choose Volume, Pan or an effect's knob in the lane's list.", "Click the line to add a point. Drag points up and down.", "[[Shift]]-drag the line between two points to bend it. [[Delete]] removes the point you chose."),
      example("Three to try", "Fade the last 4 bars out with Volume. Open a Filter's Cutoff over the 4 bars before the chorus. Turn up the reverb send on the last word of a line only."),
    ],
  },
  {
    title: "Finishing: loudness and export", intro: "The last step makes a file that anyone can play.",
    parts: [
      picture("export"),
      steps("Export the song", "Check the End flag: leave a little room for the last echo.", "Put a Limiter last on the master, with its Ceiling at −1 dB.", "Press {key:exportSong}, choose a format, and export."),
      table(["Format", "Choose it for"], ["MP3", "sending to friends"], ["WAV, 24-bit", "a music distributor, or mastering"], ["FLAC", "the same quality as WAV, smaller"], ["Stems", "a file per track, for someone else to mix"]),
      p("**Loudness** is measured in LUFS. Streaming services play everything at about the same level, near −14 LUFS, so a song pushed much louder is only turned down again. **Measure Loudness** in the export window says where yours is."),
    ],
  },
  {
    title: "When something isn't right", intro: "",
    parts: [
      table(["What happens", "Look here"],
        ["I hear nothing", "Is another track on S (solo)? Is this one on M? Is the output in **Settings…** your headphones? Does the master's meter move?"],
        ["One track is silent", "Does it have a clip under the playhead? Is its fader up? On a vocal track, is a voice chosen?"],
        ["The sound crackles", "Click the percentage in the status bar: it lists what uses the most. Freeze that track, or choose a larger buffer size."],
        ["Notes come late when I play", "Choose a smaller buffer size. Bluetooth headphones are always late: use a cable."],
        ["A key does something else", "An editor is open: while it is, the keys act on notes. The status bar says what they do now. [[Esc]] closes it."],
        ["A voice doesn't sing a word", "The track says **1 lyric missing**: click it, and try another spelling."],
        ["Label closed by itself", "Start it again and choose **Restore**. Then **Help → Report a Problem…**"],
        ["I don't know what a panel is for", "Click the **?** in its corner."]),
    ],
  },
];

/** Words used in the booklet and by other people making music. */
export const glossary = [
  ["Arrangement", "Which parts play when, from the start of the song to the end."], ["Audio", "Recorded sound, as opposed to notes."], ["Bar", "A group of beats, usually four."], ["Buffer size", "How much sound Label prepares at once. Small: quick. Large: safe."],
  ["Bus", "A strip that other tracks play into."], ["Chord", "Three or more notes together."], ["Clipping", "Louder than the file can hold: it crackles."], ["dB", "Decibel, for how loud. 0 is the top on a meter; the rest are minus."],
  ["Dry, wet", "Without the effect; only the effect."], ["Freeze", "Label plays a recording of the track, so its effects use no power."], ["Hz, kHz", "How low or high. 1 kHz is 1000 Hz."], ["Latency", "The time from a key press to its sound."],
  ["MIDI", "Notes as information: which, when, how hard."], ["Octave", "The same note, 12 keys higher or lower."], ["Plugin", "An instrument or effect from another maker (VST3 or CLAP)."], ["Semitone", "The step from one key to the next, black ones too."],
  ["Send", "A copy of a track's sound to a bus."], ["Stem", "One track or group as a file of its own."], ["Transient", "The sharp start of a sound, like a drum's hit."], ["Voicebank", "The recorded sounds a UTAU voice sings with."],
];
