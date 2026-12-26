// The chords Label can make, in two places that must agree: CHORDS in ui/src/pianoroll/noteTools.ts
// (the piano roll's Make Chords and the Chords effect's menu) and ChordMaker::chords() in
// engine/dsp/Chords.cpp (the Chords effect itself). The effect's panel sends a chord's place in
// CHORDS as the "chord" parameter, and the engine plays its own list's chord at that place, so the
// two lists must hold the same chords in the same order. The engine's list is read as text.
// Run: node --test tests/ui
import "./hooks/ts-resolve.ts"; // chordNames.ts imports "../i18n/i18n" without an extension
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";

const { CHORDS } = await import("../../ui/src/pianoroll/noteTools.ts");
const { chordName } = await import("../../ui/src/pianoroll/chordNames.ts");

type EngineChord = { name: string; inKey: boolean; count: number; steps: number[] };

/** The entries of ChordMaker::chords(): { "Name", inKey, count, { steps } }. */
function engineChords(source: string): EngineChord[] {
  const body = /ChordMaker::chords\(\)\s*\{([\s\S]*?)\n\}/.exec(source)?.[1];
  assert.ok(body, "ChordMaker::chords() not found in engine/dsp/Chords.cpp");
  return [...body.matchAll(/\{\s*"([^"]+)",\s*(true|false),\s*(\d+),\s*\{([^}]*)\}\s*\}/g)].map((m) => ({
    name: m[1],
    inKey: m[2] === "true",
    count: Number(m[3]),
    steps: m[4].split(",").map((s) => Number(s.trim())),
  }));
}

const source = readFileSync(join(import.meta.dirname, "../../engine/dsp/Chords.cpp"), "utf8");
const engine = engineChords(source);
/** The list's size as declared (std::array<Chord, N>), to catch an entry the pattern missed. */
const declared = Number(/std::array<Chord,\s*(\d+)>\s*list/.exec(source)?.[1]);

test("the engine's list was read whole", () => {
  assert.ok(engine.length > 0);
  assert.equal(engine.length, declared, "an entry of ChordMaker::chords() didn't match the pattern");
});

test("the window and the engine list the same number of chords", () => {
  assert.equal(CHORDS.length, engine.length);
});

test("each place holds the same chord in both lists", () => {
  CHORDS.forEach((chord, i) => {
    const e = engine[i];
    const where = `place ${i} (${chord.id})`;
    if ("inKey" in chord) {
      assert.equal(e.inKey, true, `${where}: the window counts notes of the key, the engine semitones`);
      assert.deepEqual(e.steps, chord.inKey, where);
    } else {
      assert.equal(e.inKey, false, `${where}: the window counts semitones, the engine notes of the key`);
      assert.deepEqual(e.steps, chord.steps, where);
    }
    assert.equal(e.count, e.steps.length, `${where}: the engine's count of notes above the root`);
  });
});

test("each chord's name in the window is the engine's name for it", () => {
  // The window's language is English unless a test sets another, so t() gives the text itself.
  CHORDS.forEach((chord, i) => assert.equal(chordName(chord.id), engine[i].name, `place ${i} (${chord.id})`));
});

test("every chord has a name of its own, not its id", () => {
  const names = CHORDS.map((c) => chordName(c.id));
  CHORDS.forEach((c, i) => assert.notEqual(names[i], c.id, `${c.id} has no name in chordNames.ts`));
  assert.equal(new Set(names).size, names.length, "two chords share a name");
  assert.equal(new Set(CHORDS.map((c) => c.id)).size, CHORDS.length, "two chords share an id");
});

test("a chord id it doesn't know is shown as it is", () => {
  assert.equal(chordName("no-such-chord"), "no-such-chord");
});
