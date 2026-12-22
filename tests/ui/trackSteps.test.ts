// Alt+Up and Alt+Down next to folders and buses (ui/src/arrange/trackOrder.ts neighbourMove),
// beyond tests/ui/trackOrder.test.ts. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { applyMove, neighbourMove, type Placed } from "../../ui/src/arrange/trackOrder.ts";

const track = (id: string, parent: string | null = null): Placed => ({ id, kind: "instrument", parent });
const folder = (id: string, collapsed = false): Placed => ({ id, kind: "folder", parent: null, collapsed });
const bus = (id: string): Placed => ({ id, kind: "bus", parent: null });
/** The order as ids, a folder's tracks in brackets: "a f[b] c". */
const layout = (all: Placed[]) =>
  all
    .filter((t) => !t.parent)
    .map((t) => (t.kind === "folder" ? `${t.id}[${all.filter((c) => c.parent === t.id).map((c) => c.id).join(" ")}]` : t.id))
    .join(" ");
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

test("a track below a collapsed folder steps over it, not into it", () => {
  const s = [track("a"), folder("f", true), track("b", "f"), track("c")];
  assert.equal(layout(press(s, "c", -1)), "a c f[b]");
  assert.equal(layout(press(s, "a", 1)), "f[b] a c");
});
