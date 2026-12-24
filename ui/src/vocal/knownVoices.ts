// The voices chosen before on this computer, kept by the engine (daw/YourVoices). The Label Vocal
// plugin has no such list: its Choose Voice asks for a folder, as before.
import { useEffect, useSyncExternalStore } from "react";
import { send } from "../bridge/client";
import type { KnownVoice } from "../bridge/protocol";

let known: KnownVoice[] = [];
const listeners = new Set<() => void>();
const subscribe = (listener: () => void) => {
  listeners.add(listener);
  return () => void listeners.delete(listener);
};

/** Null in the Label Vocal plugin. */
export async function loadKnownVoices(): Promise<KnownVoice[] | null> {
  const r = await send({ type: "vocal.voices" });
  known = r.ok ? r.voices : [];
  listeners.forEach((listener) => listener());
  return r.ok ? known : null;
}

/** The list, looked up again when `change` does (a voice was chosen, a song opened). */
export function useKnownVoices(change: unknown): KnownVoice[] {
  useEffect(() => {
    void loadKnownVoices();
  }, [change]);
  return useSyncExternalStore(subscribe, () => known);
}
