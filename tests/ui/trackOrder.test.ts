// Track order, colour and folders (ui/src/arrange/trackOrder.ts; arranging step 4): where a dragged
// header lands, Alt+Up/Down (stepping into and out of folders), what a move does to the list, and
// the colour list, which must match the engine's (engine/daw/TrackOrder.cpp).
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { TRACK_COLOURS, applyMove, dropTarget, neighbourMove, stays, visibleTracks, type Placed } from "../../ui/src/arrange/trackOrder.ts";

const track = (id: string, parent: string | null = null): Placed => ({ id, kind: "instrument", parent });
const folder = (id: string, collapsed = false): Placed => ({ id, kind: "folder", parent: null, collapsed });
/** "drums [bass keys] vox": a folder's tracks in brackets after its name. */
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

// ---- A flat song: Drums 0-80, Bass 80-200 (an automation lane open), Keys 200-280 ----------------
const flat = [track("drums"), track("bass"), track("keys")];
const rows = [
  { ...flat[0], top: 0, bottom: 80 },
  { ...flat[1], top: 80, bottom: 200 },
  { ...flat[2], top: 200, bottom: 280 },
];

test("a dragged header goes in front of the track whose middle it is above", () => {
  assert.deepEqual(dropTarget(rows, 10, "keys"), { before: "drums", lineY: 0 });
  assert.deepEqual(dropTarget(rows, 130, "keys"), { before: "bass", lineY: 80 });
  assert.deepEqual(dropTarget(rows, 150, "drums"), { before: "keys", lineY: 200 });
  assert.deepEqual(dropTarget(rows, 260, "drums"), { before: "", lineY: 280 });
  assert.deepEqual(dropTarget(rows, 900, "bass"), { before: "", lineY: 280 });
});

test("a drop that leaves the order as it is is no move", () => {
  assert.equal(dropTarget(rows, 10, "drums"), null);
  assert.equal(dropTarget(rows, 130, "drums"), null);
  assert.equal(dropTarget(rows, 260, "keys"), null);
  assert.equal(dropTarget([], 10, "drums"), null);
});

test("Alt+Up and Alt+Down move one place, and stop at the ends", () => {
  assert.equal(layout(press(flat, "bass", -1)), "bass drums keys");
  assert.equal(neighbourMove(flat, "drums", -1), null);
  assert.equal(layout(press(flat, "drums", 1)), "bass drums keys");
  assert.equal(layout(press(flat, "bass", 1)), "drums keys bass");
  assert.equal(neighbourMove(flat, "keys", 1), null);
  assert.equal(neighbourMove(flat, "nope", -1), null);
});

// ---- Folders --------------------------------------------------------------------------------------
const song = [track("drums"), folder("rhythm"), track("bass", "rhythm"), track("keys", "rhythm"), track("vox")];

test("applyMove: into a folder, out of it, and a folder with its tracks", () => {
  assert.equal(layout(song), "drums rhythm[bass keys] vox");
  assert.equal(layout(applyMove(song, "vox", { before: "keys" })), "drums rhythm[bass vox keys]");
  assert.equal(layout(applyMove(song, "drums", { before: "", into: "rhythm" })), "rhythm[bass keys drums] vox");
  assert.equal(layout(applyMove(song, "bass", { before: "" })), "drums rhythm[keys] vox bass");
  assert.equal(layout(applyMove(song, "keys", { before: "drums" })), "keys drums rhythm[bass] vox");
  assert.equal(layout(applyMove(song, "rhythm", { before: "drums" })), "rhythm[bass keys] drums vox");
  assert.equal(layout(applyMove(song, "rhythm", { before: "" })), "drums vox rhythm[bass keys]");
});

test("applyMove refuses what the engine refuses: folders and buses into folders", () => {
  const withBus = [...song, folder("empty"), { id: "reverb", kind: "bus", parent: null }];
  assert.equal(stays(withBus, "rhythm", { before: "", into: "empty" }), true);
  assert.equal(stays(withBus, "rhythm", { before: "keys" }), true);
  assert.equal(stays(withBus, "reverb", { before: "bass" }), true);
  assert.equal(stays(withBus, "reverb", { before: "", into: "empty" }), true);
  assert.equal(stays(withBus, "vox", { before: "", into: "empty" }), false);
});

test("Alt+Up/Down step into a folder and out of it", () => {
  // Vox up: into the folder, last; again: above Keys; then Bass; then out above the folder.
  let s = press(song, "vox", -1);
  assert.equal(layout(s), "drums rhythm[bass keys vox]");
  s = press(s, "vox", -1);
  assert.equal(layout(s), "drums rhythm[bass vox keys]");
  s = press(s, "vox", -1);
  assert.equal(layout(s), "drums rhythm[vox bass keys]");
  s = press(s, "vox", -1);
  assert.equal(layout(s), "drums vox rhythm[bass keys]");
  // Drums down: over Vox, then into the folder, first.
  s = press(s, "drums", 1);
  assert.equal(layout(s), "vox drums rhythm[bass keys]");
  s = press(s, "drums", 1);
  assert.equal(layout(s), "vox rhythm[drums bass keys]");
  // Keys down: out below the folder (and it is the last there: the end of the song).
  s = press(s, "keys", 1);
  assert.equal(layout(s), "vox rhythm[drums bass] keys");
  // The last folder's last track goes out to the end.
  const last = [track("a"), folder("f"), track("b", "f")];
  assert.equal(layout(press(last, "b", 1)), "a f[] b");
  assert.equal(layout(press(press(last, "b", 1), "b", -1)), "a f[b]"); // back into the empty folder
});

test("a collapsed folder is stepped over, and its tracks are hidden", () => {
  const closed = [track("drums"), folder("rhythm", true), track("bass", "rhythm"), track("keys", "rhythm"), track("vox")];
  assert.deepEqual(visibleTracks(closed).map((t) => t.id), ["drums", "rhythm", "vox"]);
  assert.equal(layout(press(closed, "drums", 1)), "rhythm[bass keys] drums vox");
  assert.equal(layout(press(closed, "vox", -1)), "drums vox rhythm[bass keys]");
});

test("folders and buses move by whole top-level items", () => {
  assert.equal(layout(press(song, "rhythm", -1)), "rhythm[bass keys] drums vox");
  assert.equal(layout(press(song, "rhythm", 1)), "drums vox rhythm[bass keys]");
  assert.equal(neighbourMove(song, "rhythm", 1) !== null && neighbourMove(press(song, "rhythm", 1), "rhythm", 1), null);
});

test("dragging onto an open folder's lower half puts the track at the folder's top", () => {
  // Rows: drums 0-80, rhythm 80-160, bass 160-240, keys 240-320, vox 320-400.
  const r = song.map((t, i) => ({ ...t, top: i * 80, bottom: (i + 1) * 80 }));
  assert.deepEqual(dropTarget(r, 130, "vox", song), { before: "bass", lineY: 160 });
  assert.deepEqual(dropTarget(r, 90, "vox", song), { before: "rhythm", lineY: 80 });
  assert.deepEqual(dropTarget(r, 250, "vox", song), { before: "keys", lineY: 240 }); // between its tracks
  // A folder lands only between top-level items: over its own tracks it stays, over Vox's top half before Vox.
  assert.equal(dropTarget(r, 250, "rhythm", song), null);
  assert.deepEqual(dropTarget(r, 10, "rhythm", song), { before: "drums", lineY: 0 });
  // An empty open folder: its lower half drops into it.
  const empty = [track("a"), folder("f"), track("b")];
  const er = empty.map((t, i) => ({ ...t, top: i * 80, bottom: (i + 1) * 80 }));
  assert.deepEqual(dropTarget(er, 130, "a", empty), { before: "", into: "f", lineY: 160 });
  // The folder is the last row: its lower half still drops into it; below every row, the end.
  const lastFolder = [track("a"), track("b"), folder("f")];
  const lr = lastFolder.map((t, i) => ({ ...t, top: i * 80, bottom: (i + 1) * 80 }));
  assert.deepEqual(dropTarget(lr, 220, "a", lastFolder), { before: "", into: "f", lineY: 240 });
  assert.deepEqual(dropTarget(lr, 300, "a", lastFolder), { before: "", lineY: 240 });
  // Over the lower half of the last folder's last track: into that folder, last.
  assert.deepEqual(dropTarget(r, 380, "drums", song), { before: "", lineY: 400 }); // vox is top-level
  const tail = [track("a"), folder("f"), track("b", "f"), track("c", "f")];
  const tr = tail.map((t, i) => ({ ...t, top: i * 80, bottom: (i + 1) * 80 }));
  assert.deepEqual(dropTarget(tr, 300, "a", tail), { before: "", into: "f", lineY: 320 });
  assert.deepEqual(dropTarget(tr, 400, "a", tail), { before: "", lineY: 320 });
});

test("the colours match the engine's list", () => {
  const here = path.dirname(fileURLToPath(import.meta.url));
  const cpp = fs.readFileSync(path.join(here, "..", "..", "engine", "daw", "TrackOrder.cpp"), "utf8");
  const engine = [...cpp.matchAll(/"(#[0-9a-f]{6})"/g)].map((m) => m[1]);
  assert.deepEqual(TRACK_COLOURS.map((c) => c.colour), engine);
  assert.equal(new Set(TRACK_COLOURS.map((c) => c.name)).size, TRACK_COLOURS.length);
});

test("unknown tracks and anchors change nothing", () => {
  assert.equal(applyMove(flat, "nope", { before: "" }), flat);
  assert.equal(applyMove(flat, "bass", { before: "nope" }), flat);
  assert.equal(neighbourMove(flat, "nope", -1), null);
  assert.equal(dropTarget(rows, 100, "nope"), null);
  assert.equal(dropTarget([], 100, "bass", flat), null);
});

test("a track inside a collapsed folder has no Alt+Up/Down move (it isn't shown)", () => {
  const closed = [track("drums"), folder("rhythm", true), track("bass", "rhythm"), track("vox")];
  assert.equal(neighbourMove(closed, "bass", -1), null);
  assert.equal(neighbourMove(closed, "bass", 1), null);
});

test("a folder at either end can't step past it; stepping up takes its tracks along", () => {
  const s = [folder("f"), track("a", "f"), track("b"), folder("g"), track("c", "g")];
  assert.equal(neighbourMove(s, "f", -1), null);
  assert.equal(neighbourMove(s, "g", 1), null);
  assert.equal(layout(press(s, "g", -1)), "f[a] g[c] b");
});

test("Alt+Down steps into an empty open folder, and moves the last folder's second-last track to that folder's end", () => {
  const empty = [track("a"), folder("f"), track("b")];
  assert.equal(layout(press(empty, "a", 1)), "f[a] b");
  const ends = [track("x"), folder("f"), track("a", "f"), track("b", "f")];
  assert.equal(layout(press(ends, "a", 1)), "x f[b a]");
});
