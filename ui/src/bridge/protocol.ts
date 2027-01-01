// The message contract between the UI and the native engine.
// C++ side: engine/bridge/Bridge.cpp and engine/daw/Session.cpp. Change both together.
// The Label Vocal plugin's window (ui/src/plugin) uses the same contract with
// engine/plugin/PluginBridge.cpp: the Vocal Editor's commands, plus the "plugin." ones.

import type { ExportOptions } from "../settings/exportOptions";

type Id = string;

/** Continuous controls: "start" begins one undo step, "update"s join it, "end" closes it. */
export type HarmonyPart = "thirdAbove" | "thirdBelow" | "fifthAbove" | "sixthBelow" | "octaveAbove" | "octaveBelow" | "double";

export type Gesture = "start" | "update" | "end";

/** Commands the UI sends. Each one gets exactly one reply. */
export type Command =
  | { type: "app.info" }
  /** What a problem report adds (engine/bridge/ProblemReport.h): the computer, its sound, the last crash. */
  | { type: "app.problemDetails" }
  // Audio device settings. Changes apply immediately and persist.
  | { type: "audio.options" }
  /** input: the device to record from ("" closes it; opening one may ask for microphone access). */
  /** outputPair: the pair of outputs the master plays through (0 = 1-2, 1 = 3-4, ...).
      outputGuard: turn the sound off when it is dangerously loud (engine/dsp/OutputGuard.h). */
  | { type: "audio.set"; driver?: string; followSystem?: boolean; device?: string; input?: string; sampleRate?: number; bufferSize?: number; outputPair?: number; rawOutput?: boolean; outputGuard?: boolean }
  /** The sound again, after the guard turned it off. */
  | { type: "audio.turnOn" }
  /** Opens the driver's own settings window (ASIO drivers have one). */
  | { type: "audio.showPanel" }
  /** Sent once the first render is committed; the window then reveals the WebView. */
  | { type: "ui.ready" }
  /** The user answered the "save before quitting?" question. */
  | { type: "app.quit"; save: boolean }
  // Project. Commands without a path open a native file dialog.
  | { type: "project.state" }
  /** Send the whole song again as a "project.state" event (the window missed a patch). */
  | { type: "project.resend" }
  /** template: start from a template (template.list's id) instead of an empty song. */
  | { type: "project.new"; discardChanges?: boolean; template?: string }
  /** Song templates: the built-in ones, then the user's own (saved with template.save). */
  | { type: "template.list" }
  /** Keyboard shortcuts: the user's changes to the default keys (keys/keymap.ts), kept in Label's
      settings; { commandId: ["Ctrl+K", ...] }. keys.set replaces them all. */
  | { type: "keys.get" }
  | { type: "keys.set"; bindings?: Record<string, string[]>; /** Whether a short message says what a key did. */ messages?: boolean }
  /** Saves the song as it is now, audio included, as the user's template `name`. A name in use
      fails with code "exists" unless overwrite is set. The song itself is unchanged. */
  | { type: "template.save"; name: string; overwrite?: boolean }
  /** Deletes one of the user's templates (built-in ones can't be). */
  | { type: "template.delete"; id: string }
  /** A song's folder, or a ZIP with one (unpacked beside it first). Without `path` the user picks the
   *  folder, or with `zip` the ZIP. */
  | { type: "project.open"; path?: string; zip?: boolean; discardChanges?: boolean }
  /** The song as earlier saves left it (engine/daw/SongVersions), and opening one of those: as unsaved
      work, so the saved song stays as it is until the next save. */
  | { type: "project.versions" }
  /** Plays an earlier version without opening it, or with id "now" the song as it is: 20 seconds from `from`
      (seconds into the song), all at the same loudness. Asked for while another plays, it goes on from the same
      place. "browser.previewEnded" says when it is over, with path "version:<id>". A later one asked for first
      leaves this without a reply. */
  | { type: "project.hearVersion"; id: string; from: number }
  /** Stops it, and lets go of what was rendered. */
  | { type: "project.stopVersions" }
  /** Audio in the song's folder that nothing plays any more; and moving it to the computer's bin, with
   *  `versions` also what only earlier versions use, and those versions. */
  | { type: "project.unusedAudio" }
  | { type: "project.removeUnusedAudio"; versions?: boolean }
  /** How many recordings the song plays (one being made included): Don't Save deletes those of a song
   *  that was never saved. */
  | { type: "project.recordings" }
  | { type: "project.openVersion"; id: string; discardChanges?: boolean }
  /** The songs last opened or saved, newest first (they may have been moved since). */
  | { type: "project.recent" }
  /** `endRecording`: a take being recorded ends first and is saved too (the song is about to go). */
  | { type: "project.save"; endRecording?: boolean }
  | { type: "project.saveAs"; path?: string }
  /** Saves the song as the next numbered version beside this one ("Song 2") and goes on in it. */
  | { type: "project.saveVersion" }
  | { type: "project.import"; paths?: string[]; trackId?: Id; start?: number }
  | { type: "project.recover"; restore: boolean }
  /** Renders the song to a file (asks where unless path is given); replies when finished. */
  /** what: the song (default), the ruler range, or stems (a file per track and bus that makes
      sound, into a new "<song> Stems" folder, or into path). loudness: normalise to this many LUFS,
      the gain held back so the true peak stays at or under truePeak (dBTP, default -1); not for
      stems, which keep the mix's levels so they add up to the song. */
  /** format "mp3": bitDepth is ignored; mp3Kbps is the constant bit rate (128-320, default 320),
      and sampleRate must be 44100 or 48000. */
  | { type: "project.export"; format: "wav" | "flac" | "mp3"; bitDepth: number; sampleRate: number; path?: string;
      mp3Kbps?: number;
      /** One channel: left and right mixed together. */
      mono?: boolean;
      /** Seconds after the last clip (3 if absent), for a song without an end marker; not for a range. */
      tail?: number;
      /** Kept with the app for next time (project.exportTags gives it back as `last`). */
      remember?: ExportOptions;
      /** stems: a file per track and bus; folderStems: a file per folder (its tracks together),
          per track outside folders, and per bus; sections: a file per section (marker to marker). */
      what?: "song" | "range" | "sections" | "stems" | "folderStems";
      /** Stems of these tracks and buses only. */
      trackIds?: Id[];
      /** In the files, for players to show. A section's or stem's own name follows the title. */
      tags?: { title: string; artist: string; album: string }; loudness?: number; truePeak?: number;
      /** Only measures how loud the song or range comes out as mixed (files, without a path): nothing
          is written, and the format, bit depth and loudness don't count. */
      measure?: boolean }
  /** Renders the song (or each track and bus) and answers with what it measures, keeping no file: the
      assistant's measure_sound (mix, tracks), and "What's Causing This?" (causes). from and to in seconds. */
  | { type: "project.measure"; what: "mix" | "tracks" | "causes"; trackIds?: Id[]; from?: number; to?: number }
  | { type: "project.cancelExport" }
  /** What the Export window fills in: the song's name, and the last export's artist and options. */
  | { type: "project.exportTags" }
  /** Shows a file in Explorer. */
  | { type: "app.reveal"; path: string }
  /** About's links: only pages of the project's own site open (engine/bridge/Links.h). */
  | { type: "app.openLink"; url: string }
  /** Saves text (a song's credits) to a file the user picks; `path` skips the dialog (tests). */
  | { type: "app.saveText"; text: string; name: string; path?: string }
  /** A voice's readme, terms, licence and credits files, and its vocoder's (brief: names only). */
  | { type: "voice.terms"; path: string; brief?: boolean }
  /** A voice's own picture, as a data: URL. */
  | { type: "voice.picture"; path: string }
  /** The user has read this version of a voice's terms (kept in Label's settings). */
  | { type: "voice.markTermsRead"; path: string }
  /** Credits for every voice the song sings with. */
  | { type: "project.credits" }
  /** The song's notes (instrument and vocal tracks, lyrics, tempo map) as a MIDI file; `path`
      skips the save dialog (tests). */
  | { type: "project.exportMidi"; path?: string }
  /** The song as a DAWproject file for other DAWs; `path` skips the save dialog (tests). */
  | { type: "project.exportDawProject"; path?: string }
  /** The song's folder in one ZIP, to send to somebody. */
  | { type: "project.exportZip"; path?: string }
  /** A note on Label's MIDI input (musical typing): velocity 0..1, 0 lets go. Armed instrument
      tracks play it and record it, as from a MIDI keyboard. */
  | { type: "midi.note"; note: number; velocity: number }
  | { type: "midi.releaseAll" }
  /** A controller change on the MIDI input (musical typing's Tab: the sustain pedal, 64). */
  | { type: "midi.controller"; controller: number; value: number }
  /** MIDI panic: every held key and pedal let go, every track's instrument told to stop every note. */
  | { type: "midi.panic" }
  /** The MIDI keyboards connected now (rescan: look for new ones; the list updates a moment later). */
  | { type: "midi.devices"; rescan?: boolean }
  /** Turns a MIDI keyboard (an id from midi.devices' keyboards) on or off; kept for next time. */
  | { type: "midi.setDeviceEnabled"; id: string; enabled: boolean }
  /** The track the user is on (null: none). With followSelection on, an instrument track plays
      the MIDI inputs and records while it's current, without being armed. */
  | { type: "midi.setCurrentTrack"; id: Id | null }
  | { type: "midi.settings" }
  | { type: "editing.settings" }
  | ({ type: "editing.set" } & Partial<Omit<EditingSettings, "sungBytes">>)
  /** Capture MIDI: the latest take played on the MIDI inputs (recording or not) as a MIDI clip on
      each track that plays MIDI. Fails with code "nothingPlayed" or "noTrack". */
  | { type: "midi.capture" }
  /** Key-to-sound latency through the track that plays MIDI now: plays 5 short notes on the MIDI
      input and times each to the master output (engineMs: the middle one; worstMs), plus the
      device's output latency as it reports it (outputMs). Needs the song stopped. */
  | { type: "midi.measureLatency" }
  /** followSelection: the current instrument track plays MIDI (on by default, as in Logic).
      recording: recording over a MIDI clip merges the new notes into it (the default) or replaces
      the recorded stretch. loopTakes: loop-recording MIDI keeps each pass as a take of one clip
      (on by default); off, passes merge or replace as `recording` says. touch: how a keyboard's keys
      answer; `fixedVelocity` (1..127) is every note's with "fixed". */
  | { type: "midi.set"; followSelection?: boolean; recording?: MidiRecordingMode; loopTakes?: boolean; quantise?: MidiGrid; touch?: MidiTouch; fixedVelocity?: number }
  // Transport (times in seconds)
  | { type: "transport.play" }
  | { type: "transport.stop" }
  /** Starts the live integrated loudness and true peak again (they also restart when playback
      starts from the top). */
  | { type: "loudness.reset" }
  /** How hard the audio works since the last reset (mixing step 9; tools/perf). With reset: the
      figures up to it, then they start again. */
  | { type: "audio.stats"; reset?: boolean }
  /** What each instrument and effect that is on costs now. */
  | { type: "audio.plugins" }
  /** The song's audio files that aren't there (daw/MissingFiles). */
  | { type: "project.missingFiles" }
  /** Looks for them by name in a folder and those in it (asks for one without `folder`), and copies
      what it finds back into the song. Replies how many, and those still missing. */
  | { type: "project.findMissingFiles"; folder?: string }
  /** One of them, by its path, from a file the user points to (asked for without `file`). */
  | { type: "project.replaceMissingFile"; path: string; file?: string }
  /** heard: where the song is for the ear, when an output with a measured delay puts it behind the
      engine: stopping leaves the playhead there. */
  | { type: "transport.toggle"; heard?: number }
  /** The delay measured for the open output (null: forget it), kept with the app's settings. */
  | { type: "audio.setDelay"; ms: number | null }
  /** The calibration click, on or off ("audio.delayClicked" says when each one left). */
  | { type: "audio.delayClick"; on: boolean }
  | { type: "transport.seek"; time: number }
  /** The tempo at a change of the tempo map ("index" 0, the default, is the song's first tempo). */
  | { type: "tempo.set"; bpm: number; index?: number }
  /** A tempo change at a beat (after the start); without bpm, at the tempo already playing there.
      Clips and automation after it keep their beats. Replies { tempos }. */
  | { type: "tempo.add"; beat: number; bpm?: number }
  | { type: "tempo.move"; index: number; beat: number }
  | { type: "tempo.remove"; index: number }
  /** Makes a change glide to the next one's tempo (ramp), or hold its own until it. */
  | { type: "tempo.ramp"; index: number; ramp: boolean }
  /** Beats per bar (1..16) and the beat's note value (2, 4, 8 or 16). */
  /** The song's own time signature (index 0, the default; the denominator changes the beat for
      the whole song), or a change's top number (index > 0; its denominator must be the song's). */
  | { type: "timeSignature.set"; numerator: number; denominator?: number; index?: number }
  /** A time-signature change at a bar (2 or later): its bars have `numerator` beats. Later
      changes keep their bars; nothing moves in time. Each is one undo step. */
  | { type: "timeSignature.add"; bar: number; numerator?: number }
  | { type: "timeSignature.move"; index: number; bar: number }
  | { type: "timeSignature.remove"; index: number }
  /** Song markers (arranging step 3), at beats. A missing name becomes "Marker N"; colour is one
      of MarkerColour ("" = the default). Each is one undo step; a refused one changes nothing. */
  | { type: "marker.add"; beat: number; name?: string; colour?: MarkerColour }
  | { type: "marker.set"; id: string; name?: string; colour?: MarkerColour }
  | { type: "marker.move"; id: string; beat: number }
  | { type: "marker.remove"; id: string }
  /** Sections (arranging step 3b): from marker `id` to the next one (the last: to the end of the
      content). Duplicated right after itself, deleted (what follows moves up), or moved before
      marker `before` ("" or absent: to the end). Every track's clips, automation, tempo, time
      signatures and markers in it go along; one undo step. */
  | { type: "section.duplicate"; id: string }
  | { type: "section.delete"; id: string }
  | { type: "section.move"; id: string; before?: string }
  /** Track order and colour (arranging step 4): moved in front of track `before` ("" = to the end;
      the mixer and the saved song follow), or coloured "#rrggbb". One undo step each. */
  | { type: "track.move"; id: Id; before: Id | ""; into?: Id }
  | { type: "track.setColour"; id: Id; colour: string }
  /** Looping on: playback goes back to the start at the song's end. Off: it stops there. */
  | { type: "transport.setLoop"; on: boolean }
  /** The click on every beat while playing (not exported). */
  | { type: "metronome.set"; on: boolean }
  /** Starts recording into every armed track, or stops (keeping the takes) if recording. */
  | { type: "transport.record" }
  /** A bar of clicks before recording starts. */
  | { type: "transport.setCountIn"; on: boolean }
  /** Ripple editing (arranging step 5): moving, trimming the end of, deleting or cutting a clip
      moves what follows it on its track, and a paste or duplicate goes in as an insert (in the
      same undo step). Saved with the song. */
  | { type: "edit.setRipple"; on: boolean }
  /** The range on the ruler (seconds): looping plays it, recording with looping on records a take
      per pass through it, punch records only inside it. Without start/end it is removed. */
  | { type: "transport.setRange"; start?: number; end?: number }
  /** Punch in/out: recording only inside the range. */
  | { type: "transport.setPunch"; on: boolean }
  /** The end marker, in seconds; null makes it automatic again (4 s after the last clip).
      A drag sends a gesture (one undo step). */
  | { type: "song.setEnd"; time: number | null; gesture?: Gesture }
  /** The song's key (what the pitch view tunes to): a root (0 = C … 11 = B) and a scale;
      scale "Chromatic" for none. One undo step (daw/SongKey). */
  | { type: "song.setKey"; root?: number; scale: string }
  /** The user's own text about the song, saved with it. Sent while they type: one undo step from "start". */
  | { type: "song.setNotes"; text: string; gesture?: Gesture }
  // Tracks
  /** kind "instrument" creates the track with a built-in sound (preset id from app.info) or a
      plugin; kind "bus" creates a bus (effects only, fed by sends), optionally with a built-in effect. */
  | { type: "track.add"; kind?: "audio" | "instrument" | "vocal" | "bus"; preset?: string; plugin?: string; effect?: string }
  /** A folder (arranging step 4b): at the end, or holding `tracks` where the first of them was. */
  | { type: "track.add"; kind: "folder"; tracks?: Id[] }
  /** Adds a copy of the user's track template `template` at the end (its sounds, effects, mix). */
  | { type: "track.add"; template: string }
  /** Track templates: one track's setup without its clips, automation, sends or inputs, kept in
      Label's Templates/Tracks folder. A name in use fails with code "exists" unless overwrite. */
  | { type: "trackTemplate.list" }
  | { type: "trackTemplate.save"; id: Id; name: string; overwrite?: boolean }
  | { type: "trackTemplate.delete"; name: string }
  /** A folder's tracks move out to where it was, and the folder goes (one undo step). */
  | { type: "folder.unpack"; id: Id }
  /** Hides or shows a folder's tracks in the arrange view (saved with the song; not an undo step). */
  | { type: "folder.setCollapsed"; id: Id; on: boolean }
  /** A VCA folder (mixing step 4): its fader moves its tracks' faders instead of summing them
      (no pan, no meter). Off: a summing folder again. Keeps its level and volume lane; one undo step. */
  | { type: "folder.setVca"; id: Id; on: boolean }
  /** A vocal track's voice: the folder at path, or (without path) one the user picks. A UTAU
      voicebank (with oto.ini) or a DiffSinger voice (with dsconfig.yaml). */
  /** `path`: a voice's folder, or a ZIP to install (into `folder`, else "Label Voices" in Documents). Without
      it the user picks a folder, or with `zip` a ZIP. */
  | { type: "vocal.setVoice"; trackId: Id; path?: string; zip?: boolean; folder?: string }
  /** The voices to offer: those chosen before on this computer (the last first), then others in the song. */
  | { type: "vocal.voices"; usable?: boolean }
  /** A vocal clip's own voice (a duet on one track): the folder at path, or (without path) one the
      user picks; trackVoice: back to the track's voice. */
  | { type: "clip.setVoice"; id: Id; path?: string; zip?: boolean; trackVoice?: boolean }
  /** The colour a DiffSinger voice with several sings in (DiffSingerVoice.colours): the track's, or one
      clip's (which then has a voice of its own, the same one). */
  | { type: "vocal.setSpeaker"; trackId: Id; speaker: string }
  | { type: "clip.setSpeaker"; id: Id; speaker: string }
  /** The folder DiffSinger voices find their vocoders in: path, or (without) one the user picks. */
  | { type: "vocal.setVocodersFolder"; path?: string }
  | { type: "vocal.vocodersFolder" }
  /** The lyrics' language: "ja", "en" (an English voice's own sounds, else the voicebank's Japanese ones), or another the voice names ("zh"). */
  | { type: "vocal.setLanguage"; trackId: Id; language: string }
  /** The track's voice's sounds, for the Vocal Editor's sound picker (the plugin ignores trackId);
      with clipId, the voice that clip sings with. */
  | { type: "vocal.sounds"; trackId: Id; clipId?: Id }
  /** Auto-pitch strength, 0 (flat) .. 1 (default) .. 2. A slider drag sends a gesture. */
  | { type: "vocal.setExpression"; trackId: Id; strength: number; gesture?: Gesture }
  /** Replaces one Vocal Editor curve of a clip (one undo step named by `action`). */
  | { type: "clip.setCurve"; id: Id; param: CurveName; points: number[]; action?: string }
  | { type: "clip.addMidi"; trackId: Id; start: number; length: number }
  /** Plays a note through the track's instrument (piano-roll feedback); not an edit.
      Vocal tracks sing it, with `lyric`, in the voice of clip `clipId` (its own or the track's). */
  | { type: "track.audition"; id: Id; pitch: number; velocity?: number; durationMs?: number; lyric?: string; clipId?: Id }
  /** Replaces all notes of a MIDI clip; one undo step named by `action`. */
  /** A typed lyric line, split into one syllable per note (kana by mora, romaji converted):
      onto the notes at `indices`, else onto every note from index `from` (default 0), in time order.
      With `create`, syllables left over become new notes after the clip's last note. */
  | { type: "clip.setLyrics"; id: Id; text: string; from?: number; indices?: number[]; create?: boolean }
  /** A Lyric sheet line onto one phrase's notes (in any of the track's clips), in time order: one
      syllable each; notes left over hold the last one ("+"); syllables left over split the last
      note. One undo step. */
  | { type: "track.setLyricLine"; trackId: Id; notes: { clipId: Id; index: number }[]; text: string }
  /** With length (seconds), the clip is resized in the same undo step (notes drawn past its end). */
  | { type: "clip.setNotes"; id: Id; notes: Note[]; action?: string; length?: number }
  /** Replaces one controller lane of a MIDI clip ("cc0".."cc127" or "pitchBend"): flat
      [beat, value, ...], beats as for notes, values in MIDI units (CC 0..127, pitch bend
      -8192..8191; each holds until the next). One undo step named by `action`. */
  | { type: "clip.setControllers"; id: Id; lane: string; points: number[]; action?: string }
  /** MIDI takes (a loop recording's passes; clip.takes): play take `take` (0-based, oldest first),
      delete one (the take before it plays if it was playing; the last take can't go), or keep
      only the playing one. One undo step each. */
  | { type: "clip.selectTake"; id: Id; take: number }
  | { type: "clip.deleteTake"; id: Id; take: number }
  | { type: "clip.keepTake"; id: Id }
  | { type: "track.delete"; id: Id }
  | { type: "track.rename"; id: Id; name: string }
  /** Another sound for an instrument track (a built-in preset or a plugin); its clips and effects stay. */
  | { type: "track.setInstrument"; id: Id; preset?: string; plugin?: string }
  /** A copy right below it: clips, takes, sounds, mix, sends and automation. One undo step. */
  | { type: "track.duplicate"; id: Id }
  /** Backing parts of a vocal track, each a copy below it with its notes moved in the song's key
      (guessed from the notes when it has none). One undo step (daw/Harmony). */
  | { type: "track.addHarmony"; id: Id; parts: HarmonyPart[] }
  | { type: "track.setMute"; id: Id; on: boolean }
  | { type: "track.setSolo"; id: Id; on: boolean }
  // Recording (audio tracks)
  /** Arming a track without an input opens the default microphone and gives it a free input. */
  | { type: "track.setArm"; id: Id; on: boolean }
  /** An input id from ProjectState.inputs, or "" for none. An input feeds one track at a time. */
  | { type: "track.setInput"; id: Id; input: string }
  /** Hear the input while the track is armed (on by default). */
  | { type: "track.setMonitor"; id: Id; on: boolean }
  | { type: "track.setVolume"; id: Id; db: number; gesture?: Gesture }
  /** Several selected faders dragged as one (mixing step 4): id's fader goes to db, the others in
      ids (tracks, buses, folders) move by as many dB. A drag is one undo step. While
      playing with a track writing automation, only id's fader moves. */
  | { type: "mixer.moveFaders"; ids: Id[]; id: Id; db: number; gesture?: Gesture }
  /** Bounce in place (mixing step 8): the track's sound before its fader (clips, trim, effects)
      rendered to a file in the song's audio folder and put on a new audio track below it, with
      its fader, pan, their curves and its sends; the track is muted. Replies when done with the
      new track's id. Not for buses, muted tracks or tracks without clips. One undo step. */
  | { type: "track.bounce"; id: Id }
  /** Freeze (mixing step 8): renders the track's sound before its fader (as a bounce), then plays
      it in place of its clips, instrument, input stage and effects. Replies once the render is
      done; one undo step. Unfreeze puts it back to playing live (one undo step). */
  | { type: "track.freeze"; id: Id }
  | { type: "track.unfreeze"; id: Id }
  /** Rest Now: the track plays its kept sound (TrackState.resting) as soon as that is made and the song
      is stopped, however light its plugins are. Refused with the reason if it can't. `playing`: it waits
      for the song to stop. */
  | { type: "track.rest"; id: Id }
  /** Has a resting track play live, and stay so until track.rest or the song is opened again. */
  | { type: "track.wake"; id: Id }
  /** Input trim (-24..24 dB), before the inserts; it can have a lane like the fader. */
  | { type: "track.setTrim"; id: Id; db: number; gesture?: Gesture }
  /** Phase (polarity) invert at the start of the track's chain. One undo step. */
  | { type: "track.setInvert"; id: Id; on: boolean }
  /** -1 (left) .. 1 (right). gesture: a drag sends start, updates, end (one undo step). */
  | { type: "track.setPan"; id: Id; pan: number; gesture?: Gesture }
  // Sends (post-fader) from a track to a bus
  /** To an existing bus (busId), or to a new one (newBus, optionally starting with a built-in effect). */
  | { type: "send.add"; trackId: Id; busId?: Id; newBus?: boolean; effect?: string; db?: number }
  /** The bus the track or folder plays into instead of the master ("" or none: the master again); newBus makes one. */
  | { type: "track.setOutput"; id: Id; busId?: Id | ""; newBus?: boolean }
  | { type: "send.setLevel"; id: Id; db: number; gesture?: Gesture }
  /** A send taps before the fader (true) or after it (false, the default). One undo step. */
  | { type: "send.setPre"; id: Id; on: boolean }
  | { type: "send.remove"; id: Id }
  // Effects (target: a track id or "master") and the master channel
  /** A built-in effect (effect id) or a third-party plugin (plugin id from plugins.list). */
  | { type: "plugin.add"; target: Id | "master"; effect?: string; plugin?: string }
  /** Opens a third-party plugin's own window. */
  | { type: "plugin.openEditor"; id: Id }
  /** Starts a crashed plugin again with its last settings. */
  | { type: "plugin.reload"; id: Id }
  /** The "Run inside Label" switch (faster, no crash protection), for every copy of this plugin. */
  | { type: "plugin.setInside"; id: Id; inside: boolean }
  /** The window's language (ui/src/i18n), kept with the app's settings and given to the page as it loads. */
  | { type: "ui.setLanguage"; language: "en" | "ja" }
  /** How large the window's contents are, in percent (75 to 200), kept with the app's settings. Both reply
      with it and with what is shown now: less in a window too small for it. */
  | { type: "ui.setSize"; percent: number }
  | { type: "ui.getSize" }
  /** How large the panels were dragged (state/panelSizes.ts), kept with the app's settings. */
  | { type: "ui.setPanels"; sizes: Record<string, number> }
  | { type: "ui.getPanels" }
  /** How tall the arrange view's tracks are, kept with the app ("" until the user chose). */
  | { type: "ui.setTrackHeight"; size: "small" | "medium" | "large" }
  | { type: "ui.getTrackHeight" }
  // The browser panel: files to listen to and add (instruments and effects come from app.info and plugins.list)
  /** The folders it starts from, and the panel as it was left. */
  | { type: "browser.get" }
  /** Keeps how the panel was left, with the app's settings (not the song's). */
  | { type: "browser.setState"; state: BrowserState }
  /** One folder's contents: its folders and the files Label can use. Code "missing" when it can't be opened,
      "stale" when a later listing was asked for first. */
  | { type: "browser.list"; path: string }
  /** How long audio files are, in their order: 0 when that can't be told. Fewer than asked when a later
      request, or another folder, came first. */
  | { type: "browser.lengths"; paths: string[] }
  /** Adds a folder to the places: path, or (without) one the user picks. */
  | { type: "browser.addFolder"; path?: string }
  /** Takes an added folder off the places (the folder and its files stay). */
  | { type: "browser.removeFolder"; path: string }
  /** Plays an audio file before it's in the song (its first minute), instead of any other. No reply
      comes if another preview or a stop is asked for before it starts. */
  | { type: "browser.preview"; path: string }
  | { type: "browser.stopPreview" }
  // Third-party plugins (VST3)
  | { type: "plugins.list" }
  /** Scans the system plugin folders plus the user's; replies when finished. retrySkipped:
      checks the files skipped before (crashed or hung while being checked) again. */
  | { type: "plugins.scan"; folders?: string[]; retrySkipped?: boolean }
  /** Stops a running scan (its plugins.scan still replies). */
  | { type: "plugins.cancelScan" }
  /** Takes a file off the skipped list without checking it again. */
  | { type: "plugins.unskip"; file: string }
  /** Asks for a folder to include in scans (remembered). */
  | { type: "plugins.addFolder" }
  | { type: "plugins.folders" }
  /** Removes a plugin from the list (songs using it are untouched). */
  | { type: "plugins.forget"; id: string }
  | { type: "plugin.remove"; id: Id }
  /** Moves an effect to `index` among a track's or bus's slots (as listed, without the moved one;
      kept after the instrument), or puts a copy there. One undo step. */
  | { type: "plugin.move"; id: Id; target: Id; index: number; copy?: boolean }
  | { type: "plugin.setEnabled"; id: Id; on: boolean }
  /** Sidechain (mixing step 3): the track or bus whose sound drives the effect (null: none). */
  | { type: "plugin.setKey"; id: Id; source: Id | null }
  /** Presets (mixing step 2b): an effect's settings by name, in Label's own folder. */
  | { type: "plugin.presets"; id: Id }
  | { type: "plugin.savePreset"; id: Id; name: string; overwrite?: boolean }
  | { type: "plugin.loadPreset"; id: Id; name: string; /** One that comes with Label. */ builtIn?: boolean }
  | { type: "plugin.deletePreset"; id: Id; name: string }
  /** A/B compare: the first switch makes B a copy of A, then each swaps them (one undo step each). */
  | { type: "plugin.compare"; id: Id }
  | { type: "plugin.setParam"; id: Id; param: string; value: number; gesture?: Gesture }
  /** What the EQ puts out now, by frequency; asked many times a second while its panel shows it. */
  | { type: "plugin.spectrum"; id: Id }
  /** Several parameters as one undo step: a point of the EQ's curve is a frequency and a gain. */
  | { type: "plugin.setParams"; id: Id; values: { param: string; value: number }[]; gesture?: Gesture }
  /** The sounds of the pads that have none of their own: a kit's id, "" for the standard one. */
  /** The assistant's view of any plugin's controls, a third-party one's included: those whose names have
      every word of `find`, from the `first` match on, at most `most` (40). Each text asks the plugin. */
  | { type: "plugin.params"; id: Id; find?: string; first?: number; most?: number }
  /** Sets a control to what it should read ("-12 dB", "1.2 kHz", "Low Pass"): the nearest it can get. */
  | { type: "plugin.setShown"; id: Id; param: string; shown: string }
  | { type: "plugin.setKit"; id: Id; kit: string }
  /** Changes how one of the drum sampler's pads plays (what is named; the rest stays), or its name. */
  | ({ type: "plugin.setPad"; id: Id; note: number; gesture?: Gesture } & Partial<Pick<DrumPad, "name" | "start" | "end" | "gain" | "pan" | "tune" | "decay" | "choke" | "held">>)
  /** Puts audio files (copied into the song) on a pad and those after it: paths, or (without) ones
      the user picks. One undo step. */
  | { type: "plugin.loadPads"; id: Id; note: number; paths?: string[] }
  /** The pad as the standard kit has it. */
  | { type: "plugin.resetPad"; id: Id; note: number }
  /** Changes how the sampler plays its sound (what is named; the rest stays). */
  | ({ type: "plugin.setSound"; id: Id; gesture?: Gesture } & Partial<Pick<SamplerSound, "root" | "start" | "end" | "loop" | "loopStart" | "loopEnd" | "oneShot">>)
  /** Gives the sampler an audio file (copied into the song): the first of paths, or (without) one
      the user picks. */
  | { type: "plugin.loadSound"; id: Id; paths?: string[] }
  /** Changes one of the synth's choices: a key of SynthSound, or wave1-4 and voices1-4. */
  | { type: "plugin.setSynth"; id: Id; key: string; value: number | boolean }
  | { type: "master.setVolume"; db: number; gesture?: Gesture }
  // Clips
  | { type: "clip.move"; id: Id; start: number; trackId?: Id }
  /** A group drag: every clip in one undo step. anchor: the one that goes exactly where it says; the
      others keep their distance from it in beats (it differs in seconds where the tempo changes). */
  | { type: "clip.move"; moves: ClipMove[]; anchor?: Id }
  /** slip: only the offset changes (the content slides inside the clip): named "Slip Clip". */
  | { type: "clip.trim"; id: Id; start: number; length: number; offset: number; slip?: boolean }
  /** Cuts one clip or several (on any tracks) at `time`, one undo step; those it isn't inside stay whole. */
  | ({ type: "clip.split"; time: number } & ClipTargets)
  /** Audio clips: the user's fades (seconds) and curves; what's left out stays. One undo step. */
  | { type: "clip.setFades"; id: Id; fadeIn?: number; fadeOut?: number; fadeInCurve?: FadeCurve; fadeOutCurve?: FadeCurve; action?: string }
  /** Any kind of clip, or a take folder. An empty name is refused. */
  | { type: "clip.rename"; id: Id; name: string }
  | { type: "clip.setGain"; id: Id; gainDb: number }
  /** Sets the clip's gain so its loudest sample reaches peakDb (default: the Editing setting). */
  | { type: "clip.normalize"; id: Id; peakDb?: number }
  /** Plays the clip backwards (reversed: true), forwards (false), or the other way (absent). */
  | { type: "clip.reverse"; id: Id; reversed?: boolean }
  /** Follow the song's tempo (or not); `bpm` sets the clip's own tempo and turns following on. */
  | { type: "clip.setFollowTempo"; id: Id; on?: boolean; bpm?: number }
  /** Stretch and pitch (daw/ClipStretch): `start` + `length` stretch the part of the file it plays
   *  over that range (an edge dragged with Ctrl); `speed` (0.25-4, not with followTempo); `pitch`
   *  in semitones (fractions are cents, ±24); `quality`. One undo step. */
  /** The tempo the clip's file sounds like (detected in the background; the reply waits for it). */
  | { type: "clip.detectTempo"; id: Id }
  | { type: "clip.setStretch"; id: Id; start?: number; length?: number; speed?: number; pitch?: number; quality?: StretchQuality }
  /** Warp markers, one undo step each: add one at the file's moment `add` (seconds, where it plays
   *  now), move marker `move` to `at`, remove marker `remove`, or clear them all. */
  | { type: "clip.warp"; id: Id; add?: number; move?: number; at?: number; remove?: number; clear?: boolean }
  /** Audio clips' hits pulled to the grid with warp markers, all by one set of moves (daw/AudioQuantize):
   *  `step` in quarter notes (0.25: sixteenths), `strength` 0 to 1. One undo step. */
  | ({ type: "clip.quantize"; step: number; strength: number } & ClipTargets)
  /** The hits (drum hits, note starts) in the clip's file, found in the background (the reply
   *  waits for them): offered as warp markers. */
  | { type: "clip.transients"; id: Id }
  /** Each hit onto a pad of a new drum track, with a MIDI clip that plays them as the clip did
   *  (the clip is muted). One undo step; the reply waits for the hits to be found. */
  | { type: "clip.slice"; id: Id }
  /** The tune in an audio clip as notes on a new instrument track (or a vocal one); with `drums`, its
   *  hits as kicks, snares and hi-hats on a new drum track. Mutes the clip. */
  | { type: "clip.toNotes"; id: Id; vocal?: boolean; drums?: boolean }
  /** The pitch and notes in the clip's file (found in the background; the reply waits for them). */
  | { type: "clip.pitch"; id: Id }
  /** All of the clip's pitch edits ([start, end, semitones] in seconds of its recording; [] removes
   *  them): one undo step. It plays the corrected copy once that's made (state: pitchRendering). */
  | { type: "clip.setPitchEdits"; id: Id; edits: [number, number, number, number?][] }
  /** The clip plays its recording (on) or its corrected copy (off), its edits kept: to compare.
   *  Not an edit, not saved. */
  | { type: "clip.pitchCompare"; id: Id; on: boolean }
  // The selection commands take one clip (id) or several (ids), always as one undo step.
  | ({ type: "clip.delete" } & ClipTargets)
  /** Muted clips stay in the song and make no sound. Not take folders. */
  | ({ type: "clip.setMuted"; on: boolean } & ClipTargets)
  /** One clip out of several on a track: MIDI and vocal clips, or audio pieces of one recording
      that follow each other. Refused (nothing changes) when they can't be one. */
  | ({ type: "clip.join" } & ClipTargets)
  /** Repeats what each clip plays, up to a length (seconds). One undo step. */
  | { type: "clip.loop"; loops: { id: Id; length: number }[] }
  /** Clips that repeat play once again; with `separate`, each repeat becomes a clip of its own. */
  | ({ type: "clip.unloop"; separate?: boolean } & ClipTargets)
  /** Copy/cut put the clips' full state on the engine's clipboard, keeping their spacing and tracks. */
  | ({ type: "clip.copy" } & ClipTargets)
  | ({ type: "clip.cut" } & ClipTargets)
  /** The group's top clip goes on trackId (else where it was copied from), at start (else the
      playhead). Pasting again without moving the playhead goes right after the last paste, unless
      exact asks for that very place. */
  | { type: "clip.paste"; trackId?: Id; start?: number; exact?: boolean }
  /** Places a copy of the clips right after them. */
  | ({ type: "clip.duplicate" } & ClipTargets)
  // Take folders (a clip of kind "takes"; move, trim, split, copy and delete them as clips)
  /** Makes a take play from `from` to `to` (a swipe in the Takes editor); one undo step. */
  | { type: "takes.comp"; id: Id; take: number; from: number; to: number }
  /** Takes a take out of the folder; where it played, the newest other take plays instead. */
  | { type: "takes.removeTake"; id: Id; take: number }
  /** Turns the folder into ordinary clips playing its comp, and drops its takes. */
  | { type: "takes.flatten"; id: Id }
  /** The whole take as a clip on a copy of the track, right below it; the folder keeps its take. */
  | { type: "takes.toNewTrack"; id: Id; take: number }
  // Automation (lanes are named by parameter key, see AutomationLane)
  /** Replaces a lane's points (flat [seconds, value, curve, ...]); one undo step named by `action`. */
  /** The next knob or fader moved on a MIDI keyboard moves this parameter from then on (null: never mind). */
  | { type: "midiControl.learn"; key: string | null }
  | { type: "midiControl.forget"; key: string }
  | { type: "automation.setPoints"; key: string; points: number[]; action?: string }
  /** Opens or closes a lane under its track (a view: not undoable). With `replace` (an open lane's
      key), the lane opens in that one's place and it closes. trackId "master": the master's lanes;
      a folder's id: its volume and pan lanes. */
  | { type: "automation.show"; trackId: Id; key: string; on: boolean; replace?: string }
  /** How the track's controls write automation while playing. */
  | { type: "automation.setMode"; trackId: Id; mode: AutomationMode }
  // Undo
  | { type: "edit.undo" }
  | { type: "edit.redo" }
  /** Undo or redo several steps: `steps` back (< 0) or forward, or `to` a place in the history
      (the number of steps done once there, from the song's start). */
  | { type: "edit.jump"; steps: number }
  | { type: "edit.jump"; to: number }
  // The Label Vocal plugin's window only (engine/plugin/PluginBridge.cpp). There the Vocal Editor's
  // commands above edit the plugin's one part (their track and clip ids are ignored); a part has
  // no clip end, so clip.setNotes ignores `length`.
  | { type: "plugin.state" }
  /** Replaces the notes with a MIDI file's notes and lyrics (asks for the file without path). */
  | { type: "vocal.importMidi"; path?: string }
  // The AI assistant (docs/plan-ai.md). The user's AI gets Label's commands as tools; everything it
  // does for one request is one undo step ("AI: ..."). Keys go to the system's credential store
  // and are never sent back to the page.
  | { type: "ai.settings" }
  | { type: "ai.setSettings"; protocol: AiProtocol; baseUrl: string; model: string; effort: string; fallback?: boolean }
  /** An empty key removes the saved one. */
  | { type: "ai.setKey"; key: string }
  /** focus: what the user is looking at (the AI is told, so "this" and "here" land right). */
  | { type: "ai.ask"; text: string; focus?: { selection: Id[]; editorClip?: Id | null } }
  /** Lets the user's own AI agents (LabelMCP: Claude Code, Codex, ...) use the same tools, or stops them. */
  | { type: "ai.setAgents"; on: boolean }
  | { type: "ai.stop" }
  /** The answer to an ai.confirm question. */
  | { type: "ai.confirm"; id: number; yes: boolean }
  /** Forgets the conversation (the AI starts afresh). */
  | { type: "ai.newChat" }
  /** The open song's chat, as kept with it (shown when the panel starts and on ai.chat). */
  | { type: "ai.chat" }
  /** The tool catalogue (name, description, JSON Schema), as providers get it. */
  | { type: "ai.tools" }
  /** Tool calls as one AI turn, for clients that bring their own AI (tests, LabelMCP). */
  | { type: "ai.run"; calls: { name: string; args: Record<string, unknown> }[]; turn?: string; confirmDeletes?: boolean }
  | { type: "ai.beginTurn"; turn?: string; confirmDeletes?: boolean }
  | { type: "ai.call"; name: string; args: Record<string, unknown> }
  | { type: "ai.endTurn" };

export type AiProtocol = "anthropic" | "openai";

export type AiSettings = {
  protocol: AiProtocol;
  baseUrl: string;
  model: string;
  /** Anthropic: low/medium/high/xhigh/max, or "" for the model's default. */
  effort: string;
  /** Anthropic: a safety decline is retried on another Claude model (server-side). */
  fallback: boolean;
  /** A key is saved for this provider and address (the key itself never comes back). */
  hasKey: boolean;
  /** False on Linux for now: a saved key lasts until Label closes. */
  keysPersistent: boolean;
  busy: boolean;
  /** The user's own agents may use Label (LabelMCP), and where that helper is. */
  agents: boolean;
  agentHelper: string;
  defaults: Record<AiProtocol, { protocol: AiProtocol; baseUrl: string; model: string; effort: string }>;
};

/** The highest peak, or one part of the hearing range: its level, and how many dB lower the mix is
    without each track (negative: louder), the most first. */
export type CauseFinding = {
  id: "peak" | "boom" | "mud" | "honk" | "harsh" | "sharp";
  db: number;
  /** The peak: where it is (seconds). */
  at?: number;
  lowHz?: number;
  highHz?: number;
  tracks: { trackId: Id; name: string; without: number }[];
};

export type ExportedFile = { name: string; path: string; lufs: number | null; truePeak: number | null; range: number | null; shortTermMax: number | null };

export type ClipTargets = { id: Id; ids?: undefined } | { ids: Id[]; id?: undefined };
export type ClipMove = { id: Id; start: number; trackId?: Id };

export type AudioDeviceInfo = {
  driver: string;
  device: string;
  sampleRate: number;
  bufferSize: number;
  outputLatencyMs: number;
  /** How long the sound takes to the ear, as the user measured it for this output, or null. */
  measuredDelayMs: number | null;
  /** The system says it's a Bluetooth output: outputLatencyMs leaves out what the headphones add. */
  bluetooth: boolean;
  /** True when Label follows the system's default output instead of a chosen device. */
  followsSystem: boolean;
  /** The input device open for recording, or null. */
  input: string | null;
  /** The device's outputs in pairs ("1-2 (Out 1 / Out 2)", ...) and the one the master plays through. */
  outputPairs: string[];
  outputPair: number;
  /** The driver has a settings window of its own (ASIO). */
  hasControlPanel: boolean;
};

export type AudioOptions = {
  /** Driver names, e.g. "Windows Audio", "ASIO", "CoreAudio", "ALSA", "JACK". */
  drivers: string[];
  driver: string;
  outputs: string[];
  /** The device the system currently uses as its default output. */
  systemDefault: string;
  /** Input devices (microphones, interfaces) and the system's default one. */
  inputs: string[];
  systemDefaultInput: string;
  /** The output skips the computer's own audio effects (Dolby and the like); null where there's nothing
      to choose. */
  rawOutput: boolean | null;
  /** Label turns the sound off when it is dangerously loud. */
  outputGuard: boolean;
  sampleRates: number[];
  bufferSizes: number[];
  current: AudioDeviceInfo | null;
};

/** The part of a clip's content that goes round, and how far into it the clip starts: in beats for
    MIDI clips, in seconds on the timeline for audio. */
export type ClipLoop = { start: number; length: number; phase: number };

type ClipBase = {
  id: Id;
  name: string;
  /** Timeline position in seconds. */
  start: number;
  length: number;
  /** Seconds of content skipped at the clip's start (trimming the left edge). */
  offset: number;
  /** Silent, but still in the song (audio and MIDI clips). */
  muted?: boolean;
  /** It repeats (audio and MIDI clips); `offset` is then how far into a pass it starts. */
  loop?: ClipLoop | null;
};

export type AudioClipState = ClipBase & {
  kind: "audio";
  /** Full length of the source file; trims can't go past it. */
  sourceLength: number;
  gainDb: number;
  /** The user's fades (seconds) and their curves. */
  fadeIn: number;
  fadeOut: number;
  fadeInCurve: FadeCurve;
  fadeOutCurve: FadeCurve;
  /** What plays: a crossfade over an overlapping clip, or the short anti-click fade. */
  playedFadeIn: number;
  playedFadeOut: number;
  /** Plays backwards. */
  reversed: boolean;
  /** Follows the song's tempo, its file played at `bpm` (the clip's own tempo). */
  followTempo: boolean;
  bpm: number;
  /** Seconds of the file per second on the timeline: from the tempo when it follows it, else its own
   *  speed (1 = as recorded). */
  speed: number;
  /** Its pitch change in semitones (fractions are cents). */
  pitch: number;
  /** The stretcher's quality for its speed and pitch. */
  stretchQuality: StretchQuality;
  /** Warp markers, in order: the file's moment `source` plays at `at` in the clip's own time
   *  (seconds; at the clip's own tempo, before the song's is followed). Empty: not warped. */
  warp: WarpMarker[];
  /** Pitch edits: [start, end, semitones] in seconds of its recording, in order, with the drift
   *  flattened (0-1) as a fourth value when there is some (daw/PitchEdits). */
  pitchEdits: [number, number, number, number?][];
  /** Its pitch edits' corrected copy is being made (it plays what it did until then). */
  pitchRendering: boolean;
  /** Its pitch edits' corrected copy couldn't be made (it plays its recording). */
  pitchFailed: boolean;
  /** It plays its recording to compare (clip.pitchCompare), its edits kept. */
  pitchComparing: boolean;
  /** Its own recording (with pitch edits it plays a corrected copy): what its notes are found in. */
  pitchOriginal: string;
  /** The tempo the file says it was played at (loop data), when it says. */
  fileBpm: number | null;
  missing: boolean;
  peaks: { key: string; ready: boolean };
};

/** A time-signature change (the first is the song's own): from `beat` (bar `bar`, at `time`
    seconds), bars of `numerator` beats; `denominator` is the song's beat note. */
export type TimeSignatureChange = { beat: number; numerator: number; denominator: number; time: number; bar: number };

/** A marker's colour ("" = the default). The engine keeps the same list (daw/Markers.cpp). */
export type MarkerColour = "" | "red" | "orange" | "yellow" | "green" | "teal" | "blue" | "purple" | "pink";

/** A named point along the song (arranging step 3), at a beat; `time` is where it falls now (seconds). */
export type Marker = { id: string; beat: number; time: number; name: string; colour: MarkerColour };

/** Signalsmith Stretch's default preset, or its cheaper one. */
export type StretchQuality = "best" | "faster";

export type FadeCurve = "linear" | "convex" | "concave" | "s";

/** Arranging behaviour (Settings → Editing), kept with the app, not the song. */
export type EditingSettings = {
  /** Overlapping audio clips on a track crossfade over the overlap. */
  autoCrossfade: boolean;
  /** Every audio clip's edges fade over 5 ms, so cuts never click. */
  edgeFades: boolean;
  /** Normalize's target peak, dBFS. */
  normalizeDb: number;
  /** Offer the tempo detected in the first audio file put into an empty song. */
  offerTempo: boolean;
  /** Keep the sound of tracks with third-party plugins, to play it where one is missing. */
  keepTracks: boolean;
  /** How much of a block's time a track's plugins take, in percent, before it may rest (TrackState.resting). */
  restAbove: number;
  /** Keep what DiffSinger voices sang between runs; off also deletes what is kept. */
  keepSung: boolean;
  /** How much that is now, in bytes (told, not set). */
  sungBytes: number;
};

/** A note. Times are in beats from the clip's content start (before offset).
    On vocal tracks every note has a lyric (in kana, romaji, or "+" to hold the previous sound),
    and may set how it is sung; an absent value is automatic. */
export type Note = {
  pitch: number;
  start: number;
  length: number;
  velocity: number;
  lyric?: string;
  /** Semitones either side (0 = none). */
  vibratoDepth?: number;
  /** Wobbles per second. */
  vibratoRate?: number;
  /** Seconds after the note starts. */
  vibratoDelay?: number;
  /** Seconds the pitch takes to move into this note. */
  glide?: number;
  /** The sounds this note starts, picked or retimed in the Sounds lane: one entry per sound, in time
      order (several for an English word). They apply while the note's lyric is `soundsFor`. */
  sounds?: SoundEdit[];
  soundsFor?: string;
};

/** One sound of a note as edited; anything left out is automatic. */
export type SoundEdit = {
  /** The voicebank sound (alias) to sing. For a DiffSinger voice, on a word's first note's first
      entry: the word's phonemes, space-separated ("b l ay n d"). */
  sound?: string;
  /** Milliseconds added to how long the sound starts before its note (+ earlier). */
  lead?: number;
  /** Milliseconds added to its crossfade with the sound before. */
  overlap?: number;
};

/** A rendered sound: its alias ("" if the voice had nothing for the lyric), seconds it begins before
    its note (negative: after the note's start, as in the later sounds of an English word), and
    seconds it crossfades with the sound before. A DiffSinger voice lists each phoneme, with `word`:
    the index of the note its word starts on (in the same clip). */
export type SungSound = { alias: string; lead: number; overlap: number; word?: number };

/** The sounds a note starts, once rendered: `alias` and `lead` for the first (all aliases joined),
    `sounds` for each. */
export type NotePhonemes = { alias: string; lead: number; sounds?: SungSound[] };

/** The Vocal Editor's curves. pitch: cents added to the automatic pitch line; volume: dB;
    the others -1..1 (gender: negative younger/brighter, positive deeper). */
export type CurveName = "pitch" | "volume" | "gender" | "tension" | "breath";

export type MidiClipState = ClipBase & {
  kind: "midi";
  notes: Note[];
  /** Vocal clips: flat [beat, value, beat, value, ...] per curve, beats as for notes. */
  curves?: Record<CurveName, number[]>;
  /** A vocal clip sung by its own voice instead of its track's (absent: the track's). */
  voice?: UtauVoice | DiffSingerVoice;
  /** Controller lanes with events: "cc1", "cc64", "pitchBend", ... -> flat [beat, value, ...]
      (see clip.setControllers). Absent when the clip has none. */
  controllers?: Record<string, number[]>;
  /** Loop-recorded takes: how many, and which one plays (0-based, oldest first). The clip's
      notes and controllers are that take's. Absent for a plain clip (one take). */
  takes?: { count: number; current: number };
};

/** One recording in a take folder, where it was recorded on the timeline. */
export type TakeState = {
  /** Stable within its folder. */
  id: number;
  name: string;
  start: number;
  end: number;
  /** Where `start` is in its file (seconds on the timeline at `speed`). */
  offset: number;
  /** Seconds of its file per second on the timeline (a stretched clip folded into takes). */
  speed: number;
  missing: boolean;
  peaks: { key: string; ready: boolean };
};

/** Which take plays from start to end (take -1: silence). Segments cover the folder. */
export type CompSegment = { start: number; end: number; take: number };

/** A take folder: several takes of one part and the comp made from them. On the timeline it
    behaves like an audio clip; `offset` and `sourceLength` describe how far its takes reach. */
export type TakesClipState = ClipBase & {
  kind: "takes";
  sourceLength: number;
  missing: boolean;
  /** Oldest first. */
  takes: TakeState[];
  comp: CompSegment[];
};

export type ClipState = AudioClipState | MidiClipState | TakesClipState;

/** skew: below 1, low values have more of the slider (mixer/skew.ts); null or absent: even. */
export type PluginParam = { id: string; name: string; value: number; min: number; max: number; skew?: number | null; text: string };

/** external: a third-party plugin with its own window (params is empty for those).
    isolated: it runs in a helper program, so a crash only silences it (off when the user chose
    "Run inside Label"); crashed: it did, and is silent until plugin.reload. */
export type PluginState = {
  id: Id;
  type: string;
  name: string;
  enabled: boolean;
  /** A sidechain key: the id of the track that drives it ("" none); null without a key input. */
  key?: Id | null;
  /** Tracks and buses that can be its key (not its own, nor buses its sound reaches). */
  keySources?: Id[];
  /** The track's instrument (its sound): listed first, and it stays there. */
  instrument?: boolean;
  /** An effect on its notes (the arpeggiator): before it, and stays there. */
  midi?: boolean;
  /** Which side of an A/B compare plays, once one was started. */
  compare?: "A" | "B";
  external: boolean;
  isolated?: boolean;
  crashed?: boolean;
  /** Not installed on this computer: silent, its settings and automation kept with the song. */
  absent?: boolean;
  params: PluginParam[];
  /** The drum sampler's pads, lowest note first; null for anything else. */
  pads?: DrumPad[] | null;
  /** The drum sampler's kit, and those there are ("" is the standard one's id). */
  kit?: { id: string; all: { id: string; name: string }[] } | null;
  /** The sampler's recording; null for anything else. */
  sound?: SamplerSound | null;
  /** The built-in synth's choices; null for anything else. Its knobs are in params. */
  synth?: SynthSound | null;
  /** A third-party plugin in a helper (mixing step 7): the parameters its automation lanes can
      be offered for (it may have hundreds): those with automation, and the one last moved in its
      own window (`touched`), and those with an open lane. Absent for built-in plugins and for
      those run inside Label that have no curves. */
  laneParams?: (PluginParam & { touched?: boolean })[];
};

/** The built-in synth's choices that aren't parameters (engine/daw/SynthSound). */
export type SynthSound = {
  /** Each oscillator's wave: 0 off, 1 sine, 2 square, 3 saw, 4 triangle, 5 noise. */
  waves: number[];
  /** How many copies of its wave each oscillator plays, 1 to 8. */
  voices: number[];
  /** 0 off, 1 low-pass, 2 high-pass, 3 band-pass, 4 notch; its slope in dB an octave (12 or 24). */
  filter: number;
  slope: number;
  /** 0 mono, 1 legato, 2 poly. */
  mode: number;
  delayBeats: number;
  distortion: boolean;
  chorus: boolean;
  delay: boolean;
  reverb: boolean;
};

/** The sampler's recording and how it plays (engine/dsp/Sampler). Times are seconds of the file. */
export type SamplerSound = {
  name: string;
  /** Has a file; `missing` when it isn't there (silent). */
  loaded: boolean;
  missing: boolean;
  length: number;
  /** The note that plays it as recorded. */
  root: number;
  /** The part that plays; end 0: to the file's end. */
  start: number;
  end: number;
  /** The loop goes round while a note is held; loopEnd 0: to where the sound ends. */
  loop: boolean;
  loopStart: number;
  loopEnd: number;
  /** Plays to its end however short the note is (and doesn't loop). */
  oneShot: boolean;
  peaks?: { key: string; ready: boolean };
};

/** One of the drum sampler's sixteen pads (engine/dsp/DrumPads). */
export type DrumPad = {
  note: number;
  name: string;
  /** A file of the user's, not the standard kit's sound; `missing` when it isn't there (silent). */
  own: boolean;
  missing: boolean;
  /** Its file's length, and the part of it that plays (seconds; an end of 0: the file's). */
  length: number;
  start: number;
  end: number;
  peaks?: { key: string; ready: boolean };
  /** dB, -48 to 12. */
  gain: number;
  /** -1 (left) to 1. */
  pan: number;
  /** Semitones, -24 to 24. */
  tune: number;
  /** Seconds to fade out over (60 dB), up to 10; 0: as recorded. */
  decay: number;
  /** Pads in the same group (1-8) stop each other, as hi-hats do; 0: none. */
  choke: number;
  /** Stops at the note's end; otherwise it rings to its own. */
  held: boolean;
};

export type KnownPlugin = { id: string; name: string; vendor: string; instrument: boolean; format: string };

/** An audio file the song plays that isn't there, and the clips that play it. */
export type MissingFile = { path: string; name: string; clips: string[] };

/** A plugin file a scan gave up on (it crashed or hung while being checked, in a helper). reason
    is empty when it was skipped in an earlier run of Label. */
export type SkippedPlugin = { file: string; name: string; reason: string };

/** A folder the browser starts from; added: by the user (so it can be taken off). */
export type BrowserPlace = { name: string; path: string; added: boolean };
export type BrowserFolder = { name: string; path: string };
/** audio: becomes a clip. score: a MIDI, UST, USTX or DAWproject file, becomes tracks. song: a Label song, opens. */
export type BrowserFile = { name: string; path: string; kind: "audio" | "score" | "song"; bytes: number };
/** truncated: the folder has more entries than are listed. parent is "" at the top of a drive. */
export type BrowserListing = { path: string; parent: string; folders: BrowserFolder[]; files: BrowserFile[]; truncated: boolean };
export type BrowserTab = "files" | "instruments" | "effects";
/** path: the folder open in Files (null: the places). */
export type BrowserState = { open: boolean; tab: BrowserTab; path: string | null; autoPreview: boolean };

/** midi: works on an instrument's notes, before it; only an instrument track can have one. */
export type EffectType = { id: string; name: string; midi?: boolean };

/** group: what it is listed under in the browser; "" for the first few, which every menu has. */
export type InstrumentPreset = { id: string; name: string; group: string };

/** A knob, fader or wheel (controller 0-119 on channel 1-16) that moves a parameter, by its
    automation key (daw/MidiControl). */
export type MidiControl = { key: string; channel: number; controller: number };

export type SendState = {
  id: Id;
  /** The automation key of its level. */
  key: string;
  /** The bus track it feeds (null if that bus is gone). */
  busId: Id | null;
  levelDb: number;
  /** Taps before the fader (the fader doesn't change what it sends). */
  pre: boolean;
};

export type TrackState = {
  id: Id;
  /** "instrument" tracks play MIDI clips through their first plugin; "vocal" tracks sing
      their MIDI clips' notes with a voicebank; "bus" tracks hold effects (no clips) and play
      what other tracks send them. */
  kind: "audio" | "instrument" | "vocal" | "bus" | "folder";
  /** The folder this track is in (arranging step 4b), or null at the top level. A folder holds
      tracks one level deep, has its own volume, pan, mute and solo, and no clips, plugins or sends. */
  parent?: Id | null;
  /** Folders: their tracks are hidden in the arrange view. */
  collapsed?: boolean;
  /** Folders: a VCA (its fader moves its tracks' faders; no pan of its own). */
  vca?: boolean;
  /** Vocal tracks only. */
  vocal?: VocalState;
  /** Instruments and effects the user added, in processing order. */
  plugins: PluginState[];
  /** Sends to buses, post-fader unless `pre` (always empty on a bus). */
  sends: SendState[];
  /** The bus it plays into (that bus's fader, effects, mute and solo act on it); absent: the
      master, or the summing folder it's in. */
  outputId?: Id;
  name: string;
  colour: string;
  mute: boolean;
  solo: boolean;
  volumeDb: number;
  pan: number;
  /** Input trim in dB (0 unless changed) and phase invert; not on folders. */
  trimDb?: number;
  invert?: boolean;
  /** Frozen (mixing step 8): it plays a file of its sound before the fader in place of its clips,
      instrument, input stage and effects, which are locked (the engine refuses edits to them)
      until it is unfrozen. Its fader, pan, sends, mute and solo work as usual. `freezing` while
      the freeze renders (locked too). Absent = live. */
  frozen?: boolean;
  freezing?: boolean;
  /** Its plugins need a lot of time, so while nobody works on it it plays its kept sound. Nothing is
      locked: any edit has it play live again. */
  resting?: boolean;
  clips: ClipState[];
  /** Audio tracks only: the input it records from (an id from ProjectState.inputs, or null),
      whether it is armed, and whether the input is heard while armed. */
  input?: Id | null;
  /** Audio tracks: armed to record their input. Instrument tracks: armed for MIDI (they play what
      MIDI keyboards and musical typing play, and record it). */
  armed?: boolean;
  /** Instrument tracks: playing the MIDI inputs now (armed, or the current track). */
  live?: boolean;
  monitor?: boolean;
  automation: TrackAutomation;
};

/** read: curves play. touch: a control held while playing writes until it is let go. latch: from
    the first touch until playback stops. write: from the start of playback (then latch). */
export type AutomationMode = "read" | "touch" | "latch" | "write";

/** A parameter's automation. key: "<plugin id>/<param id>". Values are the parameter's own: kind
    "volume" is a fader position 0..1 (dB = 20·ln(v) + 6, ui/src/automation/curve.ts), "pan" -1..1.
    points: flat [seconds, value, curve, ...]; curve shapes the segment after a point (0 straight,
    -1..1 bent, Tracktion's maths). */
export type AutomationLane = {
  key: string;
  name: string;
  kind: "volume" | "pan" | "param";
  min: number;
  max: number;
  /** The current value (where the curve is at the playhead, when there is one). */
  value: number;
  /** Open under the track; lanes with points are listed even when closed. */
  shown: boolean;
  points: number[];
};

export type TrackAutomation = {
  mode: AutomationMode;
  /** Keys of the track's volume and pan (for live values while playing). */
  volume: string;
  pan: string;
  /** The input trim's key, once the track has been trimmed or inverted (else ""). */
  trim?: string;
  /** Open lanes first, in the order they were opened, then closed lanes that have points. */
  lanes: AutomationLane[];
};

/** An audio input a track can record from: a microphone, or channels of an interface. */
export type InputState = { id: Id; name: string; channels: number };

/** A take while it records: where it starts, how long it is so far, and its waveform points
    (20 a second, 0..1) from index `from`; earlier points came in earlier ticks. */
export type LiveTake = { track: Id; start: number; length: number; from: number; peaks: number[] };

/** A voice the menus offer: its folder may be gone by now. */
export type KnownVoice = { path: string; name: string; kind: "utau" | "diffsinger" };

/** A UTAU voicebank: recordings Label cuts and joins. */
export type UtauVoice = { kind: "utau"; path: string; name: string; error: string | null };

/** A DiffSinger voice: neural models (M6), sung by the voice helper (LabelVoiceHost). */
export type DiffSingerVoice = {
  kind: "diffsinger";
  path: string;
  name: string;
  error: string | null;
  /** Why a phrase couldn't be sung (the voice helper crashed, a model failed); it is tried again shortly. */
  notice: string | null;
  /** The vocoder it sings through. error: not installed, or made for other audio settings. */
  vocoder: { name: string; path?: string; error: string | null } | null;
  /** The Vocal Editor lanes this voice reacts to (others are hidden). Null if it didn't load. */
  lanes: CurveName[] | null;
  /** The colours it can sing in, its first one first (absent or empty: only one), and the one it does. */
  colours?: VoiceColour[];
  colour?: string | null;
  /** The languages it names, by its own codes ("en", "ja", "zh"); absent or empty: none. */
  languages?: string[];
};

/** One of a DiffSinger voice's colours ("Soft", "Power"). */
export type VoiceColour = { speaker: string; name: string };

export type VocalState = {
  /** The chosen voice (null until one is chosen). error: why it couldn't be loaded. */
  voice: UtauVoice | DiffSingerVoice | null;
  /** Phrases (notes sung without a break) and how many are rendered; playback is
      silent for a phrase until it is. */
  phrases: number;
  rendered: number;
  /** The phrases with nothing to play yet: flat [start, end (timeline seconds), 1 if the voice
      couldn't sing it, else 0 (it's being rendered), ...]. */
  silent: number[];
  /** Lyrics the voicebank has no sound for (sung on their vowel instead). */
  missing: string[];
  /** A UTAU voicebank's recordings that can't be used, with the lyric they were for (silent): not
      there, not readable, or ending before the part their oto.ini line gives. */
  unplayable: { lyric: string; file: string }[];
  /** Auto-pitch strength, 0..2 (1 = default). */
  expression: number;
  /** "en": lyrics are English words (one per note, "+" for each further syllable). */
  language: string;
  /** Key of the rendered pitch lines and waveform (ui/src/vocal/view.ts); changes when they do. */
  view: string;
  /** Per clip id, per note index: the voicebank sound the note starts and how many seconds
      before the note it begins. Missing until the note's phrase has rendered. */
  phonemes: Record<Id, (NotePhonemes | null)[]>;
};

/** What the Label Vocal plugin's window shows: its one part (notes and curves in beats from the
    host's song start, as a vocal clip), its voice and rendering (as a vocal track's VocalState;
    view "part/<n>"), the host's tempo as the plugin heard it and its time signature. */
export type LabelVocalState = Omit<VocalState, "phonemes" | "expression"> & {
  name: string;
  version: string;
  notes: Note[];
  curves: Partial<Record<CurveName, number[]>>;
  /** Auto-pitch strength, 0..2. */
  expression: number;
  /** Per note index: the sound it starts, once rendered. */
  phonemes: (NotePhonemes | null)[];
  /** Flat [beat, bpm, ...]: the rendered view and playhead are in seconds at this tempo. */
  tempo: number[];
  timeSignature: [number, number];
  canUndo: boolean;
  canRedo: boolean;
  undoName: string;
  redoName: string;
  /** The host's project was saved by a newer Label Vocal (its version), or null. */
  newerVersion: number | null;
  vocodersFolder: string;
};

/** What changed since the send numbered `base`: every field of the song but its tracks, and the
    tracks that changed (the others, and their order, are as they were). */
export type ProjectPatch = Omit<ProjectState, "tracks" | "seq"> & { seq: number; base: number; changed: TrackState[] };

/** A warp marker on an audio clip: the file's moment `source` plays at `at` in the clip's own time. */
export type WarpMarker = { source: number; at: number };

export type UnusedAudio = {
  files: { name: string; bytes: number }[];
  /** Only earlier versions use these. */
  versionFiles: { name: string; bytes: number }[];
  versions: number;
};

export type ProjectState = {
  name: string;
  path: string | null;
  untitled: boolean;
  dirty: boolean;
  canUndo: boolean;
  canRedo: boolean;
  /** A clip is on the clipboard. */
  canPaste: boolean;
  undoName: string;
  redoName: string;
  /** Every step for the undo history panel: `undo` oldest first (the newest 100; `earlier` more
      before them), `redo` next first. Names as the Edit menu shows them. */
  history: UndoHistory;
  /** Which song this is since Label started (a new or opened song counts up). */
  song: number;
  /** The song's first tempo (tempos[0].bpm). */
  bpm: number;
  /** The tempo map: the first tempo at beat 0, then each change at its beat, with the time it falls
      at (seconds). One with `ramp` glides to the next one's tempo; `steps` are the short stretches
      of one tempo it is played as, after the first. */
  tempos: { beat: number; bpm: number; time: number; ramp?: boolean; steps?: { beat: number; bpm: number; time: number }[] }[];
  timeSignature: [number, number];
  /** Time-signature changes, first the song's own at beat 0 (bar 1). */
  timeSignatures: TimeSignatureChange[];
  /** Song markers, sorted by beat. */
  markers: Marker[];
  /** The song's key, or null for none (Chromatic): daw/SongKey. */
  key: { root: number; scale: string } | null;
  /** The user's own text about the song ("": none). */
  notes: string;
  /** What a MIDI keyboard's knobs and faders move, and the parameter waiting for one ("" none). */
  midiControls: MidiControl[];
  midiLearn: string;
  /** End of the last clip, in seconds. */
  length: number;
  /** Where the song ends (seconds): playback loops or stops there, exports stop there. */
  end: number;
  /** True while the end follows the song (4 s after the last clip) rather than where the user put it. */
  endAuto: boolean;
  loop: boolean;
  metronome: boolean;
  /** A bar of clicks before recording starts. */
  countIn: boolean;
  /** Ripple editing is on (edit.setRipple). */
  ripple?: boolean;
  /** The range on the ruler, if one is set (seconds). */
  range: { start: number; end: number } | null;
  /** Punch in/out: recording only inside the range (with looping off). */
  punch: boolean;
  recording: boolean;
  inputs: InputState[];
  /** automation: the master's lanes (drawn and played; its mode is always "read"). */
  master: { volumeDb: number; plugins: PluginState[]; automation: TrackAutomation };
  /** Unsaved work left by a session that ended unexpectedly. */
  recovery: { name: string; savedAt: string } | null;
  /** Which send of the song this is (project.patch names the one it follows). */
  seq?: number;
  tracks: TrackState[];
};

/** A file a voice's author wrote for its users (vocal/core/VoiceTerms.h). Text only when not brief. */
export type VoiceDocument = { name: string; path: string; text?: string; truncated?: boolean };

export type VoiceTerms = {
  path: string;
  name: string;
  author: string;
  web: string;
  kind: "utau" | "diffsinger";
  documents: VoiceDocument[];
  /** A DiffSinger voice's vocoder (null for UTAU). */
  vocoder: {
    name: string;
    installed: boolean;
    folder: string;
    bundled: boolean;
    documents: VoiceDocument[];
    /** Its licence text says non-commercial (the line that does). */
    nonCommercial: boolean;
    nonCommercialLine: string;
  } | null;
  credits: string;
  /** This version of the terms was read on this computer. */
  read: boolean;
};

/** A song template: built in ("song", "vocal", "instrumental") or the user's ("user:<name>"). */
export type SongTemplate = { id: string; name: string; description: string; builtIn: boolean };

export type UndoHistory = { undo: string[]; redo: string[]; earlier: number };

export type MidiRecordingMode = "merge" | "replace";

/** Quantize on input: recorded and captured notes snap to this grid ("off": as played). */
export type MidiGrid = "off" | "1/4" | "1/8" | "1/8t" | "1/16" | "1/32";

export type MidiSettings = { followSelection: boolean; recording: MidiRecordingMode; loopTakes: boolean; quantise: MidiGrid; touch: MidiTouch; fixedVelocity: number };
/** As played, loud with less force, soft for longer, or every note alike. */
/** Why a heavy track isn't resting: kept sounds are off; it can't have one (no plugin of the user's, a sidechain,
    a bus or a vocal track); the user had it play live; it is armed, selected to be played, writing automation, has a
    plugin window open or a crashed plugin; the song has unsaved changes; two renders of it differed; the song is
    playing and its sound isn't kept yet, or it is and waits for a silent moment; or it is about to. */
export type AwakeReason = "off" | "never" | "live" | "armed" | "selected" | "automation" | "window" | "crashed" | "unsaved" | "uneven" | "playing" | "sounding" | "soon";

export type MidiTouch = "played" | "light" | "heavy" | "fixed";

/** devices: the names of the keyboards that are on; keyboards: every keyboard or controller
    connected, on or off. */
/** `waiting`: it is on, but another program has it (Label takes it once it can). */
export type MidiDevices = { devices: string[]; keyboards: { id: string; name: string; enabled: boolean; waiting: boolean }[] };

/** `load`: its share of the time a block of sound has (0..1). `latencyMs`: the delay it adds, which the
    other tracks wait for. On the master, `trackId` is null. */
export type PluginLoad = { id: Id; name: string; trackId: Id | null; track: string; load: number; latencyMs: number };

/** Successful reply payload for each command type (beyond { ok: true }). */
export type Replies = {
  "template.list": { templates: SongTemplate[] };
  "trackTemplate.list": { templates: string[] };
  "keys.get": { bindings: Record<string, string[]>; messages: boolean };
  "template.save": { id: string };
  "voice.terms": VoiceTerms;
  "voice.picture": { picture: string | null };
  "midi.devices": MidiDevices;
  "midi.setDeviceEnabled": MidiDevices;
  "project.exportMidi": { path?: string; cancelled?: boolean };
  /** How many voices and plugins the song needs, which can't go in the file. */
  "project.exportZip": { path?: string; cancelled?: boolean; voices?: number; plugins?: number };
  /** `leftOut`: what the song has that the file can't carry. */
  "project.exportDawProject": { path?: string; cancelled?: boolean; leftOut?: DawProjectLeftOut[] };
  "midi.settings": MidiSettings;
  "editing.settings": EditingSettings;
  "editing.set": EditingSettings;
  "clip.setFades": { fadeIn: number; fadeOut: number };
  "clip.setGain": { gainDb: number };
  "clip.normalize": { gainDb: number; peakDb: number };
  "clip.reverse": { reversed: boolean };
  "clip.setFollowTempo": { followTempo: boolean; bpm: number };
  "clip.setStretch": { speed: number; pitch: number; quality: StretchQuality; bpm: number };
  "clip.warp": { warp: WarpMarker[]; followTempo: boolean; bpm: number };
  /** How many hits were lined up and how far the furthest went, in seconds; `changed` false: all were in place. */
  "clip.quantize": { hits: number; furthest: number; changed: boolean };
  /** null: no steady beat found. */
  "clip.detectTempo": { bpm: number | null };
  /** Seconds in the clip's file, in order. */
  "clip.transients": { times: number[] };
  /** The new MIDI clip and its track; with more `hits` than pads, `slices` holds the loudest. */
  "clip.toNotes": { id: Id; trackId: Id; notes: number };
  "clip.slice": { id: Id; trackId: Id; slices: number; hits: number };
  /** `hz`: the pitch every `framePeriod` seconds of the clip's file (0 where not voiced). Notes:
   *  seconds in the file; `pitch` as a MIDI note number with a fraction (69 = A 440 Hz). */
  "clip.pitch": { framePeriod: number; hz: number[]; notes: { start: number; length: number; pitch: number }[] };
  "clip.setPitchEdits": { pitchEdits: [number, number, number, number?][]; rendering: boolean };
  "clip.pitchCompare": { comparing: boolean };
  "midi.capture": { ids: Id[]; notes: number };
  "midi.measureLatency": { track: string; engineMs: number; worstMs: number; outputMs: number; totalMs: number; notes: number[] };
  "midi.set": MidiSettings;
  "project.credits": { voices: number; text: string };
  "app.saveText": { path?: string; cancelled?: boolean };
  "tempo.set": { tempos: ProjectState["tempos"] };
  "timeSignature.set": { timeSignatures: TimeSignatureChange[] };
  "timeSignature.add": { timeSignatures: TimeSignatureChange[] };
  "timeSignature.move": { timeSignatures: TimeSignatureChange[] };
  "timeSignature.remove": { timeSignatures: TimeSignatureChange[] };
  "marker.add": { id: string; markers: Marker[] };
  "marker.set": { markers: Marker[] };
  "marker.move": { markers: Marker[] };
  "marker.remove": { markers: Marker[] };
  "section.duplicate": { markers: Marker[] };
  "section.delete": { markers: Marker[] };
  "section.move": { markers: Marker[] };
  "tempo.add": { tempos: ProjectState["tempos"] };
  "tempo.move": { tempos: ProjectState["tempos"] };
  "tempo.remove": { tempos: ProjectState["tempos"] };
  "tempo.ramp": { tempos: ProjectState["tempos"] };
  /** note: the device took the settings but not exactly (a buffer size its driver rounded). */
  "audio.set": { note?: string };
  "app.problemDetails": { system: string; crash: { time: string; text: string } | null };
  "app.info": { name: string; version: string; repository: string; community: string; audio: AudioDeviceInfo | null; instrumentPresets: InstrumentPreset[]; effects: EffectType[] };
  "audio.options": { options: AudioOptions };
  /** Since the last reset: blocks played, time per block (mean, longest) against how long a block
      lasts, the callback's smoothed CPU share (0..1), blocks slower than real time, the driver's
      dropouts (null: it doesn't count them), and plugin-helper blocks not finished in time. */
  "audio.stats": {
    seconds: number; device: AudioDeviceInfo | null; blockMs: number; blocks: number; meanMs: number; maxMs: number;
    cpu: number; slowBlocks: number; driverDropouts: number | null; tracks: number; helpers: number;
    helperLateBlocks: number; lateHelpers: { track: string; plugin: string; lateBlocks: number }[];
  };
  /** awake: the heavy tracks that play live, and why each does. */
  "audio.plugins": { plugins: PluginLoad[]; resting: { trackId: Id; track: string }[]; awake: { trackId: Id; track: string; why: AwakeReason }[] };
  /** dB per band, evenly by octaves from 20 Hz to 20 kHz (a full-scale sine is 0); empty: nothing played. */
  "plugin.spectrum": { levels: number[] };
  "project.state": { state: ProjectState };
  "project.resend": {};
  "project.recent": { songs: string[] };
  "project.missingFiles": { files: MissingFile[] };
  "project.findMissingFiles": { found?: number; files?: MissingFile[]; warnings?: string[]; cancelled?: boolean };
  "project.replaceMissingFile": { files?: MissingFile[]; cancelled?: boolean };
  "project.open": { warnings?: string[]; cancelled?: boolean };
  /** Newest first; savedAt is an ISO time. */
  "project.unusedAudio": UnusedAudio;
  /** `kept`: files that couldn't be moved. */
  "project.removeUnusedAudio": { bytes: number; kept: number };
  "project.recordings": { count: number };
  "project.hearVersion": { start: number; seconds: number };
  "project.versions": { versions: { id: string; savedAt: string }[] };
  "project.openVersion": { warnings?: string[] };
  "project.save": { cancelled?: boolean };
  "project.saveAs": { cancelled?: boolean };
  "project.saveVersion": { cancelled?: boolean };
  "project.import": { clipIds?: Id[]; warnings?: string[]; cancelled?: boolean };
  "project.recover": { warnings?: string[] };
  /** path: the file, or the stems folder. files: each file written and how loud it came out
      (null when silent): integrated loudness (LUFS), true peak (dBTP), loudness range (LU) and the
      loudest 3 seconds (LUFS). */
  "project.exportTags": { title: string; artist: string; last?: unknown };
  "project.measure": { causes?: CauseFinding[] };
  "project.export": { path?: string; cancelled?: boolean; files?: ExportedFile[] };
  "transport.toggle": { playing: boolean };
  "transport.record": { recording: boolean };
  "track.add": { id: Id };
  "send.add": { id: Id; busId: Id };
  "track.setOutput": { busId?: Id | null };
  "plugin.add": { id: Id };
  "plugin.move": { id: Id };
  /** builtIn: the ones that come with Label for its own effects, by their English names. */
  "plugin.presets": { presets: string[]; builtIn: string[] };
  "plugin.loadPads": { cancelled?: boolean; warnings?: string[] };
  "plugin.loadSound": { cancelled?: boolean; warnings?: string[] };
  "plugin.compare": { compare: "A" | "B" };
  "plugin.params": { params: { id: string; name: string; value: number; min: number; max: number; text: string; automated: boolean }[]; matching: number };
  "plugin.setShown": { value: number; shown: string; automated: boolean };
  "ui.setSize": { percent: number; shown: number };
  "ui.getSize": { percent: number; shown: number };
  "ui.getPanels": { sizes: unknown };
  "ui.getTrackHeight": { size: string };
  "browser.get": { places: BrowserPlace[]; state: Partial<BrowserState> };
  "browser.list": BrowserListing;
  "browser.lengths": { seconds: number[] };
  "browser.addFolder": { places?: BrowserPlace[]; path?: string; cancelled?: boolean };
  "browser.removeFolder": { places: BrowserPlace[] };
  "browser.preview": { seconds: number };
  "plugins.list": { plugins: KnownPlugin[]; scanning: boolean; skipped: SkippedPlugin[] };
  "plugins.scan": { count: number; plugins: KnownPlugin[]; skipped: SkippedPlugin[]; newlySkipped: SkippedPlugin[] };
  "plugins.addFolder": { folder?: string; cancelled?: boolean };
  "plugins.folders": { folders: string[] };
  "plugins.forget": { plugins: KnownPlugin[] };
  "plugins.unskip": { skipped: SkippedPlugin[] };
  "clip.addMidi": { id: Id };
  "clip.split": { id: Id; ids: Id[] };
  "clip.paste": { id: Id; ids: Id[] };
  "clip.setLyrics": { assigned: number; unused: number; created: number };
  "track.setLyricLine": { assigned: number; held: number; created: number };
  "vocal.voices": { voices: KnownVoice[] };
  /** `also`: the voice was missing, and this many more tracks and clips were pointed at it or at
   *  voices found beside it. */
  "vocal.setVoice": { name?: string; kind?: "utau" | "diffsinger"; cancelled?: boolean; installed?: string; also?: number };
  "clip.setVoice": { name?: string; kind?: "utau" | "diffsinger"; cancelled?: boolean; installed?: string; also?: number };
  "vocal.setVocodersFolder": { folder?: string; cancelled?: boolean };
  "vocal.vocodersFolder": { folder: string };
  "clip.duplicate": { id: Id; ids: Id[] };
  "track.duplicate": { id: Id };
  "takes.toNewTrack": { id: Id };
  /** The key they're in; `usesKey` is off when octaves and doubles are all that was added. */
  "track.addHarmony": { ids: Id[]; root: number; scale: string; guessed: boolean; usesKey: boolean };
  "clip.join": { id: Id };
  "clip.unloop": { ids: Id[] };
  "plugin.state": { state: LabelVocalState };
  "ai.settings": { settings: AiSettings };
  "ai.setSettings": { settings: AiSettings };
  "ai.setKey": { settings: AiSettings };
  "ai.setAgents": { settings: AiSettings };
  "ai.tools": { tools: { name: string; description: string; input_schema: Record<string, unknown> }[] };
  "ai.run": { results: AiToolResult[] };
  "ai.call": { result: AiToolResult };
  "ai.chat": { entries: AiSavedEntry[] };
  "vocal.importMidi": { notes?: number; cancelled?: boolean };
  "vocal.sounds": { kind: "utau" | "diffsinger" | "none"; sounds: string[] };
};

type ReplyPayload<T extends Command["type"]> = T extends keyof Replies ? Replies[T] : Record<string, never>;

export type Reply<T extends Command["type"]> =
  | ({ ok: true } & ReplyPayload<T>)
  /** code: "unsaved" (asks first), "noInput" (no microphone/input to record from),
      "nothingArmed" (record pressed with no armed track), "noRange" (punch without a range),
      "rangeTooShort" (loop recording over a range under 2 s), "exists" (template.save: the name
      is taken). */
  | { ok: false; error: string; code?: "unsaved" | "noInput" | "nothingArmed" | "noRange" | "rangeTooShort" | "missing" | "stale" | "exists" };

/** Events the engine pushes to the UI. */
export type Events = {
  /** The whole song: the first time, after an open or Save As, and when tracks are added, removed
      or reordered. */
  "project.state": ProjectState;
  /** Any other change: the song's own fields and the tracks that changed (state/projectPatch.ts). */
  "project.patch": ProjectPatch;
  /** ~30×/s while playing or while there is signal. */
  "transport.tick": { playing: boolean; midiIn?: boolean; recording?: boolean; automation?: Record<string, number>; takes?: LiveTake[]; position: number; peakDb: [number, number]; levels?: Record<Id, [number, number]>; /** How far each effect that turns the sound down did, in dB, by its id. */ reduction?: Record<Id, number>; loudness?: Loudness };
  /** The output device changed (system default switched, device unplugged, settings changed). */
  "audio.device": AudioDeviceInfo | null;
  /** The sound got dangerously loud and Label turned it off, or it is on again. */
  "audio.guard": { off: boolean };
  /** A calibration click was handed to the output `agoMs` ago. */
  "audio.delayClicked": { number: number; agoMs: number; periodMs: number };
  /** A song was dropped or opened from outside while there are unsaved changes; the UI asks first. */
  "app.openRequested": { path: string };
  /** Plugin scan progress: the file being scanned and 0..1. */
  "plugins.scanProgress": { name: string; progress: number };
  /** Export progress, 0..1, about 10 times a second while rendering. Before that, while the song's
      vocals are still being sung: how many of their phrases are. */
  "export.progress": { progress: number; sung?: number; phrases?: number };
  /** The user tried to close the window with unsaved changes. */
  "app.quitRequested": Record<string, never>;
  /** Something worth telling the user that isn't a reply to a command (e.g. a drop that failed). */
  "app.notice": { message: string };
  /** A key pressed in a plugin's own window that the plugin left alone, named as a KeyboardEvent's. */
  "plugin.key": { key: string; ctrlKey: boolean; metaKey: boolean; altKey: boolean; shiftKey: boolean };
  /** A file played from the browser came to its end (or recording started; not when it was stopped). */
  "browser.previewEnded": { path: string };
  /** The first audio file put into an empty song sounds like `bpm` (the song is at `songBpm`). */
  "tempo.offer": { clipId: Id; name: string; bpm: number; songBpm: number; song: number };
  /** The Label Vocal plugin's part, voice or rendering changed. */
  "plugin.state": LabelVocalState;
  /** The assistant's answer so far (replace, don't append). */
  "ai.text": { text: string };
  /** A tool the assistant used, and how it went. */
  "ai.tool": { name: string; args: Record<string, unknown>; ok: boolean; error?: string };
  /** The assistant wants to delete (or unpack) the user's own work: answer with ai.confirm.
      action: the yes button's label ("Delete", "Unpack"). */
  "ai.confirm": { id: number; question: string; action?: string };
  "ai.done": { error?: string; stopped?: boolean; refused?: boolean };
  "ai.busy": { busy: boolean };
  /** The AI got Label's summary of the chat instead of the whole of it (shown before the current request). */
  "ai.note": { text: string };
  /** Another song opened: its chat replaces the panel's (ask ai.chat). */
  "ai.chat": Record<string, never>;
};

/** A song's chat as the engine keeps it (engine/ai/Chat.h). */
export type AiSavedTool = { name: string; args?: Record<string, unknown>; ok: boolean; error?: string };
export type AiSavedEntry =
  | { role: "user"; text: string }
  | { role: "note"; text: string }
  | { role: "assistant"; text?: string; tools?: AiSavedTool[]; error?: string; stopped?: boolean; refused?: boolean };

export type AiToolResult = { ok: boolean; error?: string; needsConfirmation?: boolean; [field: string]: unknown };

/** Live loudness of what Label plays (EBU R128): LUFS, true peak in dBTP; null while silent. */
/** Live loudness of what Label plays. measured: false while the device has too many outputs open
    to measure them (32 or more: choosing an output pair in Settings opens two). */
export type Loudness = { measured?: boolean; momentary: number | null; shortTerm: number | null; integrated: number | null; truePeak: number | null };

/** What a DAWproject file can't carry (engine/daw/DawProject.h). */
export type DawProjectLeftOut = "plugins" | "voices" | "pitch" | "trim" | "missing";
