// What tells the meters whether they are in sight (ui/src/components/onScreen.ts): one IntersectionObserver
// for every element watched, each told when its element comes into sight or leaves it, and nothing more
// after it stops. Node has no IntersectionObserver, so a stand-in records what is observed and lets the
// test say what is in sight. Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";

type Entry = { target: object; isIntersecting: boolean };
const made: FakeObserver[] = [];
class FakeObserver {
  watched = new Set<object>();
  report: (entries: Entry[]) => void;
  constructor(report: (entries: Entry[]) => void) {
    this.report = report;
    made.push(this);
  }
  observe(target: object) {
    this.watched.add(target);
  }
  unobserve(target: object) {
    this.watched.delete(target);
  }
  /** What a browser does: entries for the watched elements whose sight changed. */
  change(...entries: Entry[]) {
    this.report(entries.filter((e) => this.watched.has(e.target)));
  }
}
(globalThis as { IntersectionObserver?: unknown }).IntersectionObserver = FakeObserver;

const { watchOnScreen } = await import("../../ui/src/components/onScreen.ts");
const element = () => ({}) as Element;

test("nothing is observed until the first element is watched", () => {
  assert.equal(made.length, 0);
});

test("one observer for every element, each told only about its own", () => {
  const [a, b] = [element(), element()];
  const told: string[] = [];
  const stopA = watchOnScreen(a, (on) => told.push(`a ${on}`));
  const stopB = watchOnScreen(b, (on) => told.push(`b ${on}`));
  assert.equal(made.length, 1);
  made[0].change({ target: a, isIntersecting: true });
  made[0].change({ target: b, isIntersecting: false }, { target: a, isIntersecting: false });
  assert.deepEqual(told, ["a true", "b false", "a false"]);
  stopA();
  stopB();
});

test("after it stops, the element is no longer observed and nothing reaches it", () => {
  const a = element();
  const told: boolean[] = [];
  const stop = watchOnScreen(a, (on) => told.push(on));
  assert.ok(made[0].watched.has(a));
  stop();
  assert.ok(!made[0].watched.has(a));
  made[0].report([{ target: a, isIntersecting: true }]); // a late entry, already on its way
  assert.deepEqual(told, []);
});

test("watching again after a stop uses the same observer", () => {
  const a = element();
  const told: boolean[] = [];
  watchOnScreen(a, () => told.push(false))();
  const stop = watchOnScreen(a, (on) => told.push(on));
  made[0].change({ target: a, isIntersecting: true });
  assert.deepEqual([made.length, told], [1, [true]]);
  stop();
});

test("hundreds of meters share it", () => {
  const stops = Array.from({ length: 300 }, () => watchOnScreen(element(), () => {}));
  assert.equal(made.length, 1);
  assert.equal(made[0].watched.size, 300);
  stops.forEach((stop) => stop());
  assert.equal(made[0].watched.size, 0);
});
