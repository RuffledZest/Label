// The undo history panel's rows (ui/src/history/history.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { historyRows } from "../../ui/src/history/history.ts";

const show = (rows: ReturnType<typeof historyRows>) => rows.map((r) => `${r.name}:${r.steps}:${r.state}`);
const targets = (rows: ReturnType<typeof historyRows>) => rows.map((r) => r.to);

test("a fresh song: only its start, which is where it is", () => {
  assert.deepEqual(show(historyRows({ undo: [], redo: [], earlier: 0 })), ["Song opened:0:current"]);
});

test("steps done and undone: each row says how far to jump to it", () => {
  const rows = historyRows({ undo: ["Add Track", "Move Clip", "Delete Note"], redo: ["Rename", "Mute"], earlier: 0 });
  assert.deepEqual(show(rows), [
    "Song opened:-3:done",
    "Add Track:-2:done",
    "Move Clip:-1:done",
    "Delete Note:0:current",
    "Rename:1:undone",
    "Mute:2:undone",
  ]);
  // Where each click goes, counted from the start: the same however many clicks come before it.
  assert.deepEqual(targets(rows), [0, 1, 2, 3, 4, 5]);
});

test("everything undone: the start is current, every step can be redone", () => {
  assert.deepEqual(show(historyRows({ undo: [], redo: ["Add Track", "Move Clip"], earlier: 0 })), [
    "Song opened:0:current",
    "Add Track:1:undone",
    "Move Clip:2:undone",
  ]);
});

test("a long history: going back to the start undoes the steps not listed too", () => {
  const rows = historyRows({ undo: ["A", "B"], redo: [], earlier: 250 });
  assert.equal(rows[0].steps, -252);
  assert.equal(rows[2].state, "current");
  assert.deepEqual(targets(rows), [0, 251, 252]);
});
