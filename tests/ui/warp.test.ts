// Warp markers on screen (ui/src/arrange/warp.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { atOfSource, MAX_WARP_SPEED, MIN_OFFER_PX, MIN_WARP_SPEED, moveLimits, movedPoints, ownTimeAtX, sourceAt, warpOffers, warpPoints, warpSpans, xOfOwnTime } from "../../ui/src/arrange/warp.ts";

const close = (a: number, b: number) => assert.ok(Math.abs(a - b) < 1e-9, `${a} vs ${b}`);

// A 4 s file, its 1.0 s pinned to 1.5 s.
const clip = { warp: [{ source: 1, at: 1.5 }], sourceLength: 4 };

test("the points are the clip's markers between the file's fixed start and end", () => {
  assert.deepEqual(warpPoints(clip), [
    { source: 0, at: 0 },
    { source: 1, at: 1.5 },
    { source: 4, at: 4 },
  ]);
  assert.deepEqual(warpPoints({ warp: [], sourceLength: 2 }), [
    { source: 0, at: 0 },
    { source: 2, at: 2 },
  ]);
});

test("the map runs both ways, straight between markers", () => {
  const points = warpPoints(clip);
  close(sourceAt(points, 0.75), 0.5); // 2/3 speed before the marker
  close(sourceAt(points, 1.5), 1);
  close(sourceAt(points, 2.75), 2.5); // 1.2x after it
  close(atOfSource(points, 0.5), 0.75);
  close(atOfSource(points, 2.5), 2.75);
  for (const at of [0, 0.3, 1.2, 1.5, 3.1, 4]) close(atOfSource(points, sourceAt(points, at)), at);
});

test("beyond the file's ends it plays as recorded", () => {
  const points = warpPoints(clip);
  close(sourceAt(points, -0.5), -0.5);
  close(sourceAt(points, 4.5), 4.5);
});

test("on screen: own time to pixels and back, through the clip's offset and speed", () => {
  const c = { offset: 0.5, speed: 2 }; // its first 0.5 s trimmed, at double speed
  close(xOfOwnTime(c, 3, 100), 100); // own time 3 = 1.5 s of timeline, minus the 0.5 s offset
  close(ownTimeAtX(c, 100, 100), 3);
  for (const x of [0, 37, 250]) close(xOfOwnTime(c, ownTimeAtX(c, x, 80), 80), x);
});

test("a marker moves only as far as keeps both stretches between 0.25x and 4x", () => {
  assert.equal(MIN_WARP_SPEED, 0.25);
  assert.equal(MAX_WARP_SPEED, 4);
  // Markers at file 1 and 3: the first sits between 0 and the second (at 3).
  const points = warpPoints({ warp: [{ source: 1, at: 1 }, { source: 3, at: 3 }], sourceLength: 4 });
  const [lo, hi] = moveLimits(points, 0);
  close(lo, 0.25); // 1 s of file in 0.25 s: 4x
  close(hi, 2.5); // 2 s of file after it in 0.5 s: 4x
  const moved = movedPoints(points, 0, 9);
  close(moved[1].at, 2.5);
  close(movedPoints(points, 0, 1.7)[1].at, 1.7);
  assert.equal(moved[2].at, 3); // its neighbours stay
});

test("spans to draw: cut at each marker inside the range, each with the file's range it plays", () => {
  const points = warpPoints(clip);
  const spans = warpSpans(points, 0.75, 3);
  assert.equal(spans.length, 2);
  close(spans[0].atFrom, 0.75);
  close(spans[0].atTo, 1.5);
  close(spans[0].sourceFrom, 0.5);
  close(spans[0].sourceTo, 1);
  close(spans[1].sourceTo, 2.8); // own 3.0: 1 + 1.5 s at 1.2x
  assert.equal(warpSpans(points, 2, 2).length, 0);
});

// Hits found in the file, offered as warp markers (warpOffers).
test("each hit is offered where it plays now, warped, trimmed and at the clip's speed", () => {
  const plain = { warp: [], sourceLength: 4, offset: 0, speed: 1 };
  assert.deepEqual(warpOffers(plain, [0.5, 1, 2.5], 100, 400), [
    { source: 0.5, x: 50 },
    { source: 1, x: 100 },
    { source: 2.5, x: 250 },
  ]);
  // The 1.0 s pinned to 1.5 s: 0.5 s plays at 0.75 s, 2.5 s at 2.75 s.
  const warped = { warp: [{ source: 1, at: 1.5 }], sourceLength: 4, offset: 0, speed: 1 };
  const offers = warpOffers(warped, [0.5, 2.5], 100, 400);
  close(offers[0].x, 75);
  close(offers[1].x, 275);
  // Trimmed by 0.5 s at double speed: the file's 2 s plays 0.5 s into the clip.
  assert.deepEqual(warpOffers({ ...plain, offset: 0.5, speed: 2 }, [0.5, 2], 100, 400), [{ source: 2, x: 50 }]);
});

test("no hit is offered where a marker can't go or already is", () => {
  const c = { warp: [{ source: 2, at: 2 }], sourceLength: 4, offset: 0, speed: 1 };
  // The file's start and end, the marker's own moment, and beyond the clip's width.
  const offers = warpOffers(c, [0, 0.005, 1, 2, 2.005, 3.995, 4], 100, 300);
  assert.deepEqual(offers.map((o) => o.source), [1]);
  // On screen beside the marker: hidden at MIN_OFFER_PX or nearer.
  const near = 2 + (MIN_OFFER_PX - 1) / 100;
  assert.deepEqual(warpOffers(c, [near], 100, 400), []);
  assert.equal(warpOffers(c, [2 + (MIN_OFFER_PX + 1) / 100], 100, 400).length, 1);
});

test("zoomed out, hits close together on screen show as the first of them", () => {
  const c = { warp: [], sourceLength: 10, offset: 0, speed: 1 };
  // 10 px per second: hits 0.5 s apart are 5 px apart.
  assert.deepEqual(
    warpOffers(c, [1, 1.5, 2, 2.5, 3], 10, 100).map((o) => o.source),
    [1, 2, 3],
  );
  assert.equal(warpOffers(c, [1, 1.5, 2, 2.5, 3], 100, 1000).length, 5);
  assert.deepEqual(warpOffers(c, [], 100, 1000), []);
});

test("a marker with no place that keeps both stretches in range stays where it is", () => {
  // The marker at 0.5 needs 1 s of file before it in at least 0.25 s; the 2 s of file after it
  // are already squeezed into 0.2 s (10x), so no position keeps both in range: a drag leaves it put.
  const points = warpPoints({ warp: [{ source: 1, at: 0.5 }, { source: 3, at: 0.7 }], sourceLength: 4 });
  assert.deepEqual(moveLimits(points, 0), [0.5, 0.5]);
  assert.equal(movedPoints(points, 0, 0.3)[1].at, 0.5);
});

test("an empty file maps every moment to its start", () => {
  const points = warpPoints({ warp: [], sourceLength: 0 });
  assert.equal(atOfSource(points, 0), 0);
  assert.equal(atOfSource(points, 2), 0);
});
