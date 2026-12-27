import assert from "node:assert/strict";
import { test } from "node:test";
import { Following } from "../../ui/src/state/following.ts";

/** A view 1000 px wide that scrolls where it's told, as the page does. */
function scene(left = 0) {
  const f = new Following();
  const view = { left, width: 1000 };
  const tick = (x: number, end?: number) => {
    const to = f.tick(x, view, end);
    if (to !== null) {
      view.left = to;
      f.scrolledTo(to);
    }
    return view.left;
  };
  return { f, view, tick };
}

test("the view pages along with the playhead, and back when the song loops", () => {
  const { tick } = scene();
  assert.equal(tick(500), 0);
  assert.equal(tick(980), 956);
  assert.equal(tick(10), 0);
});

test("scrolled away, it stays: also when the song loops, or the playhead passes through", () => {
  const { f, view, tick } = scene();
  tick(500);
  view.left = 3000;
  for (const x of [510, 520, 0, 2990, 3500, 3990, 4100]) assert.equal(tick(x), 3000, `${x}`);
  assert.equal(f.away, true);
});

test("a scroll that keeps the playhead in sight still follows", () => {
  const { tick, view } = scene();
  tick(500);
  view.left = 300;
  assert.equal(tick(510), 300);
  assert.equal(tick(1290), 1266);
});

test("it follows again when asked, and when scrolled back to the playhead", () => {
  const asked = scene();
  asked.tick(500);
  asked.view.left = 3000;
  asked.tick(510);
  asked.f.again();
  assert.equal(asked.tick(520), 496);

  const back = scene();
  back.tick(500);
  back.view.left = 3000;
  back.tick(510);
  back.view.left = 100;
  back.tick(520);
  assert.equal(back.f.away, false);
  assert.equal(back.tick(1090), 1066);
});

test("it stands still under a drag, and stays there if the playhead left meanwhile", () => {
  const { f, tick } = scene(2000);
  tick(2500);
  f.hold(true);
  assert.equal(tick(2990), 2000);
  assert.equal(tick(0), 2000); // the End flag, dragged closer than the playhead: the song looped
  f.hold(false);
  assert.equal(tick(10), 2000);
});

test("a clip's editor stays put while the playhead is outside the clip", () => {
  const { f, view, tick } = scene(400);
  assert.equal(tick(-50, 5000), 400);
  assert.equal(tick(6000, 5000), 400);
  view.left = 700;
  tick(-20, 5000);
  assert.equal(f.away, true);
});
