import type { HarmonyPart } from "../bridge/protocol";

/** Which track "Add Harmony…" was chosen for: its header's menu or the command finder asks, and the
    window draws the dialog (HarmonyDialog). */
let asked: string | null = null;
const listeners = new Set<() => void>();

export function askForHarmony(trackId: string | null) {
  asked = trackId;
  listeners.forEach((l) => l());
}

export const harmonyAsked = {
  subscribe(listener: () => void) {
    listeners.add(listener);
    return () => {
      listeners.delete(listener);
    };
  },
  current: () => asked,
};

/** The parts, as the engine has them (daw/Harmony parts()). */
export const HARMONY_PARTS: HarmonyPart[] = ["thirdAbove", "thirdBelow", "fifthAbove", "sixthBelow", "octaveAbove", "octaveBelow", "double"];
