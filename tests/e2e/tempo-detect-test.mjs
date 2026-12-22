// Time and pitch step 4: a file's tempo, detected in the background. The first audio file put
// into an empty song offers its tempo in the status bar; Clip Tempo… shows what a file sounds
// like; Settings → Editing turns the offer off. The unit tests (TempoDetectionTests) check the
// detector itself; this checks the window.
// Usage: node tempo-detect-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "tempo-detect");
fs.mkdirSync(scratch, { recursive: true });
const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 8000) => {
  for (let t = 0; t < ms; t += 100) {
    if (await fn()) return true;
    await sleep(100);
  }
  return false;
};
const mouse = (type, x, y, buttons) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount: 1 });
const click = async (x, y) => { await mouse("mousePressed", x, y, 1); await mouse("mouseReleased", x, y, 0); };
const clickSel = async (sel) => {
  const r = await app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (r) await click(r.x + r.width / 2, r.y + r.height / 2);
  return !!r;
};
const offerText = () => app.evaluate(`document.querySelector(".tempo-offer-text")?.textContent ?? null`);
/** The ÷2/×2/×2/3/×3/2 button `label` inside `scope`: its box and whether it's off, or null. */
const stepButton = (scope, label) =>
  app.evaluate(`(() => { const b = [...document.querySelectorAll(${JSON.stringify(scope + " .tempo-step")})].find((b) => b.textContent === ${JSON.stringify(label)});
    return JSON.stringify(b ? { ...b.getBoundingClientRect().toJSON(), disabled: b.disabled } : null); })()`).then(JSON.parse);
const clickStep = async (scope, label) => {
  const b = await stepButton(scope, label);
  if (b) await click(b.x + b.width / 2, b.y + b.height / 2);
  await sleep(150);
  return !!b;
};
const offerButton = () => app.evaluate(`document.querySelector(".tempo-offer-use")?.textContent ?? null`);

/** A stereo 16-bit beat: a kick on every beat, a hi-hat on every eighth, `bars` bars at `bpm`. */
function writeBeat(file, bpm, bars) {
  const rate = 44100, beat = 60 / bpm, n = Math.round(bars * 4 * beat * rate);
  const samples = new Float32Array(n);
  let seed = 42;
  const random = () => ((seed = (seed * 1103515245 + 12345) & 0x7fffffff) / 0x7fffffff) * 2 - 1;
  for (let eighth = 0; eighth < bars * 8; eighth++) {
    const at = Math.round((eighth * beat * rate) / 2), kick = eighth % 2 === 0;
    const length = Math.round((kick ? 0.25 : 0.05) * rate);
    for (let i = 0; i < length && at + i < n; i++) {
      const t = i / rate;
      samples[at + i] += kick
        ? 0.9 * Math.exp(-t * 18) * Math.sin(2 * Math.PI * (50 + 80 * Math.exp(-t * 40)) * t)
        : 0.3 * Math.exp(-t * 90) * random();
    }
  }
  const buf = Buffer.alloc(44 + n * 4);
  buf.write("RIFF", 0); buf.writeUInt32LE(36 + n * 4, 4); buf.write("WAVE", 8);
  buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(2, 22);
  buf.writeUInt32LE(rate, 24); buf.writeUInt32LE(rate * 4, 28); buf.writeUInt16LE(4, 32); buf.writeUInt16LE(16, 34);
  buf.write("data", 36); buf.writeUInt32LE(n * 4, 40);
  for (let i = 0; i < n; i++) {
    const v = Math.max(-32767, Math.min(32767, Math.round(samples[i] * 32767)));
    buf.writeInt16LE(v, 44 + i * 4);
    buf.writeInt16LE(v, 46 + i * 4);
  }
  fs.writeFileSync(file, buf);
  return file;
}

const settingsBefore = (await app.send({ type: "editing.settings" })).offerTempo;
try {
  const beatFile = writeBeat(path.join(scratch, "Beat.wav"), 120, 8);

  // Into an empty song at 100 BPM: the offer comes once the tempo is found.
  await app.send({ type: "editing.set", offerTempo: true });
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  await app.send({ type: "tempo.set", bpm: 100 });
  const imported = await app.send({ type: "project.import", paths: [beatFile], start: 0 });
  const id = imported.clipIds?.[0];
  check("a 120 BPM beat is imported into an empty song at 100 BPM", imported.ok && !!id);
  check("the status bar offers its tempo", await waitFor(async () => (await offerText()) !== null), String(await offerText()));
  check("…120 BPM", /sounds like 120 BPM/.test((await offerText()) ?? ""), String(await offerText()));
  await shot(app, "tempo-offer");

  // ÷2, ×2, ×2/3, ×3/2 step what the offer sets, and chain exactly.
  check("×3/2 in the offer makes it Set Song to 180 BPM", (await clickStep(".tempo-offer", "×3/2")) && (await offerButton()) === "Set Song to 180 BPM", String(await offerButton()));
  check("…and ×2/3 brings it back to 120", (await clickStep(".tempo-offer", "×2/3")) && (await offerButton()) === "Set Song to 120 BPM", String(await offerButton()));
  check("…without touching the song's tempo", (await state()).bpm === 100, String((await state()).bpm));
  check("×3/2 again", (await clickStep(".tempo-offer", "×3/2")) && (await offerButton()) === "Set Song to 180 BPM", String(await offerButton()));

  check("Set Song to 180 BPM sets the song's tempo to the stepped one", (await clickSel(".tempo-offer-use")) && (await waitFor(async () => Math.abs((await state()).bpm - 180) < 1e-6)),
    String((await state()).bpm));
  check("…as one undo step", (await state()).undoName === "Change Tempo", (await state()).undoName);
  check("…and the offer goes", (await waitFor(async () => (await offerText()) === null)));

  // Clip Tempo… shows what the file sounds like, and Use puts it in the field.
  await app.send({ type: "edit.undo" });
  const r = await app.evaluate(`JSON.stringify(document.querySelector('.clip[data-clip-id="${id}"]').getBoundingClientRect())`).then(JSON.parse);
  await mouse("mouseMoved", r.x + r.width / 2, r.y + r.height / 2, 0);
  await sleep(200);
  await clickSel(`.clip[data-clip-id="${id}"] .clip-menu-button`);
  await waitFor(() => app.evaluate(`[...document.querySelectorAll("[role^=menuitem]")].some(b => b.textContent.trim().startsWith("Clip Tempo"))`));
  await sleep(50); // laid out
  const item = await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.trim().startsWith("Clip Tempo"))?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (item) await click(item.x + item.width / 2, item.y + item.height / 2);
  const detected = () => app.evaluate(`document.querySelector("dialog[open] .clip-tempo-detected")?.textContent ?? null`);
  check("Clip Tempo… says what the file sounds like", await waitFor(async () => /sounds like 120 BPM/.test((await detected()) ?? "")), String(await detected()));
  await clickSel("dialog[open] .clip-tempo-use");
  await sleep(150);
  const field = await app.evaluate(`document.querySelector("dialog[open] .clip-tempo-field input")?.value ?? null`);
  check("…and Use puts it in the tempo field", field === "120", String(field));
  const fieldNow = () => app.evaluate(`document.querySelector("dialog[open] .clip-tempo-field input")?.value ?? null`);
  check("×2 in Clip Tempo doubles the field", (await clickStep("dialog[open]", "×2")) && (await fieldNow()) === "240", String(await fieldNow()));
  check("…and ×2 is off where it would pass 400 BPM", (await stepButton("dialog[open]", "×2"))?.disabled === true);
  check("…and ÷2 halves it back", (await clickStep("dialog[open]", "÷2")) && (await fieldNow()) === "120", String(await fieldNow()));
  check("…and ×2/3 makes it 80", (await clickStep("dialog[open]", "×2/3")) && (await fieldNow()) === "80", String(await fieldNow()));
  await clickSel("dialog[open] .dialog-button-primary");
  await sleep(300);
  const clip = (await state()).tracks.flatMap((t) => t.clips).find((c) => c.id === id);
  check("…so the clip follows the song's tempo, played at the stepped 80", clip?.followTempo && Math.abs(clip.bpm - 80) < 0.01, JSON.stringify({ followTempo: clip?.followTempo, bpm: clip?.bpm }));

  // A file that isn't the first in the song: no offer.
  const second = await app.send({ type: "project.import", paths: [writeBeat(path.join(scratch, "Beat2.wav"), 90, 4)], start: 20 });
  await sleep(2500);
  check("a file put into a song that has clips offers nothing", second.ok && (await offerText()) === null, String(await offerText()));

  // A stale offer goes: when its clip is undone, and when another song starts.
  const songBefore = (await state()).song;
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  check("a new song counts up the song number", (await state()).song > songBefore, `${songBefore} -> ${(await state()).song}`);
  await app.send({ type: "tempo.set", bpm: 100 });
  await app.send({ type: "project.import", paths: [writeBeat(path.join(scratch, "Beat4.wav"), 120, 8)], start: 0 });
  check("an import into an empty song offers its tempo again", await waitFor(async () => (await offerText()) !== null));
  await app.send({ type: "edit.undo" });
  check("…and the offer goes when the import is undone", await waitFor(async () => (await offerText()) === null, 3000), String(await offerText()));
  // A new song at the same tempo as the old one: only the song number tells the offer is stale.
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  const newSongBpm = (await state()).bpm;
  await app.send({ type: "project.import", paths: [writeBeat(path.join(scratch, "Beat5.wav"), 100, 8)], start: 0 });
  check("an offer comes for the next import", await waitFor(async () => (await offerText()) !== null), `song at ${newSongBpm}`);
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  check("…and goes when another song starts at the same tempo", (await state()).bpm === newSongBpm && (await waitFor(async () => (await offerText()) === null, 3000)),
    `${(await state()).bpm} BPM, ${await offerText()}`);

  // A tempo found after the song changed isn't offered at all (the engine drops it), even when the
  // next song has a clip with the same id: a long file, a new song at once with a short file in
  // it, and the engine's events counted in the page.
  await app.evaluate(`window.__tempoOffers = []; window.__JUCE__.backend.addEventListener("tempo.offer", (p) => window.__tempoOffers.push(p)); true`);
  await sleep(300);
  const long = await app.send({ type: "project.import", paths: [writeBeat(path.join(scratch, "Long.wav"), 100, 160)], start: 0 });
  await app.send({ type: "project.new", discardChanges: true });
  const next = await app.send({ type: "project.import", paths: [writeBeat(path.join(scratch, "Next.wav"), 100, 8)], start: 0 });
  check("an offer comes for the next song's file", await waitFor(async () => /^Next/.test((await offerText()) ?? ""), 20000), String(await offerText()));
  const offers = JSON.parse(await app.evaluate(`JSON.stringify(window.__tempoOffers)`));
  check("…and the earlier song's file, found later, isn't offered", offers.length === 1 && offers[0].name.startsWith("Next"),
    `${JSON.stringify(offers.map((o) => o.name))}, clip ids ${long.clipIds?.[0]} / ${next.clipIds?.[0]}`);

  // Offers off (Settings → Editing): an empty song gets none.
  await app.send({ type: "editing.set", offerTempo: false });
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  await app.send({ type: "tempo.set", bpm: 100 });
  await app.send({ type: "project.import", paths: [writeBeat(path.join(scratch, "Beat3.wav"), 120, 8)], start: 0 });
  await sleep(3000);
  check("with the setting off, importing offers nothing", (await offerText()) === null, String(await offerText()));
} finally {
  await app.send({ type: "editing.set", offerTempo: settingsBefore ?? true });
  await app.send({ type: "project.new", discardChanges: true });
}

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
