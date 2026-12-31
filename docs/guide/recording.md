# Recording and takes

How to record audio and MIDI, try a part several times, and build the best version from your takes.

## Record audio

1. Pick the input tracks record from in **Settings… → Input**. With an audio interface on
   ASIO, all its inputs open; each audio track then picks one (or a stereo pair) under its name.
2. Click the round arm button on an audio track. Arming is never saved, so a song never opens
   ready to record over something.
3. Press **Record** in the transport bar, or **R**. Press **R** or **Space** again to stop.

Recordings go into the song's `audio/` folder, so the song stays in one place.

If saving the song fails, the message says why: the disk is full, or Label may not be allowed to write
in that folder. On Windows that can be Controlled folder access in Windows Security: choose another
folder, or allow Label there.

- **Monitoring**: the button beside an audio track's input lets you hear the input while the track
  is armed. It's on by default; turn it off if you listen through your interface.
- **Count-in**, in the transport bar, plays a bar of clicks before recording starts. **K** turns the
  metronome on or off.
- **Room on the disk**: with less than a minute of room for the armed inputs, recording doesn't start.
  With less than 30 minutes, a message says about how many minutes there are. If the disk fills up
  during a take, Label stops it and keeps what was recorded until then.
- **Headphones that come and go**: if the device chosen in **Settings… → Output** is unplugged, a message
  says what Label plays through instead. When it is plugged in again, Label goes back to it and says so;
  during a recording it waits until the take ends. With **Windows default** (or your system's default)
  chosen, Label follows the system as before. Interfaces on ASIO aren't covered.

## When the sound is late

The **Delay** in the status bar is how long the sound takes from Label to your ears. Your speakers or
interface report it, but Bluetooth headphones add much more (often a fifth to half a second) that the
system doesn't know of: the figure then has a **+**, and the playhead runs ahead of what you hear.

1. Click the delay, then **Calibrate**. The song stops; a click plays, and a box flashes.
2. Move the slider until the flash and the click come together.
3. Press **Use This Delay**. The playhead now waits for the sound, and when you stop it stays at what
   you heard last. Label remembers the delay for that output; **Forget** takes it away again.

This moves the picture, not the sound: notes you play live are still heard that late, and the meters
move ahead of the sound. To play or record, use speakers or wired headphones.

## Record MIDI

The selected instrument or vocal track plays your MIDI keyboard, or the computer's keys with musical
typing (**Ctrl+K**), and **R** records what you play into a MIDI clip on it, without arming it.
Arm more tracks to play and record them together. On a vocal track you hear a soft tone for the
notes as you play; the voice then sings the recorded notes on its default lyric until you add the
words.

- **Capture MIDI** (**Shift+R**): played something good without recording? It turns the notes, pedal and wheels you just
  played into a MIDI clip. With the song stopped, that is what you played since your last pause of five
  seconds, placed at the playhead: play it again until it's right, then press **Shift+R**.
- In **Settings… → MIDI**:
  - **Keyboards**: every keyboard that's ticked plays the selected (or armed) tracks. Plugged one in
    and it isn't listed? Press **Look again**.
  - On Windows, one program at a time can use a keyboard. If another one has it (a browser, another
    music program), it shows **In use by another program** and stays ticked: Label tells you, plays
    it once that program lets go of it, and says when it's ready. A keyboard that an earlier version
    of Label switched off for this reason stays off until you tick it again here.
  - **Key touch**: if your keyboard sounds too quiet or too loud, make its keys **Lighter** or
    **Heavier**, or play every note at one velocity with **Always the same**.
  - **Over a clip**: recording over a MIDI clip merges the new notes in (the default), or replaces
    what was there. Capture MIDI does the same.
  - **Quantize** moves the start of each note you record or capture to the nearest grid step as it
    comes in (off by default).
  - **Selected track: Plays MIDI without arming** can be turned off, so that only armed tracks play
    your keyboard.

## Loop and punch

Make a range by dragging along the ruler's top strip; loop and punch work on it.

- **Loop** (**L**) on while you record: each pass is a take.
- **Punch** on: recording happens only inside the range. With looping on too,
  the range is recorded pass by pass instead.

Loop recording needs a range of at least 2 seconds. With a shorter range, recording doesn't start
and a message asks you to make the range longer or turn looping off.

## Audio takes and comping

A take folder appears on an audio track when takes pile up: loop recording (one take per pass),
punching in over a clip, or recording over audio already on the track. A clip that a new take
overlaps becomes one of the folder's takes, so nothing recorded earlier is lost.

Double-click a take folder to open the Takes editor: the comp (what plays) on top, the takes below,
newest first.

- Drag across a take to use it there, or click a take to use it for that phrase.
- Drag a join in the comp to move it; the joins between takes crossfade.
- Click a take's name to use all of it.
- **Copy to a New Track** (the button beside a take's name, or right-click the take) puts the whole take on a
  copy of the track, with the same effects and mix, so takes play together: a doubled vocal, say. The
  folder keeps its take.
- Delete a take from the folder with its delete button; its recording stays in the song's `audio/`
  folder.
- **Flatten** turns the comp into ordinary clips and drops the other takes (their recordings stay
  in the `audio/` folder).

## MIDI takes

With **Each pass is a take** on (**Settings… → MIDI → Loop recording**, on by default),
recording MIDI with looping on keeps every pass as a take of one clip. What was there before is the
first take. The clip's **Take** badge (for example "Take 2/3") picks the take that plays, and has
**Delete Take** (for example "Delete Take 2") and **Keep Only This Take**. With the setting off, each pass is merged into the last
or replaces it, as **Over a clip** says.

## If Label closes mid-recording

Label keeps a recovery copy of unsaved work as you go. If it closes before you saved, the next
start asks **Restore unsaved work?**: **Restore** brings back your changes up to the time it shows,
and an audio take that was being recorded is repaired and put back on its track. **Discard** starts
without them; for a song that was never saved, Discard also deletes its recordings. Closing Label
without choosing keeps the copy until you choose one of the two.

Closing Label, or opening another song, while you record asks first, also in a song with nothing
else unsaved: **Save** ends the recording and keeps the take. For a song that was never saved, the question
says how many recordings **Don't Save** deletes with it: they are nowhere else.
