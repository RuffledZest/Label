// Typed client for the JUCE WebView bridge.
//
// JUCE injects `window.__JUCE__` into the page. Calling a native function means
// emitting "__juce__invoke" and waiting for a matching "__juce__complete".
// Same protocol as JUCE's own javascript/index.js, with types on top.

import { withEngineText } from "../i18n/engineText.ts";
import type { Command, Events, Reply } from "./protocol";

type ListenerToken = [string, number];

type JuceBackend = {
  addEventListener(eventId: string, fn: (payload: unknown) => void): ListenerToken;
  removeEventListener(token: ListenerToken): void;
  emitEvent(eventId: string, payload: unknown): void;
};

declare global {
  interface Window {
    __JUCE__?: {
      backend?: JuceBackend;
      initialisationData?: { __juce__functions?: string[] };
    };
  }
}

const INVOKE_FUNCTION = "label_invoke";

function backend(): JuceBackend | undefined {
  return window.__JUCE__?.backend;
}

/** True when running inside the app, false in a plain browser tab. */
export function isConnected(): boolean {
  return window.__JUCE__?.initialisationData?.__juce__functions?.includes(INVOKE_FUNCTION) ?? false;
}

let nextPromiseId = 0;
const pending = new Map<number, (result: unknown) => void>();
let completionListening = false;

function listenForCompletions(b: JuceBackend) {
  if (completionListening) return;
  completionListening = true;
  b.addEventListener("__juce__complete", (payload) => {
    const { promiseId, result } = payload as { promiseId: number; result: unknown };
    pending.get(promiseId)?.(result);
    pending.delete(promiseId);
  });
}

// The window keeps the WebView hidden until the UI sends "ui.ready", and JUCE drops
// anything it sends to a hidden WebView, replies included. So every other command
// waits until "ui.ready" has been answered (by then the WebView is visible).
let markReady: () => void = () => {};
const uiReady = new Promise<void>((resolve) => (markReady = resolve));

function invoke<C extends Command>(b: JuceBackend, command: C): Promise<Reply<C["type"]>> {
  listenForCompletions(b);
  const resultId = nextPromiseId++;

  return new Promise((resolve) => {
    pending.set(resultId, (result) => resolve(result as Reply<C["type"]>));
    b.emitEvent("__juce__invoke", { name: INVOKE_FUNCTION, params: [command], resultId });
  });
}

/** Send a command to the engine and await its reply. Never throws. */
export async function send<C extends Command>(command: C): Promise<Reply<C["type"]>> {
  const b = backend();
  if (!b || !isConnected()) {
    return { ok: false, error: "Not running inside the app" };
  }

  if (command.type === "ui.ready") {
    const reply = await invoke(b, command);
    markReady();
    return reply;
  }

  await uiReady;
  return withEngineText(await invoke(b, command));
}

type WebView2 = { postMessageWithAdditionalObjects?: (message: string, objects: unknown) => void };

/**
 * Hands files dropped from Explorer to the engine. WebView2 attaches the File objects
 * to the message and the JUCE patch (patches/juce) turns them into disk paths.
 * Returns false when not available (plain browser).
 */
export function sendDroppedFiles(files: FileList, payload: { trackId?: string; time: number } | { padOf: string; note: number } | { soundOf: string }): boolean {
  const webview = (window as unknown as { chrome?: { webview?: WebView2 } }).chrome?.webview;
  if (!webview?.postMessageWithAdditionalObjects || !isConnected()) return false;
  webview.postMessageWithAdditionalObjects(JSON.stringify({ eventId: "label.drop", payload }), files);
  return true;
}

/** Subscribe to an engine event. Returns an unsubscribe function. */
export function on<E extends keyof Events>(event: E, fn: (payload: Events[E]) => void): () => void {
  const b = backend();
  if (!b) return () => {};

  const token = b.addEventListener(event, (payload) => fn(withEngineText(payload as Events[E])));
  return () => b.removeEventListener(token);
}
