import { useSyncExternalStore } from "react";
import { send } from "../bridge/client";
import "./voicePicture.css";

// Asked for once per voice while the window is open; null: it has none.
const pictures = new Map<string, string | null>();
const asked = new Set<string>();
const listeners = new Set<() => void>();
const subscribe = (listener: () => void) => {
  listeners.add(listener);
  return () => void listeners.delete(listener);
};

function ask(path: string) {
  if (asked.has(path)) return;
  asked.add(path);
  void send({ type: "voice.picture", path }).then((r) => {
    pictures.set(path, r.ok ? r.picture : null);
    listeners.forEach((listener) => listener());
  });
}

/** A voice's own picture, small, beside its name. Without one: the name's first letter in a list, where the
    names should line up (`letter`), else nothing. */
export function VoicePicture({ path, letter }: { path: string; letter?: string }) {
  const picture = useSyncExternalStore(
    (listener) => {
      ask(path);
      return subscribe(listener);
    },
    () => pictures.get(path) ?? null,
  );
  if (picture) return <img className="voice-picture" src={picture} alt="" draggable={false} />;
  return letter ? (
    <span className="voice-picture" data-letter={[...letter][0]?.toUpperCase()} aria-hidden="true" />
  ) : null;
}
