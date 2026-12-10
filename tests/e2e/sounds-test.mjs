import { fileURLToPath } from "node:url";
// The Sounds lane (Vocal Pro step 1): a word the voice sings wrong can be fixed by hand. In the
// Vocal Editor, with the pointer and keyboard as a user would: see each note's sound, drag where a
// consonant starts, pick another sound from the voice's list, nudge and reset with the keyboard,
// undo, then save, reopen and find the edits still there.
// The singer is the synthetic test voicebank (Label never ships voices).
// Usage: node sounds-test.mjs   (app running with the DevTools port; test voicebank in .work/voice)
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const voice = path.join(scratch, "voice", "Label Test Voice");
const songPath = path.join(scratch, "sounds", "Sounds.label");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1, modifiers = 0) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount, modifiers });
const click = async (x, y, clickCount = 1) => {
  await mouse("mousePressed", x, y, 1, clickCount);
  await mouse("mouseReleased", x, y, 0, clickCount);
  await sleep(250);
};
const dblclick = async (x, y) => { await click(x, y, 1); await click(x, y, 2); };
const drag = async (points) => {
  await mouse("mousePressed", points[0][0], points[0][1], 1);
  for (const [x, y] of points.slice(1)) await mouse("mouseMoved", x, y, 1);
  const [x, y] = points[points.length - 1];
  await mouse("mouseReleased", x, y, 0);
  await sleep(300);
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(250);
};
const type = async (s) => { await app.call("Input.insertText", { text: s }); await sleep(200); };
const waitFor = async (fn, ms = 30000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(200); }
  return false;
};
const CTRL = 2;
const vocalTrack = (s) => s.tracks.find((t) => t.kind === "vocal");
const theClip = (s) => vocalTrack(s).clips[0];
const notesOf = (s) => theClip(s).notes;
const phonemesOf = (s) => vocalTrack(s).vocal.phonemes[theClip(s).id] ?? [];
const rendered = (s) => vocalTrack(s).vocal.phrases > 0 && vocalTrack(s).vocal.rendered === vocalTrack(s).vocal.phrases;
/** The Sounds lane's block for note i's first sound. */
const block = async (alias) =>
  app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-sound')].map(b => ({ name: b.querySelector('.pr-sound-name').textContent, edited: b.dataset.edited, r: b.getBoundingClientRect() })).find(b => b.name === ${JSON.stringify(alias)}) ?? null)`).then(JSON.parse);
const blockNames = () => app.evaluate(`[...document.querySelectorAll('.pr-sound .pr-sound-name')].map(e => e.textContent).join(" ")`);
/** Waits for the song state to show something, after a fresh render. */
const settle = (fn, ms = 30000) => waitFor(async () => { const s = await state(); return rendered(s) && fn(s); }, ms);

// ---- A vocal track singing あ さ く ら, a beat each from 1 s (120 BPM) ------------------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const added = await app.send({ type: "track.add", kind: "vocal" });
await app.send({ type: "vocal.setVoice", trackId: added.id, path: voice });
const clipReply = await app.send({ type: "clip.addMidi", trackId: added.id, start: 1, length: 4 });
const lyrics = ["あ", "さ", "く", "ら"];
await app.send({
  type: "clip.setNotes", id: clipReply.id, action: "Notes",
  notes: lyrics.map((lyric, i) => ({ pitch: 64 + i, start: i, length: 1, velocity: 100, lyric })),
});
check("the phrase renders", await settle((s) => phonemesOf(s).filter(Boolean).length === 4));
let s = await state();
const before = phonemesOf(s);

const clipBox = await rect(`[data-clip-id="${clipReply.id}"]`);
await dblclick(clipBox.left + 30, clipBox.top + 30);
check("the clip opens in the Vocal Editor", await waitFor(async () => (await rect(".pr-lane-tabs")) !== null, 5000));

// ---- The Sounds lane shows each note's sound ------------------------------------------------
const tab = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-lane-tabs [role=tab]')].find(b => b.textContent === 'Sounds')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
check("a UTAU voice has a Sounds lane", tab !== null);
await click(tab.left + 10, tab.top + 8);
check("the lane shows the sound each note starts", await waitFor(async () => (await blockNames()) === "あ さ く ら", 5000), await blockNames());

// ---- Drag さ's left edge: its consonant starts earlier, the vowel stays on the note ------------
const sa = await block("さ");
const pxPerBeat = await app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.pr-grid')).getPropertyValue('--beat'))`);
const moveBy = 12; // px to the left
await drag([[sa.r.left + 2, sa.r.top + sa.r.height / 2], [sa.r.left - 4, sa.r.top + sa.r.height / 2], [sa.r.left + 2 - moveBy, sa.r.top + sa.r.height / 2]]);
const expectedMs = (moveBy / pxPerBeat) * 500; // 0.5 s a beat
s = await state();
const saEdit = notesOf(s)[1].sounds?.[0];
check("dragging the edge sets a lead edit on that note only", saEdit && Math.abs(saEdit.lead - expectedMs) < 2 && notesOf(s)[1].soundsFor === "さ" && !notesOf(s)[0].sounds,
  `${JSON.stringify(notesOf(s)[1].sounds)}, expected ${expectedMs.toFixed(1)} ms (${pxPerBeat} px a beat)`);
check("after rendering, さ starts that much earlier",
  await settle((s) => Math.abs(phonemesOf(s)[1].lead - before[1].lead - expectedMs / 1000) < 0.002),
  `${before[1].lead.toFixed(4)} -> ${(await state()).tracks.find((t) => t.kind === "vocal").vocal.phonemes[clipReply.id][1].lead.toFixed(4)}`);
check("the block shows it was edited", (await block("さ"))?.edited === "true");

await key("z", "KeyZ", 90, CTRL);
check("undo takes the edit back in one step", await settle((s) => !notesOf(s)[1].sounds && Math.abs(phonemesOf(s)[1].lead - before[1].lead) < 0.0005));

// ---- Click く and pick た from the voice's sounds ------------------------------------------
const ku = await block("く");
await click(ku.r.left + ku.r.width / 2, ku.r.top + ku.r.height / 2);
check("clicking a sound opens the picker, with its search focused",
  await waitFor(async () => app.evaluate(`document.activeElement?.classList.contains('sound-picker-search') === true`), 3000));
check("the picker lists the voice's sounds, the current one first",
  await waitFor(async () => app.evaluate(`document.querySelector('.sound-picker-option')?.textContent.startsWith('く') === true`), 5000));
await type("た");
check("searching narrows the list", await app.evaluate(`[...document.querySelectorAll('.sound-picker-option')].map(o => o.textContent).join(',') === 'た'`));
await key("Enter", "Enter", 13);
check("Enter picks it and closes the picker", (await rect(".sound-picker")) === null);
check("く now sings た", await settle((s) => notesOf(s)[2].sounds?.[0]?.sound === "た" && phonemesOf(s)[2].alias === "た"));
check("focus is back on the sound's block", await app.evaluate(`document.activeElement?.classList.contains('pr-sound') === true`),
  await app.evaluate(`document.activeElement ? document.activeElement.tagName + "." + document.activeElement.className : "none"`));

// ---- The keyboard: ← starts it earlier, Ctrl+→ lengthens the crossfade, Delete resets ---------
await key("ArrowLeft", "ArrowLeft", 37);
await key("ArrowRight", "ArrowRight", 39, CTRL);
s = await state();
check("← and Ctrl+→ nudge the lead and the crossfade by 5 ms, keeping the picked sound",
  JSON.stringify(notesOf(s)[2].sounds) === JSON.stringify([{ sound: "た", lead: 5, overlap: 5 }]), JSON.stringify(notesOf(s)[2].sounds));
await key("Delete", "Delete", 46);
check("Delete makes the sound automatic again", await settle((s) => !notesOf(s)[2].sounds && phonemesOf(s)[2].alias === "く"));

// ---- Escape leaves the picker without changing anything -------------------------------------
const ra = await block("ら");
await click(ra.r.left + ra.r.width / 2, ra.r.top + ra.r.height / 2);
await waitFor(async () => (await rect(".sound-picker")) !== null, 3000);
await key("Escape", "Escape", 27);
s = await state();
check("Escape closes the picker and changes nothing", (await rect(".sound-picker")) === null && !notesOf(s)[3].sounds);

// ---- Double-click resets an edited sound ----------------------------------------------------
await app.send({
  type: "clip.setNotes", id: clipReply.id, action: "Notes",
  notes: notesOf(await state()).map((n, i) => (i === 3 ? { ...n, sounds: [{ sound: "れ" }], soundsFor: "ら" } : n)),
});
await settle((s) => phonemesOf(s)[3].alias === "れ");
const re = await block("れ");
await dblclick(re.r.left + re.r.width / 2, re.r.top + re.r.height / 2);
check("double-clicking an edited sound resets it", await settle((s) => !notesOf(s)[3].sounds && phonemesOf(s)[3].alias === "ら"));
// (Its picker may have opened on the first click: close it.)
if (await rect(".sound-picker")) await key("Escape", "Escape", 27);

// ---- Saved with the song --------------------------------------------------------------------
await app.send({
  type: "clip.setNotes", id: clipReply.id, action: "Notes",
  notes: notesOf(await state()).map((n, i) => (i === 1 ? { ...n, sounds: [{ sound: "し", lead: 20, overlap: -3 }], soundsFor: "さ" } : n)),
});
check("Save As works", (await app.send({ type: "project.saveAs", path: songPath })).ok);
check("the song reopens", (await app.send({ type: "project.open", path: songPath, discardChanges: true })).ok);
check("the edit is still there, and sung", await settle((s) => {
  const e = notesOf(s)[1].sounds?.[0];
  return e?.sound === "し" && e.lead === 20 && e.overlap === -3 && phonemesOf(s)[1].alias === "し";
}));

// ---- A new lyric is sung automatically ------------------------------------------------------
s = await state();
await app.send({
  type: "clip.setNotes", id: theClip(s).id, action: "Notes",
  notes: notesOf(s).map((n, i) => (i === 1 ? { ...n, lyric: "た" } : n)),
});
check("a note whose lyric changed sings its new lyric, not the picked sound", await settle((s) => phonemesOf(s)[1].alias === "た"));

await key("Escape", "Escape", 27);

// ---- A DiffSinger voice: each phoneme shown, moved, and a word spelled by hand ----------------
// Needs a real DiffSinger voice the user installed (never in the repository), with its own vocoder:
// LABEL_TEST_DS_VOICE=<voice folder>.
const dsVoice = process.env.LABEL_TEST_DS_VOICE;
if (!dsVoice) console.log("SKIP  DiffSinger part (set LABEL_TEST_DS_VOICE to a DiffSinger voice folder)");
else {
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "tempo.set", bpm: 120 });
  const ds = await app.send({ type: "track.add", kind: "vocal" });
  const set = await app.send({ type: "vocal.setVoice", trackId: ds.id, path: dsVoice });
  check("the DiffSinger voice loads", set.ok && set.kind === "diffsinger", JSON.stringify(set));
  const dsClip = await app.send({ type: "clip.addMidi", trackId: ds.id, start: 1, length: 4 });
  await app.send({ type: "clip.setNotes", id: dsClip.id, action: "Notes",
    notes: ["か", "さ"].map((lyric, i) => ({ pitch: 64 + 2 * i, start: i * 2, length: 2, velocity: 100, lyric })) });
  const sung = (s) => phonemesOf(s).map((p) => (p?.sounds ?? []).map((x) => x.alias).join(" "));
  check("it sings, each phoneme listed under its note", await settle((s) => sung(s).join(" | ") === "k a | s a", 180000), JSON.stringify(sung(await state())));

// Auditions (Vocal Pro step 5): a DiffSinger track sings a placed or dragged note (a tone while the
// voice helper does); it used to answer "skipped".
const heard = await app.send({ type: "track.audition", id: ds.id, pitch: 64, durationMs: 420, lyric: "ka", clipId: dsClip.id });
check("a DiffSinger note is auditioned, not skipped", heard.ok && !heard.skipped, JSON.stringify(heard));

  const dsBox = await rect(`[data-clip-id="${dsClip.id}"]`);
  await dblclick(dsBox.left + 30, dsBox.top + 30);
  await waitFor(async () => (await rect(".pr-lane-tabs")) !== null, 5000);
  const dsTab = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-lane-tabs [role=tab]')].find(b => b.textContent === 'Sounds')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  check("a DiffSinger voice has a Sounds lane too", dsTab !== null);
  if (dsTab) await click(dsTab.left + 10, dsTab.top + 8);
  check("the lane shows each phoneme", await waitFor(async () => (await blockNames()) === "k a s a", 5000), await blockNames());
  check("with no crossfade handles", await app.evaluate(`document.querySelectorAll('.pr-sound-fade-handle').length === 0`));

  // Drag the "s" of さ 12 px earlier: the "a" before it ends there.
  const before = phonemesOf(await state());
  const sBlock = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-sound')].filter(b => b.querySelector('.pr-sound-name').textContent === 's')[0].getBoundingClientRect())`).then(JSON.parse);
  const px = await app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.pr-grid')).getPropertyValue('--beat'))`);
  await drag([[sBlock.left + 2, sBlock.top + 8], [sBlock.left - 4, sBlock.top + 8], [sBlock.left - 10, sBlock.top + 8]]);
  const movedMs = (12 / px) * 500;
  check("dragging a phoneme sets its lead", Math.abs((notesOf(await state())[1].sounds?.[0]?.lead ?? 0) - movedMs) < 2, JSON.stringify(notesOf(await state())[1]));
  check("after singing again, it starts that much earlier",
    await settle((s) => Math.abs(phonemesOf(s)[1].sounds[0].lead - before[1].sounds[0].lead - movedMs / 1000) < 0.03, 180000),
    `${before[1].sounds[0].lead.toFixed(3)} -> ${phonemesOf(await state())[1].sounds[0].lead.toFixed(3)} (expected +${(movedMs / 1000).toFixed(3)}; DiffSinger works in ~12 ms frames)`);

  // Click "k" of か: spell the word "t a" instead.
  const kBlock = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-sound')].find(b => b.querySelector('.pr-sound-name').textContent === 'k').getBoundingClientRect())`).then(JSON.parse);
  await click(kBlock.left + kBlock.width / 2, kBlock.top + 8);
  check("clicking a phoneme opens the word's spelling, with its phonemes",
    await waitFor(async () => app.evaluate(`document.activeElement?.value === "k a"`), 5000),
    await app.evaluate(`document.activeElement?.value ?? document.activeElement?.tagName`));
  await waitFor(async () => app.evaluate(`document.querySelectorAll('.spelling-phonemes button').length > 0`), 5000);
  check("it lists the voice's phonemes", await app.evaluate(`[...document.querySelectorAll('.spelling-phonemes button')].some(b => b.textContent === 't')`));
  await app.evaluate(`(() => { const f = document.activeElement; f.select(); })()`);
  await type("t a xq");
  check("a phoneme the voice doesn't have is named, and the spelling can't be used",
    await app.evaluate(`document.querySelector('.spelling-editor .sound-picker-note').textContent.includes('“xq”') && document.querySelector('.spelling-actions .primary').disabled`));
  await key("Backspace", "Backspace", 8); await key("Backspace", "Backspace", 8); await key("Backspace", "Backspace", 8);
  await key("Enter", "Enter", 13);
  check("Enter spells the word that way", await settle((s) => notesOf(s)[0].sounds?.[0]?.sound === "t a" && sung(s)[0] === "t a", 180000),
    JSON.stringify(sung(await state())));

  // Back to the voice's own spelling.
  // (The lane redraws a moment after the song state says what was sung.)
  await waitFor(async () => (await blockNames()).startsWith("t a"), 5000);
  const tBlock = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-sound')].find(b => b.querySelector('.pr-sound-name').textContent === 't')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  check("the lane shows the new spelling", tBlock !== null, await blockNames());
  await click(tBlock.left + tBlock.width / 2, tBlock.top + 8);
  check("clicking the respelled word opens its spelling", await waitFor(async () => (await rect(".spelling-editor")) !== null, 5000));
  check("which offers Automatic", await waitFor(async () => app.evaluate(`[...document.querySelectorAll('.spelling-actions button')].some(b => b.textContent === 'Automatic')`), 3000),
    await app.evaluate(`JSON.stringify({ buttons: [...document.querySelectorAll('.spelling-actions button')].map(b => b.textContent), field: document.querySelector('.spelling-editor input')?.value })`));
  const auto = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.spelling-actions button')].find(b => b.textContent === 'Automatic')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (!auto) throw new Error("no Automatic button");
  await click(auto.left + 8, auto.top + 8);
  check("Automatic goes back to the voice's spelling", await settle((s) => !notesOf(s)[0].sounds && sung(s)[0] === "k a", 180000), JSON.stringify(sung(await state())));
  await key("Escape", "Escape", 27);
}

console.log(app.logs.filter((l) => /EXCEPTION|error/i.test(l)).join("\n"));
app.close();
