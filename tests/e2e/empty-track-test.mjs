// An empty instrument or vocal track shows a ghost clip saying what to do next ("+ Add a MIDI
// clip" / "+ Add notes to sing"); one click makes a four-bar clip at the start and opens it in the
// piano roll. Found in a usability test: a user added a Keys track and couldn't find the keyboard.
// Usage: node empty-track-test.mjs   (expects the app already running with the DevTools port)
import { connect, sleep } from "./cdp.mjs";

const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const state = async () => (await app.send({ type: "project.state" })).state;
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount: 1 });
const waitFor = async (fn, ms = 3000) => {
  for (let t = 0; t < ms; t += 50) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};
const placeholders = () => app.evaluate(`JSON.stringify([...document.querySelectorAll('.lane-placeholder')].map(b => b.textContent))`).then(JSON.parse);

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "track.add", kind: "audio" });
await app.send({ type: "track.add", kind: "instrument" });
await app.send({ type: "track.add", kind: "vocal" });
await waitFor(async () => (await placeholders()).length === 2);
const texts = await placeholders();
check("empty instrument and vocal tracks say what to do (audio tracks don't)",
  texts.length === 2 && texts[0].includes("Add a MIDI clip") && texts[1].includes("Add notes to sing"), JSON.stringify(texts));

const b = await rectOf(".lane-placeholder");
await mouse("mousePressed", b.x + 40, b.y + b.height / 2, 1);
await mouse("mouseReleased", b.x + 40, b.y + b.height / 2, 0);
check("one click makes a clip at the start of that track", await waitFor(async () => (await state()).tracks[1].clips.length === 1));
let s = await state();
const clip = s.tracks[1].clips[0];
check("…four bars long", clip && clip.start === 0 && Math.abs(clip.length - 8) < 1e-6, JSON.stringify(clip && [clip.start, clip.length]));
check("…named after its track", clip && clip.name === s.tracks[1].name, JSON.stringify(clip && [clip.name, s.tracks[1].name]));
check("…and opens it in the piano roll", await waitFor(() => app.evaluate("!!document.querySelector('.piano-roll')")));
await sleep(2500); // past the piano roll's wait for a clip that hasn't arrived: it must stay open
check("…which stays open", await app.evaluate("!!document.querySelector('.piano-roll')"));
check("the ghost clip goes once the track has a clip", (await placeholders()).length === 1);

await app.send({ type: "edit.undo" });
check("undo takes the clip away and the ghost clip comes back", await waitFor(async () => (await placeholders()).length === 2));
check("…and the piano roll closes (its clip is gone)", await waitFor(() => app.evaluate("!document.querySelector('.piano-roll')")));

await app.send({ type: "project.new", discardChanges: true });
process.exit(failed ? 1 : 0);
