import assert from "node:assert/strict";
import { test } from "node:test";
import { canRepeat, editorPass, passesIn, phaseIn, repeatedNotes, repeatLength } from "../../ui/src/arrange/repeats.ts";
import { ghostNotes } from "../../ui/src/pianoroll/ghosts.ts";

const song = { bpm: 120, timeSignature: [4, 4] as [number, number] };
const note = (pitch: number, start: number, length: number) => ({ pitch, start, length, velocity: 100 });

test("a phase is kept inside its pass, going back past the start too", () => {
  assert.equal(phaseIn(4, 5), 1);
  assert.equal(phaseIn(4, -1), 3);
  assert.equal(phaseIn(4, 8), 0);
  assert.equal(phaseIn(4, 3.9999999), 0);
});

test("only the passes that can be seen are counted", () => {
  assert.deepEqual(passesIn(2, 0, 5), [0, 2, 4]);
  assert.deepEqual(passesIn(2, 3, 4), [2]);
  assert.deepEqual(passesIn(2, 1000, 1003), [1000, 1002]);
  assert.deepEqual(passesIn(0, 0, 10), []);
});

test("each pass plays the notes of the part that repeats, cut at its edges", () => {
  // The part from beat 1 to 3: the first note is outside it, the second goes past its end.
  const heard = repeatedNotes([note(60, 0, 1), note(62, 2, 4), note(64, 0.5, 1)], { start: 1, length: 2 }, 0, 4);
  assert.deepEqual(heard.map((n) => [n.pitch, n.start, n.length]), [[62, 1, 1], [64, 0, 0.5], [62, 3, 1], [64, 2, 0.5]]);
});

test("Repeat goes up to the next clip, else to the end of the song's clips, else four times over", () => {
  const clip = { id: "a", start: 2, length: 2 };
  assert.equal(repeatLength(clip, [clip, { id: "b", start: 10 }, { id: "c", start: 20 }], 30), 8);
  assert.equal(repeatLength(clip, [clip, { id: "z", start: 0 }], 12), 10);
  assert.equal(repeatLength(clip, [clip], 4), 8);
  assert.equal(repeatLength(clip, [clip, { id: "b", start: 4 }], 30), null);
});

test("vocal clips, clips with takes and warped audio don't offer it", () => {
  const midi = { id: "m", kind: "midi", name: "", start: 0, length: 1, offset: 0, notes: [] } as never;
  assert.equal(canRepeat(midi, false), true);
  assert.equal(canRepeat(midi, true), false);
  assert.equal(canRepeat({ ...(midi as object), takes: { count: 2, current: 0 } } as never, false), false);
  assert.equal(canRepeat({ kind: "audio", missing: false, warp: [{ source: 1, at: 1 }] } as never, false), false);
});

test("the note editor shows the first whole pass, and takes the playhead of every repeat to it", () => {
  // Beats 4..8 of the content repeat; the clip starts at 3 s (beat 6), one beat into a pass.
  const clip = { id: "m", kind: "midi" as const, name: "", start: 3, length: 7, offset: 0.5, notes: [], loop: { start: 4, length: 4, phase: 1 } };
  const { clip: pass, toPass } = editorPass(clip, song);
  assert.ok(Math.abs(pass.start - 4.5) < 1e-9 && Math.abs(pass.length - 2) < 1e-9 && Math.abs(pass.offset - 2) < 1e-9, JSON.stringify(pass));
  assert.ok(Math.abs(toPass(4.75) - 4.75) < 1e-9);
  assert.ok(Math.abs(toPass(6.75) - 4.75) < 1e-9);
  assert.ok(Math.abs(toPass(3) - 5) < 1e-9); // before the first whole pass: a beat into one
  assert.equal(toPass(11), 11); // past the clip's end
});

test("behind another clip, every repeat shows and a muted clip doesn't", () => {
  const clip = (id: string, more: object) => ({ id, kind: "midi", name: id, start: 0, length: 4, offset: 0, notes: [note(40, 0, 1)], ...more });
  const tracks = [{ colour: "red", plugins: [], clips: [clip("me", {})] }, { colour: "blue", plugins: [], clips: [clip("bass", { loop: { start: 0, length: 4, phase: 0 } }), clip("quiet", { muted: true })] }] as never;
  assert.deepEqual(ghostNotes(tracks, "me", song, 0, 0, 100), [{ colour: "blue", notes: [{ pitch: 40, start: 0, length: 1 }, { pitch: 40, start: 4, length: 1 }] }]);
});
