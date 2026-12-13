import type { UndoHistory } from "../bridge/protocol";

export type HistoryRow = {
  /** What the row says ("Song opened" for the start). */
  name: string;
  /** Steps to undo (< 0) or redo (> 0) to get here; 0 for where the song is now. */
  steps: number;
  /** The steps done once here, counted from the song's start: where a click goes. A click sends
      this, not `steps`, so a second click that arrives before the list updates goes nowhere new. */
  to: number;
  /** "done": in the song now; "current": the latest step in it; "undone": can be redone. */
  state: "done" | "current" | "undone";
};

/** The undo history panel's rows, oldest first: the song as opened, every step done, then the
    undone ones that can still be redone. Clicking a row goes back or forward to it. */
export function historyRows(history: UndoHistory): HistoryRow[] {
  const done = history.undo.length;
  const now = history.earlier + done;
  const rows: HistoryRow[] = [{ name: "Song opened", steps: -now, to: 0, state: now === 0 ? "current" : "done" }];
  history.undo.forEach((name, i) => rows.push({ name, steps: i + 1 - done, to: history.earlier + i + 1, state: i + 1 === done ? "current" : "done" }));
  history.redo.forEach((name, i) => rows.push({ name, steps: i + 1, to: now + i + 1, state: "undone" }));
  return rows;
}
