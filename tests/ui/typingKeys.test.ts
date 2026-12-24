// Musical typing (ui/src/transport/typingKeys.ts): which key plays which note, the octave and
// velocity keys, and which keys the mode leaves alone. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { applyControl, DEFAULT_TYPING, keyFor, KIT_TYPING, noteFor, padVelocity, octaveName, SUSTAIN_KEY, takesKey } from "../../ui/src/transport/typingKeys.ts";

test("the home row is the white keys from C, the row above the black ones", () => {
  assert.equal(noteFor("KeyA", DEFAULT_TYPING), 60);   // middle C
  assert.equal(noteFor("KeyW", DEFAULT_TYPING), 61);
  assert.equal(noteFor("KeyD", DEFAULT_TYPING), 64);
  assert.equal(noteFor("KeyK", DEFAULT_TYPING), 72);
  assert.equal(noteFor("Quote", DEFAULT_TYPING), 77);
  assert.equal(noteFor("KeyQ", DEFAULT_TYPING), null);
  assert.equal(noteFor("Quote", { octave: 9, velocity: 100 }), null);   // 137: past 127
});

test("Z/X move an octave, C/V change the velocity, within range", () => {
  assert.equal(applyControl("KeyZ", DEFAULT_TYPING).octave, 3);
  assert.equal(applyControl("KeyX", DEFAULT_TYPING).octave, 5);
  assert.equal(applyControl("KeyZ", { octave: -1, velocity: 100 }).octave, -1);
  assert.equal(applyControl("KeyV", DEFAULT_TYPING).velocity, 120);
  assert.equal(applyControl("KeyV", { octave: 4, velocity: 120 }).velocity, 127);
  assert.equal(applyControl("KeyC", { octave: 4, velocity: 10 }).velocity, 1);
  assert.equal(octaveName(applyControl("KeyX", DEFAULT_TYPING)), "C5");
});

test("only plain note and control keys are taken; shortcuts with Ctrl, Alt or Meta aren't", () => {
  const key = (code: string, mods: Partial<{ ctrlKey: boolean; altKey: boolean; metaKey: boolean }> = {}) =>
    takesKey({ code, ctrlKey: false, altKey: false, metaKey: false, ...mods });
  assert.equal(key("KeyS"), true);
  assert.equal(key("KeyZ"), true);
  assert.equal(key("KeyS", { ctrlKey: true }), false);    // Ctrl+S saves
  assert.equal(key("KeyK", { ctrlKey: true }), false);    // Ctrl+K turns the mode off
  assert.equal(key("Space"), false);                      // play
  assert.equal(key("KeyR"), false);                       // record
  assert.equal(key("KeyA", { altKey: true }), false);
});

test("Tab is the sustain pedal: the mode takes it, it plays no note", () => {
  assert.equal(SUSTAIN_KEY, "Tab");
  assert.equal(takesKey({ code: "Tab", ctrlKey: false, altKey: false, metaKey: false }), true);
  assert.equal(takesKey({ code: "Tab", ctrlKey: true, altKey: false, metaKey: false }), false);   // Ctrl+Tab stays the system's
  assert.equal(noteFor("Tab", DEFAULT_TYPING), null);
});

test("the octave runs from -1 (A plays MIDI 0) to 8; other keys leave the state alone", () => {
  const lowest = { octave: -1, velocity: 100 };
  assert.equal(noteFor("KeyA", lowest), 0);
  assert.equal(octaveName(lowest), "C-1");
  assert.equal(applyControl("KeyX", { octave: 8, velocity: 100 }).octave, 8);
  assert.equal(noteFor("Quote", { octave: 8, velocity: 100 }), 125); // the top key still plays
  const state = { octave: 4, velocity: 100 };
  assert.equal(applyControl("KeyA", state), state);
});

test("on a drum kit the keys reach all sixteen pads, the kick under A, and each names its key", () => {
  assert.equal(noteFor("KeyA", KIT_TYPING), 36);
  const keys = Array.from({ length: 16 }, (_, i) => keyFor(36 + i, KIT_TYPING));
  assert.deepEqual(keys, ["A", "W", "S", "E", "D", "F", "T", "G", "Y", "H", "U", "J", "K", "O", "L", "P"]);
  assert.equal(keyFor(52, KIT_TYPING), ";");
  assert.equal(keyFor(35, KIT_TYPING), null);
});

test("a pad is louder near its top, never silent or past full", () => {
  assert.equal(padVelocity(1), 1);
  assert.equal(padVelocity(0), 0.4);
  assert.ok(padVelocity(0.5) > 0.69 && padVelocity(0.5) < 0.71);
  assert.equal(padVelocity(-1), 0.4);
  assert.equal(padVelocity(2), 1);
});
