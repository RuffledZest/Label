// Add Harmony…: a vocal track's menu opens a window of parts; the ticked ones become tracks below it
// in the song's key, they sing (the test voicebank), and one undo takes them back.
// Usage: node harmony-test.mjs (app running with the DevTools port; the test voicebank as in vocal-test)
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const voice = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "voice");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 20000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await test()) return true;
  return false;
};
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const press = async (b, button = "left") => {
  const at = { x: b.left + Math.min(20, b.width / 2), y: b.top + b.height / 2, button, clickCount: 1 };
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", ...at, buttons: button === "right" ? 2 : 1 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", ...at, buttons: 0 });
};
const shown = (text) => waitFor(() => app.evaluate(`document.body.textContent.includes(${JSON.stringify(text)})`), 5000);
const pitches = (track) => track.clips[0].notes.map((n) => n.pitch).join(" ");

await app.send({ type: "project.new", discardChanges: true });
const lead = (await app.send({ type: "track.add", kind: "vocal" })).id;
const chosen = await app.send({ type: "vocal.setVoice", trackId: lead, path: voice });
check("the test voice sings the lead", chosen.ok, chosen.error);
const clip = (await app.send({ type: "clip.addMidi", trackId: lead, start: 0, length: 4 })).id;
const line = [60, 62, 64, 65, 67, 64, 60].map((pitch, i) => ({ pitch, start: i, length: 1, velocity: 100, lyric: "ら" }));
const wrote = await app.send({ type: "clip.setNotes", id: clip, notes: line });
check("the lead has a line", wrote.ok, wrote.error);
await waitFor(() => app.evaluate(`!!document.querySelector(".track-header")`));

await press(await box(`document.querySelector(".track-header .track-name, .track-header")`), "right");
const item = `[...document.querySelectorAll("[role^=menuitem]")].find((b) => b.textContent.trim() === "Add Harmony…")`;
check("a vocal track's menu offers it", await waitFor(() => app.evaluate(`!!${item}`), 4000));
await sleep(200);
await app.evaluate(`${item}.click()`);
const dialog = `document.querySelector("dialog.harmony-dialog")`;
check("it opens a window with seven parts", await waitFor(() => app.evaluate(`${dialog}?.querySelectorAll("input[type=checkbox]").length === 7`), 4000));
await press(await box(`${dialog}.querySelector("input[value=octaveBelow]")`));
await sleep(300);
await shot(app, "harmony-dialog");
check("the parts are ticked with a click", (await app.evaluate(`[...${dialog}.querySelectorAll("input:checked")].map((i) => i.value).join()`)) === "thirdAbove,octaveBelow");
check("nothing in the window is cut off", await app.evaluate(`[...${dialog}.querySelectorAll(".harmony-name, .harmony-hint")].every((e) => e.scrollWidth <= e.clientWidth + 1)`));
await press(await box(`${dialog}.querySelector("[data-default]")`));

check("two tracks are added", await waitFor(async () => (await state()).tracks.length === 3));
let s = await state();
check("in the order they're listed", s.tracks.map((t) => t.name).join(", ") === "Vocal 1, Vocal 1 Third Above, Vocal 1 Octave Below", s.tracks.map((t) => t.name).join(", "));
check("the third stays in C major", pitches(s.tracks[1]) === "64 65 67 69 71 67 64", pitches(s.tracks[1]));
check("the octave is an octave", pitches(s.tracks[2]) === "48 50 52 53 55 52 48", pitches(s.tracks[2]));
check("they sing the lead's words", s.tracks[1].clips[0].notes.every((n) => n.lyric === "ら"));
check("they start quieter and to a side", Math.abs(s.tracks[1].volumeDb - s.tracks[0].volumeDb + 6) < 0.1 && s.tracks[1].pan > 0.3 && s.tracks[2].pan < 0, `${s.tracks[1].volumeDb} dB, ${s.tracks[1].pan}`);
check("the window says the key is a guess", await shown("Added 2 parts below Vocal 1, in C Major (Label's guess from the notes)."), await app.evaluate(`document.querySelector(".notice, [role=status]")?.textContent ?? ""`));
check("the new parts are rendered", await waitFor(async () => (await state()).tracks.every((t) => t.vocal?.voice && !t.vocal.voice.error && t.vocal.phrases > 0 && t.vocal.rendered === t.vocal.phrases)), (await state()).tracks.map((t) => `${t.vocal?.rendered}/${t.vocal?.phrases}`).join(" "));
await shot(app, "harmony-tracks");

await app.send({ type: "edit.undo" });
s = await state();
check("one undo takes both back", s.tracks.length === 1 && s.redoName === "Add Harmony", s.redoName);

const doubled = await app.send({ type: "track.addHarmony", id: lead, parts: ["double"] });
s = await state();
const starts = (t) => t.clips[0].notes.map((n) => n.start);
check("a double sings the same notes, not at the same moments", doubled.ok && !doubled.usesKey && pitches(s.tracks[1]) === pitches(s.tracks[0]) && starts(s.tracks[1]).join() !== starts(s.tracks[0]).join(), starts(s.tracks[1]).map((x) => x.toFixed(3)).join(" "));

const none = await app.send({ type: "track.addHarmony", id: lead, parts: [] });
check("no parts is refused with a reason", !none.ok && /at least one/.test(none.error), none.error);
const empty = (await app.send({ type: "track.add", kind: "vocal" })).id;
const nothing = await app.send({ type: "track.addHarmony", id: empty, parts: ["thirdAbove"] });
check("a track with no notes says so", !nothing.ok && /no notes/.test(nothing.error), nothing.error);
await app.send({ type: "project.new", discardChanges: true });
app.close();
