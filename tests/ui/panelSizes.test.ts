import { test } from "node:test";
import assert from "node:assert/strict";
import { clampSize, readSizes, sizeAt, sizeStyle } from "../../ui/src/state/panelSizes.ts";

test("a panel's size follows its edge, within its limits", () => {
  assert.equal(sizeAt("mixer", 374, 774, 800), 50); // 400 of 800 px
  assert.equal(sizeAt("browser", 300, 0, 800), 300);
  assert.equal(sizeAt("assistant", 1000, 1280, 800), 280);
  assert.equal(sizeAt("mixer", 770, 774, 800), 20);
  assert.equal(sizeAt("browser", 5, 0, 800), 180);
  assert.equal(clampSize("editor", 99), 85);
});

test("saved sizes: only panels' numbers are taken, in their limits", () => {
  assert.deepEqual(readSizes({ mixer: 55, browser: 9999, editor: "60", other: 3, effects: -4 }), { mixer: 55, browser: 640 });
  assert.deepEqual(readSizes(null), {});
  assert.deepEqual(readSizes("x"), {});
});

test("sizes become the shell's custom properties; a panel without one keeps the usual", () => {
  assert.deepEqual(sizeStyle({ mixer: 55, browser: 300 }), { "--browser-size": "300px", "--mixer-size": "55vh" });
});
