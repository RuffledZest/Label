// Waveform overviews (ui/src/arrange/peaks.ts): drawing a stretch of the engine's peaks across a
// canvas, and loading its peak files. Run: node --test tests/ui
import "./hooks/ts-resolve.ts"; // peaks.ts imports ../settings/system without an extension
import { test } from "node:test";
import assert from "node:assert/strict";

(globalThis as { window?: unknown }).window = { devicePixelRatio: 1 };
const { drawPeaks, drawPeaksSpan, loadPeaks, prepareCanvas } = await import("../../ui/src/arrange/peaks.ts");
type Peaks = Parameters<typeof drawPeaks>[1];

type Rect = { x: number; y: number; w: number; h: number };

function fakeCanvas(clientWidth: number, clientHeight: number) {
  const rects: Rect[] = [];
  let clears = 0;
  const canvas = { clientWidth, clientHeight, width: clientWidth, height: clientHeight } as { clientWidth: number; clientHeight: number; width: number; height: number; getContext?: () => unknown };
  const ctx = {
    canvas,
    fillStyle: "",
    clearRect() { clears++; rects.length = 0; },
    fillRect(x: number, y: number, w: number, h: number) { rects.push({ x, y, w, h }); },
  };
  canvas.getContext = () => ctx;
  return { canvas: canvas as unknown as HTMLCanvasElement, ctx: ctx as unknown as CanvasRenderingContext2D, rects, clears: () => clears };
}

/** Peaks of `bins` bins, 100 a second (sample rate 100, one sample a bin): bin b's min/max given. */
const peaksOf = (pairs: [number, number][]): Peaks => ({
  sampleRate: 100,
  samplesPerBin: 1,
  bins: pairs.length,
  data: new Float32Array(pairs.flat()),
});

test("a canvas is sized to its box in device pixels and cleared", () => {
  const c = fakeCanvas(120, 40);
  c.canvas.width = 0;
  c.canvas.height = 0;
  prepareCanvas(c.canvas);
  assert.deepEqual([c.canvas.width, c.canvas.height, c.clears()], [120, 40, 1]);
  (globalThis as { window: { devicePixelRatio: number } }).window.devicePixelRatio = 2;
  try {
    prepareCanvas(c.canvas);
    assert.deepEqual([c.canvas.width, c.canvas.height, c.clears()], [240, 80, 2]);
  } finally {
    (globalThis as { window: { devicePixelRatio: number } }).window.devicePixelRatio = 1;
  }
});

test("each pixel column draws the min and max of the bins it covers", () => {
  const c = fakeCanvas(2, 100);
  // Four bins over two columns: column 0 covers bins 0-1, column 1 bins 2-3.
  drawPeaks(c.canvas, peaksOf([[-0.25, 0.125], [-0.125, 0.5], [0, 0], [-1, 0.25]]), 0, 0.04, "white");
  assert.deepEqual(c.rects, [
    { x: 0, y: 50 - 0.5 * 50, w: 1, h: (0.5 + 0.25) * 50 },
    { x: 1, y: 50 - 0.25 * 50, w: 1, h: (0.25 + 1) * 50 },
  ]);
});

test("silence still draws a one-pixel line through the middle", () => {
  const c = fakeCanvas(1, 100);
  drawPeaks(c.canvas, peaksOf([[0, 0]]), 0, 0.01, "white");
  assert.deepEqual(c.rects, [{ x: 0, y: 50, w: 1, h: 1 }]);
});

test("clip gain scales the drawing, and a clipped peak stops at the edge", () => {
  const c = fakeCanvas(1, 100);
  drawPeaks(c.canvas, peaksOf([[-0.5, 0.5]]), 0, 0.01, "white", 3);
  assert.deepEqual(c.rects, [{ x: 0, y: 0, w: 1, h: 100 }]);
  const half = fakeCanvas(1, 100);
  drawPeaks(half.canvas, peaksOf([[-0.5, 0.5]]), 0, 0.01, "white", 0.5);
  assert.deepEqual(half.rects, [{ x: 0, y: 37.5, w: 1, h: 25 }]);
});

test("a span draws only between its two columns, from its start time", () => {
  const c = fakeCanvas(10, 100);
  // Bins 0..9 with max = bin/10; from 0.05 s, columns 2..4 show bins 5, 6, 7.
  const p = peaksOf(Array.from({ length: 10 }, (_, b) => [0, b / 16] as [number, number]));
  drawPeaksSpan(c.ctx, p, 0.05, 0.08, 2, 5, "white");
  assert.deepEqual(c.rects.map((r) => r.x), [2, 3, 4]);
  assert.deepEqual(c.rects.map((r) => r.y), [50 - (5 / 16) * 50, 50 - (6 / 16) * 50, 50 - (7 / 16) * 50]);
});

test("a span stops at the canvas edge and at the end of the peaks", () => {
  const sound = Array.from({ length: 8 }, () => [-0.5, 0.5] as [number, number]);
  const edge = fakeCanvas(4, 100);
  // 8 columns asked for, one bin each, but the canvas is 4 wide.
  drawPeaksSpan(edge.ctx, peaksOf(sound), 0, 0.08, 0, 8, "white");
  assert.deepEqual(edge.rects.map((r) => r.x), [0, 1, 2, 3]);
  const end = fakeCanvas(8, 100);
  // 8 columns on an 8-wide canvas, but only 2 bins: columns 0 and 1.
  drawPeaksSpan(end.ctx, peaksOf(sound.slice(0, 2)), 0, 0.08, 0, 8, "white");
  assert.deepEqual(end.rects.map((r) => r.x), [0, 1]);
});

test("a span before the audio starts draws nothing there", () => {
  const c = fakeCanvas(4, 100);
  drawPeaksSpan(c.ctx, peaksOf([[-0.5, 0.5], [-0.5, 0.5]]), -0.02, 0.02, 0, 4, "white");
  assert.deepEqual(c.rects.map((r) => r.x), [2, 3]);
});

test("an empty or backwards span draws nothing", () => {
  const c = fakeCanvas(4, 100);
  drawPeaksSpan(c.ctx, peaksOf([[-0.5, 0.5]]), 0, 0.01, 3, 3, "white");
  drawPeaksSpan(c.ctx, peaksOf([[-0.5, 0.5]]), 0, 0.01, 3, 1, "white");
  assert.equal(c.rects.length, 0);
});

// ---- Loading ------------------------------------------------------------------------------

const { backend } = await import("../../ui/src/settings/system.ts");

/** Stands in for fetch: answers each URL from `files` (missing: 404), and counts calls. */
function serve(files: Record<string, number[] | "error">) {
  const calls: string[] = [];
  globalThis.fetch = (async (url: string) => {
    calls.push(url);
    const file = files[url];
    if (file === "error") throw new Error("connection refused");
    if (!file) return { ok: false, arrayBuffer: async () => new ArrayBuffer(0) };
    return { ok: true, arrayBuffer: async () => new Float32Array(file).buffer };
  }) as typeof fetch;
  return calls;
}
const url = (key: string) => `${backend}peaks/${key}.bin`;

test("a peak file is read from the engine's address: format 1, then its header and min/max pairs", async () => {
  const calls = serve({ [url("a")]: [1, 48000, 256, 2, -0.5, 0.5, -0.25, 0.75] });
  const p = await loadPeaks("a");
  assert.deepEqual(calls, [url("a")]);
  assert.deepEqual({ ...p, data: Array.from(p!.data) }, { sampleRate: 48000, samplesPerBin: 256, bins: 2, data: [-0.5, 0.5, -0.25, 0.75] });
});

test("a file in another format, a missing one or a failed fetch gives no peaks", async () => {
  serve({ [url("v2")]: [2, 48000, 256, 1, -1, 1], [url("err")]: "error" });
  assert.equal(await loadPeaks("v2"), null);
  assert.equal(await loadPeaks("missing"), null);
  assert.equal(await loadPeaks("err"), null);
});

test("peaks are fetched once per key; a failure is tried again next time", async () => {
  const calls = serve({ [url("b")]: [1, 100, 1, 1, -1, 1] });
  const first = loadPeaks("b");
  assert.equal(loadPeaks("b"), first);
  await first;
  await loadPeaks("b");
  assert.equal(calls.length, 1);

  // "c" isn't there yet: the next load (once the engine says it's ready) fetches again.
  assert.equal(await loadPeaks("c"), null);
  await new Promise((r) => setTimeout(r, 0));
  serve({ [url("c")]: [1, 100, 1, 1, -1, 1] });
  assert.notEqual(await loadPeaks("c"), null);
});
