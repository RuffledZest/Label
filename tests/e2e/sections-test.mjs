// Sections (arranging step 3b): the stretch from a marker to the next one, duplicated, moved and
// deleted from the marker's editor and with keys on the marker (Ctrl+D, Alt+Left/Right), with
// every track's clips and the tempo going along, one undo step each, and the AI's edit_section.
// Usage: node sections-test.mjs   (expects the app already running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const state = async () => (await app.send({ type: "project.state" })).state;
const mouse = (type, x, y, buttons, modifiers = 0, clickCount = 1) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount, modifiers });
const click = async (x, y) => {
  await mouse("mousePressed", x, y, 1);
  await mouse("mouseReleased", x, y, 0);
  await sleep(400);
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(400);
};
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 100) {
    if (await fn()) return true;
    await sleep(100);
  }
  return false;
};
const round = (x) => Math.round(x * 1000) / 1000;
const markers = (s) => s.markers.map((m) => `${m.name}@${round(m.beat)}`).join(" ");
// Clips on the track by start beat (120 bpm: 2 beats a second), with their first note's pitch.
const clips = (s) =>
  s.tracks[0].clips
    .map((c) => ({ at: round(c.start * 2), pitch: c.notes?.[0]?.pitch }))
    .sort((a, b) => a.at - b.at)
    .map((c) => `${c.at}:${c.pitch}`)
    .join(" ");
const focusMarker = (name) => app.evaluate(`[...document.querySelectorAll(".marker-flag")].find((f) => f.textContent === ${JSON.stringify(name)})?.focus(); true`);
const markerId = async (name) => (await state()).markers.find((m) => m.name === name)?.id;

// ---- A song: Verse (bars 1-2), Chorus (bars 3-4), Outro (bar 5), a clip per bar pair --------
await app.send({ type: "project.new", discardChanges: true });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
for (const [start, pitch] of [[0, 60], [4, 64], [8, 67]]) {
  const clip = await app.send({ type: "clip.addMidi", trackId: keys.id, start, length: 4 });
  await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch, start: 0, length: 1, velocity: 100 }] });
}
await app.send({ type: "marker.add", beat: 0, name: "Verse" });
await app.send({ type: "marker.add", beat: 8, name: "Chorus", colour: "red" });
await app.send({ type: "marker.add", beat: 16, name: "Outro" });
let s = await state();
check("the song: Verse, Chorus, Outro, one clip each", markers(s) === "Verse@0 Chorus@8 Outro@16" && clips(s) === "0:60 8:64 16:67", `${markers(s)} | ${clips(s)}`);

// ---- Duplicate from the editor -------------------------------------------------------------------
await focusMarker("Chorus");
await key("Enter", "Enter", 13);
const dup = await rectOf('.marker-action[data-action="duplicate"]');
check("the marker's editor offers the section's edits", dup !== null);
await shot(app, "1-section-actions");
await click(dup.left + dup.width / 2, dup.top + dup.height / 2);
await waitFor(async () => (await state()).markers.length === 4);
s = await state();
check("Duplicate copies the Chorus right after itself", markers(s) === "Verse@0 Chorus@8 Chorus@16 Outro@24", markers(s));
check("…with its clip, and the Outro moves along", clips(s) === "0:60 8:64 16:64 24:67", clips(s));
check("…in one undo step", s.undoName === "Duplicate Section", s.undoName);
check("…and the editor closes", !(await app.evaluate(`!!document.querySelector(".marker-editor")`)));
await shot(app, "2-duplicated");
await key("z", "KeyZ", 90, 2);
await waitFor(async () => (await state()).markers.length === 3);
s = await state();
check("undo takes the copy away", markers(s) === "Verse@0 Chorus@8 Outro@16" && clips(s) === "0:60 8:64 16:67", `${markers(s)} | ${clips(s)}`);

// ---- Keys on a marker: Ctrl+D, Alt+Left -----------------------------------------------------------
await focusMarker("Chorus");
await key("d", "KeyD", 68, 2);
await waitFor(async () => (await state()).markers.length === 4);
check("Ctrl+D on a marker duplicates its section", markers(await state()) === "Verse@0 Chorus@8 Chorus@16 Outro@24", markers(await state()));
await key("z", "KeyZ", 90, 2);
await waitFor(async () => (await state()).markers.length === 3);

await focusMarker("Outro");
await key("ArrowLeft", "ArrowLeft", 37, 1); // Alt
await waitFor(async () => markers(await state()).startsWith("Verse@0 Outro@8"));
s = await state();
// The Outro runs from bar 5 to the end of its clip (bar 7), so it's 8 beats long.
check("Alt+Left moves the Outro before the Chorus", markers(s) === "Verse@0 Outro@8 Chorus@16", markers(s));
check("…its clip with it", clips(s) === "0:60 8:67 16:64", clips(s));
check("…and the keyboard stays on the Outro", (await app.evaluate(`document.activeElement?.textContent ?? ""`)) === "Outro");
await key("ArrowRight", "ArrowRight", 39, 1);
await waitFor(async () => markers(await state()) === "Verse@0 Chorus@8 Outro@16");
check("Alt+Right moves it back after the Chorus", markers(await state()) === "Verse@0 Chorus@8 Outro@16", markers(await state()));

// ---- Delete from the editor ------------------------------------------------------------------------
await focusMarker("Verse");
await key("Enter", "Enter", 13);
const del = await rectOf('.marker-action[data-action="delete"]');
await click(del.left + del.width / 2, del.top + del.height / 2);
await waitFor(async () => (await state()).markers.length === 2);
s = await state();
check("Delete takes the Verse out and everything moves up", markers(s) === "Chorus@0 Outro@8" && clips(s) === "0:64 8:67", `${markers(s)} | ${clips(s)}`);
await key("z", "KeyZ", 90, 2);
await waitFor(async () => (await state()).markers.length === 3);
check("undo brings it back", clips(await state()) === "0:60 8:64 16:67", clips(await state()));

// ---- A tempo change goes with its section ----------------------------------------------------------------
await app.send({ type: "tempo.add", beat: 12, bpm: 90 });
await app.send({ type: "section.duplicate", id: await markerId("Chorus") });
s = await state();
check("duplicating the Chorus copies its tempo change, and 90 carries on after it",
  s.tempos.map((t) => `${round(t.beat)}:${round(t.bpm)}`).join(" ") === "0:120 12:90 16:120 20:90", s.tempos.map((t) => `${round(t.beat)}:${round(t.bpm)}`).join(" "));
await key("z", "KeyZ", 90, 2);
await app.send({ type: "tempo.remove", index: 1 });

// ---- The AI -----------------------------------------------------------------------------------------------
check("an AI turn opens", (await app.send({ type: "ai.beginTurn", turn: "repeat the chorus" })).ok);
const ai = (await app.send({ type: "ai.call", name: "edit_section", args: { marker: "chorus", action: "duplicate" } })).result;
await app.send({ type: "ai.endTurn" });
check("the AI's edit_section duplicates the Chorus", ai?.ok && markers(await state()) === "Verse@0 Chorus@8 Chorus@16 Outro@24", `${markers(await state())} ${JSON.stringify(ai)}`);

const stray = await app.evaluate(`document.querySelector('.notice')?.textContent ?? ""`);
check("no error notices along the way", !/couldn't|error|can't/i.test(stray), stray);

await app.send({ type: "project.new", discardChanges: true });
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
