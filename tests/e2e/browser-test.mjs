// The browser panel (ui/src/browser, daw/Browser, daw/FilePreview): opening it, going through
// folders, listening, and adding files, instruments and effects by keyboard, double-click and drag.
// Usage: node browser-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep, toolbarOverflow } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const media = path.join(here, ".work", "media");
const root = path.join(here, ".work", "browser", "Samples うた");
fs.rmSync(path.dirname(root), { recursive: true, force: true });
fs.mkdirSync(path.join(root, "Loops"), { recursive: true });
for (const name of ["Drums", "Chord"]) fs.copyFileSync(path.join(media, `${name}.wav`), path.join(root, `${name}.wav`));
fs.copyFileSync(path.join(media, "Drums.wav"), path.join(root, "Loops", "Inner loop.wav"));
fs.writeFileSync(path.join(root, "readme.txt"), "not for Label");

const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const q = JSON.stringify;
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 50) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};
const mouse = (type, x, y, buttons, clickCount = 1) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const clickOn = async (js, count = 1) => {
  const r = JSON.parse(await app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`));
  if (!r) return false;
  for (let c = 1; c <= count; c++) {
    await mouse("mousePressed", r.left + r.width / 2, r.top + r.height / 2, 1, c);
    await mouse("mouseReleased", r.left + r.width / 2, r.top + r.height / 2, 0, c);
  }
  await sleep(200);
  return true;
};
const key = async (k, code, vk) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk });
  await sleep(200);
};
const rowJs = (name) => `[...document.querySelectorAll(".browser-row")].find((r) => r.querySelector(".browser-name").textContent === ${q(name)})`;
const names = async () => JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll(".browser-row .browser-name")].map((n) => n.textContent))`));
const tab = (label) => clickOn(`[...document.querySelectorAll(".browser-tabs [role=tab]")].find((t) => t.textContent === ${q(label)})`);
const chosen = () => app.evaluate(`document.querySelector('.browser-row[aria-selected="true"] .browser-name')?.textContent ?? null`);
const playing = () => app.evaluate(`document.querySelector('.browser-row[data-playing="true"] .browser-name')?.textContent ?? null`);
/** Drags a row to a point of the page, with the page's own drag events (a real drag would hand the
    mouse to Windows and stall the test). */
const dragTo = (name, x, y) => app.evaluate(`(async () => {
  const row = ${rowJs(name)}, data = new DataTransfer(), at = { bubbles: true, cancelable: true, dataTransfer: data, clientX: ${x}, clientY: ${y} };
  row.dispatchEvent(new DragEvent("dragstart", at));
  const over = document.elementFromPoint(${x}, ${y});
  over.dispatchEvent(new DragEvent("dragover", at));
  await new Promise((r) => setTimeout(r, 100));
  const line = !!document.querySelector(".arrange .drop-line");
  over.dispatchEvent(new DragEvent("drop", at));
  row.dispatchEvent(new DragEvent("dragend", at));
  return line;
})()`);
const clipsOf = (s) => s.tracks.flatMap((t) => t.clips.map((c) => ({ ...c, track: t.id })));

try {
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "browser.addFolder", path: root });
  await sleep(300);

  // ---- Opening it ---------------------------------------------------------------------------------
  const isOpen = () => app.evaluate(`!!document.querySelector(".browser")`);
  check("the browser starts closed", !(await isOpen()));
  const before = await app.evaluate(`document.querySelector(".arrange").getBoundingClientRect().left`);
  await key("b", "KeyB", 66);
  check("B opens it", await waitFor(isOpen));
  await sleep(350);
  const sides = JSON.parse(await app.evaluate(`JSON.stringify([document.querySelector(".browser").getBoundingClientRect(), document.querySelector(".arrange").getBoundingClientRect()].map((r) => [r.left, r.right]))`));
  check("…on the left, the song beside it", before === 0 && sides[0][0] === 0 && Math.abs(sides[0][1] - sides[1][0]) < 1, q(sides));
  const out = await toolbarOverflow(app, ".transport-bar", [1280, 960]);
  check("…and the transport bar still fits", out.length === 0, out.join("; "));

  // ---- Folders ------------------------------------------------------------------------------------
  check("the added folder is among the places", await waitFor(async () => (await names()).includes("Samples うた")), (await names()).join(", "));
  await clickOn(rowJs("Samples うた"));
  check("a click opens it: its folder first, then the files Label can use", await waitFor(async () => q(await names()) === q(["Loops", "Chord.wav", "Drums.wav"])), (await names()).join(", "));
  check("…and the search box says which folder it is", (await app.evaluate(`document.querySelector(".browser-search").placeholder`)) === "Search Samples うた");
  // By their own headers: the data's bytes over the bytes a second.
  const trueLength = (file) => {
    const b = fs.readFileSync(path.join(root, file));
    let at = 12;
    while (b.toString("latin1", at, at + 4) !== "data") at += 8 + b.readUInt32LE(at + 4);
    return b.readUInt32LE(at + 4) / b.readUInt32LE(28);
  };
  const shown = (name) => app.evaluate(`${rowJs(name)}?.querySelector(".browser-detail")?.textContent ?? ""`);
  for (const file of ["Chord.wav", "Drums.wav"])
    check(`${file} says how long it is`, await waitFor(async () => (await shown(file)) === `${trueLength(file).toFixed(1)} s`), `${await shown(file)} ${trueLength(file)}`);
  const lengths = await app.send({ type: "browser.lengths", paths: [path.join(root, "gone.wav"), path.join(root, "Drums.wav")] });
  check("…and one that can't be read is 0", lengths.ok && lengths.seconds[0] === 0 && Math.abs(lengths.seconds[1] - trueLength("Drums.wav")) < 0.001, q(lengths));
  await shot(app, "files");
  await clickOn(rowJs("Loops"));
  check("a folder in it opens too", await waitFor(async () => q(await names()) === q(["Inner loop.wav"])), (await names()).join(", "));
  await clickOn(rowJs("Inner loop.wav"));
  fs.copyFileSync(path.join(media, "Chord.wav"), path.join(root, "Loops", "Another.wav"));
  await app.evaluate(`window.dispatchEvent(new Event("focus")), true`);
  await waitFor(async () => (await names()).length === 2);
  check("a new file shows when Label comes to the front, and the chosen one stays chosen", (await chosen()) === "Inner loop.wav", `${await chosen()} of ${(await names()).join(", ")}`);
  await app.evaluate(`document.querySelector(".browser-list").focus(), true`);
  await key("ArrowLeft", "ArrowLeft", 37);
  check("← goes back up", await waitFor(async () => (await names()).includes("Drums.wav")));

  // Double-clicked, as folders open in Explorer: the second click lands on a row of the new folder.
  await clickOn(rowJs("Loops"), 2);
  await sleep(300);
  check("double-clicking a folder only opens it", (await names()).includes("Inner loop.wav") && clipsOf(await state()).length === 0 && (await chosen()) === null, `${(await names()).join(", ")}; chosen ${await chosen()}`);
  await app.evaluate(`document.querySelector(".browser-list").focus(), true`);
  await key("ArrowLeft", "ArrowLeft", 37);
  await waitFor(async () => (await names()).includes("Drums.wav"));

  await app.evaluate(`document.querySelector(".browser-search").focus(), true`);
  await app.call("Input.insertText", { text: "drum" });
  check("the search leaves what matches", await waitFor(async () => q(await names()) === q(["Drums.wav"])), (await names()).join(", "));

  // ---- Listening ----------------------------------------------------------------------------------
  await key("ArrowDown", "ArrowDown", 40);
  check("↓ from the search chooses the first and plays it", (await chosen()) === "Drums.wav" && (await playing()) === "Drums.wav", `${await chosen()}, ${await playing()}`);
  const direct = await app.send({ type: "browser.preview", path: path.join(root, "Drums.wav") });
  check("…the engine says how long the file is", direct.ok && Math.abs(direct.seconds - 4) < 0.01, q(direct));
  check("…and the row stops showing it once it has ended", await waitFor(async () => (await playing()) === null, 7000));
  const gone = await app.send({ type: "browser.preview", path: path.join(root, "gone.wav") });
  check("a file that is gone says so", !gone.ok && /isn't there/.test(gone.error), gone.error);
  const text = await app.send({ type: "browser.preview", path: path.join(root, "readme.txt") });
  check("a file that isn't audio says it couldn't be played", !text.ok && /Couldn't play/.test(text.error), text.error);

  // ---- Adding files -------------------------------------------------------------------------------
  await app.send({ type: "transport.seek", time: 2 });
  await app.evaluate(`document.querySelector(".browser-list").focus(), true`);
  await key("Enter", "Enter", 13);
  check("Enter adds the chosen file at the playhead, on a new track", await waitFor(async () => clipsOf(await state()).length === 1));
  let clip = clipsOf(await state())[0];
  check("…where the playhead is", clip?.name === "Drums" && Math.abs(clip.start - 2) < 0.01, q([clip?.name, clip?.start]));
  await key("Delete", "Delete", 46);
  check("Delete in the browser leaves the song's clips alone", clipsOf(await state()).length === 1);

  await app.evaluate(`(() => { const i = document.querySelector(".browser-search"); Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, "value").set.call(i, ""); i.dispatchEvent(new Event("input", { bubbles: true })); return true; })()`);
  await waitFor(async () => (await names()).includes("Chord.wav"));
  const lane = JSON.parse(await app.evaluate(`JSON.stringify(document.querySelector('[data-clip-id="${clip.id}"]').getBoundingClientRect())`));
  const pxPerSecond = lane.width / clip.length;
  const line = await dragTo("Chord.wav", lane.left + 4 * pxPerSecond + 2, lane.top + lane.height / 2);
  check("dragging a file over the song shows where it lands", line);
  check("dropped on the track, it's a clip there", await waitFor(async () => clipsOf(await state()).length === 2));
  let dropped = clipsOf(await state()).find((c) => c.name === "Chord");
  check("…at the time under the pointer, on the grid", dropped?.track === clip.track && Math.abs(dropped.start - 6) < 0.01, q([dropped?.start, dropped?.track === clip.track]));
  await dragTo("Drums.wav", lane.left + 2, lane.bottom + 120);
  check("dropped below the tracks, it makes its own", await waitFor(async () => (await state()).tracks.length === 2));

  // ---- Instruments and effects --------------------------------------------------------------------
  await tab("Instruments");
  check("Instruments lists Label's own", (await names()).includes("Keys") && (await names()).includes("Bass"), (await names()).slice(0, 6).join(", "));
  await shot(app, "instruments");
  await clickOn(rowJs("Keys"), 2);
  check("a double-click adds an instrument track", await waitFor(async () => (await state()).tracks.some((t) => t.kind === "instrument" && t.name === "Keys")));

  // Another sound for the track that is there, from its library.
  const keys = (await state()).tracks.find((t) => t.name === "Keys");
  const tracksBefore = (await state()).tracks.length;
  await clickOn(`document.querySelector('.track-header[data-track-id="${keys.id}"]') ?? [...document.querySelectorAll(".track-header")].find((h) => h.textContent.includes("Keys"))`);
  await clickOn(rowJs("Organ"));
  check("the library is listed by group", await app.evaluate(`[...document.querySelectorAll(".browser-heading")].some((h) => h.textContent === "Basses")`));
  check("the chosen sound can go on the current track", await waitFor(() => app.evaluate(`document.querySelector(".browser-use")?.textContent === "Use on Keys" && !document.querySelector(".browser-use").disabled`)));
  await shot(app, "library");
  await clickOn(`document.querySelector(".browser-use")`);
  check("…and its name follows, with no new track", await waitFor(async () => (await state()).tracks.find((t) => t.id === keys.id).name === "Organ") && (await state()).tracks.length === tracksBefore);
  await app.send({ type: "edit.undo" });
  check("one undo brings the old sound back", await waitFor(async () => (await state()).tracks.find((t) => t.id === keys.id).name === "Keys"));
  const audioTrack = (await state()).tracks.find((t) => t.kind === "audio");
  const notFrozen = await app.send({ type: "track.setInstrument", id: audioTrack.id, preset: "organ" });
  check("an audio track has no sound to change", !notFrozen.ok, notFrozen.error);
  check("an unknown sound changes nothing", !(await app.send({ type: "track.setInstrument", id: keys.id, preset: "nope" })).ok && (await state()).tracks.find((t) => t.id === keys.id).name === "Keys");

  await tab("Effects");
  const effects = await names();
  check("Effects lists Label's own", effects.includes("Reverb"), effects.slice(0, 8).join(", "));
  const count = async () => { const s = await state(); return q(s.tracks.map((t) => (t.plugins ?? t.effects ?? []).length)); };
  const had = await count();
  await dragTo("Reverb", lane.left + 10, lane.top + lane.height / 2);
  const wanted = q(JSON.parse(had).map((n, i) => (i === 0 ? n + 1 : n)));
  check("an effect dropped on a track goes on that track only", await waitFor(async () => (await count()) === wanted), `${had} -> ${await count()}`);
  const after = await count();
  await dragTo("Reverb", lane.left + 10, await app.evaluate(`document.querySelector(".arrange").getBoundingClientRect().bottom - 150`));
  await sleep(300);
  check("…dropped beside the tracks, nothing changes, and it says why", (await count()) === after && /on a track/.test(await app.evaluate(`document.querySelector(".notice")?.textContent ?? ""`)));
  await shot(app, "effects");

  // ---- Beside an open editor, and while recording ---------------------------------------------------
  const keysTrack = (await state()).tracks.find((t) => t.name === "Keys");
  const made = await app.send({ type: "clip.addMidi", trackId: keysTrack.id, start: 0, length: 4 });
  await app.send({ type: "clip.setNotes", id: made.id, notes: [{ pitch: 60, start: 0, length: 1, velocity: 100 }] });
  await sleep(200);
  await clickOn(`document.querySelector('[data-clip-id="${made.id}"]')`, 2);
  await waitFor(() => app.evaluate(`!!document.querySelector(".piano-roll")`));
  await app.evaluate(`document.querySelector(".piano-roll").focus?.(), document.activeElement?.blur?.(), true`);
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "a", code: "KeyA", windowsVirtualKeyCode: 65, modifiers: 2 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "a", code: "KeyA", windowsVirtualKeyCode: 65, modifiers: 2 });
  await app.evaluate(`document.querySelector(".browser-list").focus(), true`);
  await key("ArrowDown", "ArrowDown", 40);
  await key("Delete", "Delete", 46);
  const notes = (await state()).tracks.find((t) => t.id === keysTrack.id).clips[0]?.notes;
  check("with the piano roll open, the browser's keys move in the browser, not the notes", notes?.length === 1 && notes[0].pitch === 60 && (await chosen()) !== null, `${q(notes)}; chosen ${await chosen()}`);
  await app.evaluate(`document.activeElement?.blur?.(), true`);
  await key("Escape", "Escape", 27);
  await key("Escape", "Escape", 27);

  await tab("Files");
  await clickOn(rowJs("Chord.wav"));
  check("a file plays", await waitFor(async () => (await playing()) === "Chord.wav"));
  await app.send({ type: "track.setArm", id: keysTrack.id, on: true });
  const recording = await app.send({ type: "transport.record" });
  check("recording (MIDI) stops it", recording.ok && (await waitFor(async () => (await playing()) === null, 1500)), q(recording));
  const refused = await app.send({ type: "browser.preview", path: path.join(root, "Drums.wav") });
  check("…and nothing plays from the browser meanwhile", !refused.ok && /recording/.test(refused.error), q(refused));
  await app.send({ type: "transport.stop" });

  // ---- Closing ------------------------------------------------------------------------------------
  await clickOn(`document.querySelector(".browser-button")`);
  check("the button closes it, and the song has the window again", !(await isOpen()) && (await app.evaluate(`document.querySelector(".arrange").getBoundingClientRect().left`)) === 0);
  const missing = await app.send({ type: "browser.list", path: path.join(root, "not here") });
  check("a folder that isn't there says so", !missing.ok && missing.code === "missing", q(missing));
} finally {
  // The places are the user's real setting: take the test's folder off again.
  await app.send({ type: "browser.stopPreview" });
  const left = await app.send({ type: "browser.removeFolder", path: root });
  check("the test's folder is off the places again", left.ok && !left.places.some((p) => p.path === root));
}

const errors = app.logs.filter((l) => l.startsWith("EXCEPTION"));
check("no page errors", errors.length === 0, errors.join("\n"));
await app.send({ type: "project.new", discardChanges: true });
app.close();
process.exit(failed ? 1 : 0);
