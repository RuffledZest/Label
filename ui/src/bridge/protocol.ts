// The message contract between the UI and the native engine.
// C++ side: engine/bridge/Bridge.cpp and engine/daw/Session.cpp. Change both together.

type Id = string;

/** Commands the UI sends. Each one gets exactly one reply. */
export type Command =
  | { type: "app.info" }
  // Audio device settings. Changes apply immediately and persist.
  | { type: "audio.options" }
  | { type: "audio.set"; driver?: string; followSystem?: boolean; device?: string; sampleRate?: number; bufferSize?: number }
  /** Sent once the first render is committed; the window then reveals the WebView. */
  | { type: "ui.ready" }
  /** The user answered the "save before quitting?" question. */
  | { type: "app.quit"; save: boolean }
  // Project. Commands without a path open a native file dialog.
  | { type: "project.state" }
  | { type: "project.new"; discardChanges?: boolean }
  | { type: "project.open"; path?: string; discardChanges?: boolean }
  | { type: "project.save" }
  | { type: "project.saveAs"; path?: string }
  | { type: "project.import"; paths?: string[]; trackId?: Id; start?: number }
  | { type: "project.recover"; restore: boolean }
  // Transport (times in seconds)
  | { type: "transport.play" }
  | { type: "transport.stop" }
  | { type: "transport.toggle" }
  | { type: "transport.seek"; time: number }
  | { type: "tempo.set"; bpm: number }
  // Tracks
  | { type: "track.add" }
  | { type: "track.delete"; id: Id }
  | { type: "track.rename"; id: Id; name: string }
  | { type: "track.setMute"; id: Id; on: boolean }
  | { type: "track.setSolo"; id: Id; on: boolean }
  | { type: "track.setVolume"; id: Id; db: number }
  // Clips
  | { type: "clip.move"; id: Id; start: number; trackId?: Id }
  | { type: "clip.trim"; id: Id; start: number; length: number; offset: number }
  | { type: "clip.split"; id: Id; time: number }
  | { type: "clip.delete"; id: Id }
  /** Copy/cut put the clip's full state on the engine's clipboard. */
  | { type: "clip.copy"; id: Id }
  | { type: "clip.cut"; id: Id }
  /** Without trackId: the track it was copied from. Without start: the playhead. */
  | { type: "clip.paste"; trackId?: Id; start?: number }
  /** Places a copy right after the clip. */
  | { type: "clip.duplicate"; id: Id }
  // Undo
  | { type: "edit.undo" }
  | { type: "edit.redo" };

export type AudioDeviceInfo = {
  driver: string;
  device: string;
  sampleRate: number;
  bufferSize: number;
  outputLatencyMs: number;
  /** True when Label follows the Windows default output instead of a chosen device. */
  followsSystem: boolean;
};

export type AudioOptions = {
  /** Driver names, e.g. "Windows Audio", "Windows Audio (Exclusive Mode)". */
  drivers: string[];
  driver: string;
  outputs: string[];
  /** The device Windows currently uses as its default output. */
  systemDefault: string;
  sampleRates: number[];
  bufferSizes: number[];
  current: AudioDeviceInfo | null;
};

export type ClipState = {
  id: Id;
  name: string;
  start: number;
  length: number;
  /** Where in the source file the clip begins. */
  offset: number;
  /** Full length of the source file; trims can't go past it. */
  sourceLength: number;
  gainDb: number;
  missing: boolean;
  peaks: { key: string; ready: boolean };
};

export type TrackState = {
  id: Id;
  name: string;
  colour: string;
  mute: boolean;
  solo: boolean;
  volumeDb: number;
  pan: number;
  clips: ClipState[];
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
  bpm: number;
  timeSignature: [number, number];
  /** End of the last clip, in seconds. */
  length: number;
  /** Unsaved work left by a session that ended unexpectedly. */
  recovery: { name: string; savedAt: string } | null;
  tracks: TrackState[];
};

/** Successful reply payload for each command type (beyond { ok: true }). */
export type Replies = {
  "app.info": { name: string; version: string; audio: AudioDeviceInfo | null };
  "audio.options": { options: AudioOptions };
  "project.state": { state: ProjectState };
  "project.open": { warnings?: string[]; cancelled?: boolean };
  "project.save": { cancelled?: boolean };
  "project.saveAs": { cancelled?: boolean };
  "project.import": { clipIds?: Id[]; warnings?: string[]; cancelled?: boolean };
  "project.recover": { warnings?: string[] };
  "transport.toggle": { playing: boolean };
  "track.add": { id: Id };
  "clip.split": { id: Id };
  "clip.paste": { id: Id };
  "clip.duplicate": { id: Id };
};

type ReplyPayload<T extends Command["type"]> = T extends keyof Replies ? Replies[T] : Record<string, never>;

export type Reply<T extends Command["type"]> =
  | ({ ok: true } & ReplyPayload<T>)
  | { ok: false; error: string; code?: "unsaved" };

/** Events the engine pushes to the UI. */
export type Events = {
  /** The whole song, sent whenever anything in it changes. */
  "project.state": ProjectState;
  /** ~30×/s while playing or while there is signal. */
  "transport.tick": { playing: boolean; position: number; peakDb: [number, number] };
  /** The output device changed (system default switched, device unplugged, settings changed). */
  "audio.device": AudioDeviceInfo | null;
  /** A song was dropped or opened from outside while there are unsaved changes; the UI asks first. */
  "app.openRequested": { path: string };
  /** The user tried to close the window with unsaved changes. */
  "app.quitRequested": Record<string, never>;
  /** Something worth telling the user that isn't a reply to a command (e.g. a drop that failed). */
  "app.notice": { message: string };
};
