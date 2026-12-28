// How a panel's "?" opens the guide (ui/src/help/openGuide.ts): the window registers what opens it, and
// the Label Vocal plugin, which has no guide, registers nothing, so the card offers no guide button.
// Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import { canOpenGuide, guideOpensWith, openGuideAt } from "../../ui/src/help/openGuide.ts";

type Place = { page: string; slug: string };

test("with nothing registered, the guide can't open and asking does nothing", () => {
  assert.equal(canOpenGuide(), false);
  assert.doesNotThrow(() => openGuideAt({ page: "mixing", slug: "sends" }));
});

test("once the window registers, a ? opens the guide at its place", () => {
  const opened: Place[] = [];
  const stop = guideOpensWith((place) => opened.push(place));
  assert.equal(canOpenGuide(), true);
  openGuideAt({ page: "drums", slug: "put-in-a-beat" });
  assert.deepEqual(opened, [{ page: "drums", slug: "put-in-a-beat" }]);
  stop();
});

test("after it stops, the guide can't open and nothing more reaches the old opener", () => {
  const opened: Place[] = [];
  const stop = guideOpensWith((place) => opened.push(place));
  stop();
  assert.equal(canOpenGuide(), false);
  openGuideAt({ page: "mixing", slug: "sends" });
  assert.deepEqual(opened, []);
});

test("a second opener replaces the first", () => {
  const first: Place[] = [], second: Place[] = [];
  guideOpensWith((place) => first.push(place));
  const stop = guideOpensWith((place) => second.push(place));
  openGuideAt({ page: "recording", slug: "takes" });
  assert.deepEqual([first.length, second.length], [0, 1]);
  stop();
  assert.equal(canOpenGuide(), false);
});
