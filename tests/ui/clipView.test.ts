// Which clips the timeline draws again (ui/src/arrange/clipView.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { rowsToDraw, sameClip, visibleSlice } from "../../ui/src/arrange/clipView.ts";

const clip = { start: 10, length: 4 };
const props = { clip, preview: null, pxPerSecond: 100, viewLeft: 500, viewWidth: 1000, rowInSight: true, selected: false };

test("a clip is not drawn again when wholly in view, or out of it, when the view moves", () => {
  assert.equal(sameClip(props, { ...props, viewLeft: 600 }), true);
  assert.equal(sameClip({ ...props, viewLeft: 3000 }, { ...props, viewLeft: 9000 }), true);
  assert.equal(sameClip({ ...props, viewLeft: 0, viewWidth: 100 }, { ...props, viewLeft: 5000 }), true); // before it, then past it
});

test("a clip is drawn again when the view cuts it, comes to it or leaves it", () => {
  assert.equal(sameClip({ ...props, viewLeft: 1250 }, { ...props, viewLeft: 1251 }), false);
  assert.equal(sameClip({ ...props, viewLeft: 3000 }, props), false);
  assert.equal(sameClip(props, { ...props, viewLeft: 3000 }), false);
});

test("a clip is drawn again when it changed, wherever it is", () => {
  const away = { ...props, viewLeft: 9000 };
  assert.equal(sameClip(away, { ...away, clip: { ...clip } }), false);
  assert.equal(sameClip(away, { ...away, selected: true }), false);
  assert.equal(sameClip(away, { ...away, pxPerSecond: 101 }), false);
  assert.equal(sameClip(away, { ...away, preview: { start: 11, length: 4 } }), false);
  assert.equal(sameClip(away, { ...away, vocalView: "v2" } as typeof away), false);
});

test("a clip whose row is out of sight is only drawn again when it changes", () => {
  const hidden = { ...props, rowInSight: false };
  assert.equal(sameClip(hidden, { ...hidden, viewLeft: 1251 }), true); // the view would cut it
  assert.equal(sameClip(hidden, { ...hidden, clip: { ...clip } }), false);
  assert.equal(sameClip(hidden, props), false);
});

test("the rows drawn are more than those in sight, and change in steps", () => {
  for (let top = 0; top < 2000; top += 7) {
    const rows = rowsToDraw(top, 640);
    assert.ok(rows.top <= top - 149 && rows.bottom >= top + 640 + 149, `${top}: ${rows.top} to ${rows.bottom}`);
  }
  assert.ok(new Set(Array.from({ length: 300 }, (_, top) => rowsToDraw(top, 640).top)).size <= 2);
});

test("a dragged clip counts where the drag shows it", () => {
  const dragged = { ...props, preview: { start: 90, length: 4 } };
  assert.equal(sameClip(dragged, { ...dragged, viewLeft: 600 }), true);
  assert.ok(visibleSlice(9000, 400, 500, 1000).to < 0);
});
