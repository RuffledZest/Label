import assert from "node:assert/strict";
import { test } from "node:test";
import { ghostNotes, ghostPath } from "../../ui/src/pianoroll/ghosts.ts";
import { stepInKey, stepsOfDrag } from "../../ui/src/pianoroll/songKey.ts";
import { scaleOfKey } from "../../ui/src/pitch/pitch.ts";

const cMajor = scaleOfKey({ root: 0, scale: "Major" });

test("steps go along the key; from a note outside it, to the next one in it", () => {
  assert.equal(stepInKey(cMajor, 64, 1), 65);
  assert.equal(stepInKey(cMajor, 60, 2), 64);
  assert.equal(stepInKey(cMajor, 60, -1), 59);
  assert.equal(stepInKey(cMajor, 61, 1), 62);
  assert.equal(stepInKey(cMajor, 61, -1), 60);
  assert.equal(stepInKey(cMajor, 127, 1), 127);
  assert.equal(stepInKey(cMajor, 1, -3), 0);
});

test("a drag goes to the key's note nearest the pointer, and a chord moves along the key", () => {
  assert.equal(stepsOfDrag(cMajor, 60, 0), 0);
  assert.equal(stepsOfDrag(cMajor, 60, 1), 0); // C♯ is as near C as D: it stays
  assert.equal(stepsOfDrag(cMajor, 60, 2), 1);
  assert.equal(stepsOfDrag(cMajor, 60, 12), 7);
  assert.equal(stepsOfDrag(cMajor, 64, 1), 1);
  assert.equal(stepsOfDrag(cMajor, 60, -1), -1);
  assert.deepEqual([60, 64, 67].map((p) => stepInKey(cMajor, p, 1)), [62, 65, 69]); // C major to D minor
});

test("other clips' notes: where they play, cut to what their clip plays, no drums and not this clip's", () => {
  const song = { bpm: 120, timeSignature: [4, 4] as [number, number] };
  const note = (pitch: number, start: number, length: number) => ({ pitch, start, length, velocity: 100 });
  const midi = (id: string, start: number, length: number, offset: number, notes: ReturnType<typeof note>[]) => ({ id, kind: "midi", name: id, start, length, offset, notes });
  const track = (colour: string, clips: unknown[], plugins: unknown[] = []) => ({ colour, clips, plugins }) as never;
  const tracks = [
    track("red", [midi("me", 2, 4, 0, [note(60, 0, 1)]), midi("later", 20, 2, 0, [note(61, 0, 1)])]),
    // Starts at 1 s with half a second trimmed off: its beat 0 is the song's beat 1.
    track("blue", [midi("bass", 1, 3, 0.5, [note(40, 0, 1), note(41, 2, 2), note(42, 6, 4)])]),
    track("green", [midi("beat", 2, 4, 0, [note(36, 0, 1)])], [{ pads: [] }]),
  ];
  const ghosts = ghostNotes(tracks, "me", song, 4, 0, 16); // this editor's beat 0 is the song's beat 4 (2 s)
  assert.deepEqual(ghosts, [{ colour: "blue", notes: [{ pitch: 41, start: 0, length: 1 }, { pitch: 42, start: 3, length: 1 }] }]);
  assert.equal(ghostPath([{ pitch: 127, start: 1, length: 1 }], 10, 14), "M10.0 1h9.0v12h-9.0z");
});
