// Zoom requests and fitting the song to the view (ui/src/arrange/zoom.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { fitZoom, onZoomRequest, requestZoom, ZOOM_STEP, type ZoomRequest } from "../../ui/src/arrange/zoom.ts";

const close = (a: number, b: number) => assert.ok(Math.abs(a - b) < 1e-9, `${a} vs ${b}`);

test("a request reaches every handler, in order", () => {
  const got: ZoomRequest[] = [];
  const other: ZoomRequest[] = [];
  const stop = onZoomRequest((kind) => got.push(kind));
  const stopOther = onZoomRequest((kind) => other.push(kind));
  requestZoom("in");
  requestZoom("out");
  requestZoom("fit");
  stop();
  stopOther();
  assert.deepEqual(got, ["in", "out", "fit"]);
  assert.deepEqual(other, ["in", "out", "fit"]);
});

test("a handler hears nothing once its cleanup has run", () => {
  const got: ZoomRequest[] = [];
  const stop = onZoomRequest((kind) => got.push(kind));
  requestZoom("in");
  stop();
  requestZoom("out");
  assert.deepEqual(got, ["in"]);
});

test("each zoom step doubles or halves the view", () => {
  assert.equal(ZOOM_STEP, 2);
});

test("fit shows the whole song with a little room after it", () => {
  close(fitZoom(100, 1040, 8, 1200), 10); // 100 s plus 4% in 1040 px
  close(fitZoom(100, 1040, 8, 1200) * 100, 1000); // the song ends 40 px before the edge
});

test("a song shorter than 4 s is fitted as 4 s", () => {
  close(fitZoom(1, 416, 8, 1200), 100);
  close(fitZoom(0, 416, 8, 1200), 100);
});

test("fit stays inside the zoom range", () => {
  assert.equal(fitZoom(10_000, 1000, 8, 1200), 8); // a long song in a narrow view
  assert.equal(fitZoom(4, 100_000, 8, 1200), 1200); // a short song in a very wide view
});

test("a view with no width yet still gives a usable zoom", () => {
  assert.equal(fitZoom(100, 0, 8, 1200), 8);
  assert.equal(fitZoom(100, -50, 8, 1200), 8);
});
