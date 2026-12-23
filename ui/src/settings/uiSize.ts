// How large everything in the window is drawn. Label keeps the choice and zooms the web view
// (engine/daw/UiSize.h); the page has only the choice and the sizes to pick from.
import { useSyncExternalStore } from "react";
import { send } from "../bridge/client";

export const UI_SIZES = [80, 90, 100, 110, 125, 150, 175, 200] as const;

type State = {
  chosen: number;
  /** What is drawn: less than chosen in a window too small for it. */
  shown: number;
};
let state: State = { chosen: 100, shown: 100 };
const listeners = new Set<() => void>();

const setState = (next: State) => {
  state = next;
  listeners.forEach((l) => l());
};

/** The size Label started with (main.tsx, from the page's initialisation data). */
export function startWithUiSize(percent: unknown) {
  if (typeof percent === "number" && percent > 0) setState({ chosen: percent, shown: percent });
}

export async function setUiSize(percent: number) {
  const reply = await send({ type: "ui.setSize", percent });
  if (reply.ok) setState({ chosen: reply.percent, shown: reply.shown });
  return reply;
}

/** Asks what is shown now (it changes with the window). */
export async function refreshUiSize() {
  const reply = await send({ type: "ui.getSize" });
  if (reply.ok) setState({ chosen: reply.percent, shown: reply.shown });
}

/** The next size up (1) or down (-1) from `from`, or the same at the ends. */
export function nextUiSize(from: number, direction: 1 | -1): number {
  const sizes = direction > 0 ? UI_SIZES : [...UI_SIZES].reverse();
  return sizes.find((s) => (s - from) * direction > 0) ?? from;
}

export const stepUiSize = (direction: 1 | -1) => setUiSize(nextUiSize(state.chosen, direction));

export function useUiSize(): State {
  return useSyncExternalStore(
    (l) => {
      listeners.add(l);
      return () => listeners.delete(l);
    },
    () => state,
  );
}
