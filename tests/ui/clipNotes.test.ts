// How a MIDI or vocal clip's notes are drawn on the timeline (drawNotes in
// ui/src/arrange/notes.ts), against a stand-in canvas that records what it's asked to draw.
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import type { Note } from "../../ui/src/bridge/protocol.ts";

(globalThis as { window?: unknown }).window = { devicePixelRatio: 1 };
const { drawNotes } = await import("../../ui/src/arrange/notes.ts");

type Rect = { x: number; y: number; w: number; h: number };
type Text = { text: string; x: number; y: number };

/** A canvas of a CSS size; `rects` and `texts` hold what was drawn since the last clear. */
function fakeCanvas(clientWidth: number, clientHeight: number) {
  const rects: Rect[] = [];
  const texts: Text[] = [];
  let cleared = 0;
  const ctx = {
    fillStyle: "",
    font: "",
    textBaseline: "",
    clearRect() { cleared++; rects.length = 0; texts.length = 0; },
    fillRect(x: number, y: number, w: number, h: number) { rects.push({ x, y, w, h }); },
    fillText(text: string, x: number, y: number) { texts.push({ text, x, y }); },
    save() {}, restore() {}, beginPath() {}, rect() {}, clip() {},
  };
  const canvas = { clientWidth, clientHeight, width: 0, height: 0, getContext: () => ctx };
  return { canvas: canvas as unknown as HTMLCanvasElement, rects, texts, ctx, cleared: () => cleared };
}

const note = (pitch: number, start: number, length: number, lyric?: string): Note => ({ pitch, start, length, velocity: 100, lyric });
// One beat a second, 10 px a second, from the clip's start.
const plain = { toSeconds: (beat: number) => beat, pxPerSecond: 10, fromPx: 0 };

test("the canvas is sized to its box and cleared, even with no notes", () => {
  const c = fakeCanvas(200, 48);
  drawNotes(c.canvas, [], plain);
  assert.equal(c.canvas.width, 200);
  assert.equal(c.canvas.height, 48);
  assert.equal(c.cleared(), 1);
  assert.equal(c.rects.length, 0);
});

test("on a high-density screen the canvas has device pixels", () => {
  (globalThis as { window: { devicePixelRatio: number } }).window.devicePixelRatio = 2;
  try {
    const c = fakeCanvas(100, 30);
    drawNotes(c.canvas, [note(60, 0, 1)], plain);
    assert.equal(c.canvas.width, 200);
    assert.equal(c.canvas.height, 60);
    // 1 s at 10 px/s, in device pixels, less one device pixel of gap.
    assert.deepEqual([c.rects[0].x, c.rects[0].w], [0, 18]);
  } finally {
    (globalThis as { window: { devicePixelRatio: number } }).window.devicePixelRatio = 1;
  }
});

test("a note's bar starts at its time and is one pixel shorter than its length", () => {
  const c = fakeCanvas(200, 26);
  drawNotes(c.canvas, [note(60, 2, 3)], plain);
  assert.equal(c.rects.length, 1);
  assert.equal(c.rects[0].x, 20);
  assert.equal(c.rects[0].w, 29);
});

test("notes follow the clip's tempo map and the scroll position", () => {
  const c = fakeCanvas(200, 26);
  // Two beats a second; the view starts 5 px into the clip.
  drawNotes(c.canvas, [note(60, 4, 2)], { toSeconds: (b) => b / 2, pxPerSecond: 10, fromPx: 5 });
  assert.equal(c.rects[0].x, 15);
  assert.equal(c.rects[0].w, 9);
});
