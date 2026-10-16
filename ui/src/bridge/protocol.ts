// The message contract between the UI and the native engine.
// C++ side: engine/bridge/Bridge.cpp. Change both together.

/** Commands the UI sends. Each one gets exactly one reply. */
export type Command =
  | { type: "app.info" }
  /** Sent once the first render is committed; the window then reveals the WebView. */
  | { type: "ui.ready" }
  | { type: "tone.set"; on: boolean };

export type AudioDeviceInfo = {
  driver: string;
  device: string;
  sampleRate: number;
  bufferSize: number;
  outputLatencyMs: number;
  /** True when Label follows the Windows default output instead of a chosen device. */
  followsSystem: boolean;
};

/** Successful reply payload for each command type. */
export type Replies = {
  "app.info": { name: string; version: string; audio: AudioDeviceInfo | null };
  "ui.ready": Record<string, never>;
  "tone.set": { on: boolean };
};

export type Reply<T extends Command["type"]> =
  | ({ ok: true } & Replies[T])
  | { ok: false; error: string };

/** Events the engine pushes to the UI. */
export type Events = {
  /** Output peak since the previous meter event, linear 0..1. Sent ~30×/s while there is signal. */
  "label.meter": { peak: number };
  /** The output device changed (system default switched, device unplugged, settings changed). */
  "audio.device": AudioDeviceInfo | null;
};
