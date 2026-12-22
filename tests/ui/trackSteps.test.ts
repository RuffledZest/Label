// Alt+Up and Alt+Down next to folders and buses (ui/src/arrange/trackOrder.ts neighbourMove),
// beyond tests/ui/trackOrder.test.ts. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { applyMove, neighbourMove, type Placed } from "../../ui/src/arrange/trackOrder.ts";

const track = (id: string, parent: string | null = null): Placed => ({ id, kind: "instrument", parent });
const folder = (id: string, collapsed = false): Placed => ({ id, kind: "folder", parent: null, collapsed });
const bus = (id: string): Placed => ({ id, kind: "bus", parent: null });
/** The order as ids, a folder's tracks in brackets right after it: "a f[b] c". A folder's track
    that isn't next to its folder shows outside the brackets, so a folder that left its tracks
    behind reads differently. */
const layout = (all: Placed[]) => {
  let out = "";
  let open: string | null = null;
  for (const t of all) {
    if (open && t.parent !== open) {
      out += "]";
      open = null;
    }
    if (t.kind === "folder") {
      out += `${out ? " " : ""}${t.id}[`;
      open = t.id;
    } else out += `${out && !out.endsWith("[") ? " " : ""}${t.id}`;
  }
  return open ? out + "]" : out;
};
const press = (all: Placed[], id: string, direction: -1 | 1) => {
  const move = neighbourMove(all, id, direction);
  return move ? applyMove(all, id, move) : all;
};

test("a folder one place from the end steps down to the very end, with its tracks", () => {
  const s = [track("a"), folder("f"), track("b", "f"), track("c")];
  assert.deepEqual(neighbourMove(s, "f", 1), { before: "" });
  assert.equal(layout(press(s, "f", 1)), "a c f[b]");
});

test("a bus steps over a whole folder, never into it", () => {
  const s = [bus("reverb"), folder("f"), track("a", "f"), track("b", "f"), track("c")];
  assert.equal(layout(press(s, "reverb", 1)), "f[a b] reverb c");
  assert.equal(layout(press(press(s, "reverb", 1), "reverb", -1)), "reverb f[a b] c");
  assert.equal(layout(press(s, "reverb", -1)), layout(s)); // already at the top
});

test("a folder's last track steps out below it, even when another folder follows", () => {
  const s = [folder("f"), track("a", "f"), folder("g"), track("b", "g")];
  assert.deepEqual(neighbourMove(s, "a", 1), { before: "g" });
  assert.equal(layout(press(s, "a", 1)), "f[] a g[b]");
  // And from there, down again: into the next folder, first.
  assert.equal(layout(press(press(s, "a", 1), "a", 1)), "f[] g[a b]");
});

test("a bus steps over a collapsed folder too, and its hidden tracks go with the folder", () => {
  const s = [bus("reverb"), folder("f", true), track("a", "f"), track("b", "f"), track("c")];
  const moved = press(s, "reverb", 1);
  assert.equal(layout(moved), "f[a b] reverb c");
  assert.deepEqual(moved.map((t) => t.id), ["f", "a", "b", "reverb", "c"]);
});
