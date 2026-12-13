// A MIDI clip's take menu (ui/src/arrange/midiTakes.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { takeMenuItems, type TakeCommand } from "../../ui/src/arrange/midiTakes.ts";

const labels = (items: ReturnType<typeof takeMenuItems>) => items.map((i) => ("separator" in i ? "---" : `${i.label}${i.checked ? " ✓" : ""}`));

test("lists every take from 1, the playing one checked, then delete and keep", () => {
  const items = takeMenuItems({ count: 3, current: 1 }, () => {});
  assert.deepEqual(labels(items), ["Take 1", "Take 2 ✓", "Take 3", "---", "Delete Take 2", "Keep Only This Take"]);
});

test("each entry sends its command with the 0-based take", () => {
  const sent: TakeCommand[] = [];
  const items = takeMenuItems({ count: 2, current: 1 }, (c) => sent.push(c));
  for (const item of items) if (!("separator" in item)) item.onSelect();
  assert.deepEqual(sent, [
    { type: "clip.selectTake", take: 0 },
    { type: "clip.selectTake", take: 1 },
    { type: "clip.deleteTake", take: 1 },
    { type: "clip.keepTake" },
  ]);
});
