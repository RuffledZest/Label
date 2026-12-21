// Time and pitch step 6: the pitch and notes of a recording. A sung line (generated: harmonics of
// three notes, a silence between the second and third) goes in as an audio clip; clip.pitch gives
// its pitch every 5 ms and its notes (part 1), and Edit Pitch… in the clip's menu shows them
// (part 2). The unit tests (AudioPitchTests) cover the cases; this checks it end to end.
// Usage: node audio-pitch-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep, toolbarOverflow } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "audio-pitch");
fs.mkdirSync(scratch, { recursive: true });
const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const near = (a, b, tolerance) => Math.abs(a - b) <= tolerance;

/** A (57) for 0.5 s, C (60) for 0.5 s legato, 0.2 s of silence, E (64) for 0.6 s; 48 kHz mono. */
function writeSung(file) {
  const rate = 48000;
  const line = [[57, 0.5], [60, 0.5], [0, 0.2], [64, 0.6]];
  const samples = [];
  let phase = 0;
  line.forEach(([midi, seconds], k) => {
    const n = Math.round(seconds * rate);
    const hz = 440 * 2 ** ((midi - 69) / 12);
    // 10 ms fades where singing starts or stops (not between the legato notes).
    const fadeIn = k === 0 || !line[k - 1][0], fadeOut = k === line.length - 1 || !line[k + 1][0];
    for (let i = 0; i < n; i++) {
      if (!midi) { samples.push(0); continue; }
      phase += (2 * Math.PI * hz) / rate;
      let v = 0;
      for (let h = 1; h * hz < 5000; h++) v += Math.sin(h * phase) / h;
      let level = 0.25;
      if (fadeIn) level *= Math.min(1, i / (0.01 * rate));
      if (fadeOut) level *= Math.min(1, (n - i) / (0.01 * rate));
      samples.push(level * v);
    }
  });
  const buf = Buffer.alloc(44 + samples.length * 2);
  buf.write("RIFF", 0); buf.writeUInt32LE(36 + samples.length * 2, 4); buf.write("WAVE", 8);
  buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(1, 22);
  buf.writeUInt32LE(rate, 24); buf.writeUInt32LE(rate * 2, 28); buf.writeUInt16LE(2, 32); buf.writeUInt16LE(16, 34);
  buf.write("data", 36); buf.writeUInt32LE(samples.length * 2, 40);
  samples.forEach((s, i) => buf.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(s * 32767))), 44 + i * 2));
  fs.writeFileSync(file, buf);
  return file;
}

/** One 2 s A3 (57) that wanders slowly 40 cents up and down (0.4·sin(πt) semitones); 48 kHz mono. */
function writeDrifting(file) {
  const rate = 48000, n = 2 * rate;
  const buf = Buffer.alloc(44 + n * 2);
  buf.write("RIFF", 0); buf.writeUInt32LE(36 + n * 2, 4); buf.write("WAVE", 8);
  buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(1, 22);
  buf.writeUInt32LE(rate, 24); buf.writeUInt32LE(rate * 2, 28); buf.writeUInt16LE(2, 32); buf.writeUInt16LE(16, 34);
  buf.write("data", 36); buf.writeUInt32LE(n * 2, 40);
  let phase = 0;
  for (let i = 0; i < n; i++) {
    const hz = 440 * 2 ** ((57 + 0.4 * Math.sin(Math.PI * (i / rate)) - 69) / 12);
    phase += (2 * Math.PI * hz) / rate;
    let v = 0;
    for (let h = 1; h * hz < 5000; h++) v += Math.sin(h * phase) / h;
    const level = 0.25 * Math.min(1, i / (0.01 * rate), (n - i) / (0.01 * rate));
    buf.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(level * v * 32767))), 44 + i * 2);
  }
  fs.writeFileSync(file, buf);
  return file;
}

/** Reads a 32-bit float WAV (an export): channel 0's samples and the rate. */
function readFloatWav(file) {
  const b = fs.readFileSync(file);
  let p = 12, rate = 48000, channels = 2;
  while (p + 8 <= b.length) {
    const id = b.toString("ascii", p, p + 4), size = b.readUInt32LE(p + 4);
    if (id === "fmt ") { channels = b.readUInt16LE(p + 10); rate = b.readUInt32LE(p + 12); }
    if (id === "data") {
      const n = Math.floor(size / 4 / channels), out = new Float32Array(n);
      for (let i = 0; i < n; i++) out[i] = b.readFloatLE(p + 8 + i * channels * 4);
      return { samples: out, rate };
    }
    p += 8 + size + (size % 2);
  }
  throw new Error("no data chunk in " + file);
}

/** The pitch (Hz) around `t` seconds: the first autocorrelation peak near the highest, 80-600 Hz. */
function pitchAt({ samples, rate }, t) {
  const from = Math.round((t - 0.03) * rate), n = Math.round(0.06 * rate);
  const corr = (lag) => {
    let ab = 0, aa = 0, bb = 0;
    for (let i = from; i < from + n; i++) { ab += samples[i] * samples[i + lag]; aa += samples[i] ** 2; bb += samples[i + lag] ** 2; }
    return ab / Math.sqrt(aa * bb || 1);
  };
  const lo = Math.floor(rate / 600), hi = Math.ceil(rate / 80);
  const c = [];
  for (let lag = 0; lag <= hi + 1; lag++) c.push(lag >= lo - 1 ? corr(lag) : 0);
  const best = Math.max(...c.slice(lo, hi + 1));
  for (let lag = lo; lag <= hi; lag++)
    if (c[lag] >= 0.95 * best && c[lag] >= c[lag - 1] && c[lag] >= c[lag + 1]) {
      const shift = (c[lag - 1] - c[lag + 1]) / (2 * (c[lag - 1] - 2 * c[lag] + c[lag + 1]) || 1);
      return rate / (lag + shift);
    }
  return 0;
}
const cents = (hz, want) => Math.abs(1200 * Math.log2(hz / want));
let exportNumber = 0;
async function exportSong() {
  const out = path.join(scratch, `export-${++exportNumber}.wav`);
  fs.rmSync(out, { force: true });
  const r = await app.send({ type: "project.export", format: "wav", bitDepth: 32, sampleRate: 48000, path: out });
  if (!r.ok) throw new Error(r.error);
  return readFloatWav(out);
}

try {
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  const imported = await app.send({ type: "project.import", paths: [writeSung(path.join(scratch, "Sung.wav"))], start: 0 });
  const id = imported.clipIds?.[0];
  check("a sung line comes in as an audio clip", imported.ok && !!id, JSON.stringify(imported));

  const started = Date.now();
  const r = await app.send({ type: "clip.pitch", id });
  const ms = Date.now() - started;
  check("clip.pitch answers", r.ok, r.error ?? `${ms} ms`);
  check("…with the pitch every 5 ms of the 1.8 s file", r.framePeriod === 0.005 && r.hz.length === 361, JSON.stringify({ framePeriod: r.framePeriod, frames: r.hz?.length }));
  const at = (s) => r.hz[Math.round(s / 0.005)];
  check("…220 Hz in the A, 261.6 Hz in the C, 329.6 Hz in the E, none in the silence",
    near(at(0.25), 220, 1) && near(at(0.75), 261.63, 1.2) && at(1.1) === 0 && near(at(1.5), 329.63, 1.5),
    JSON.stringify([at(0.25), at(0.75), at(1.1), at(1.5)]));
  const notes = r.notes ?? [];
  check("…and its three notes, where they are, to a few cents", notes.length === 3
    && near(notes[0].pitch, 57, 0.05) && near(notes[1].pitch, 60, 0.05) && near(notes[2].pitch, 64, 0.05)
    && near(notes[0].start, 0, 0.03) && near(notes[1].start, 0.5, 0.03) && near(notes[1].start + notes[1].length, 1.0, 0.03)
    && near(notes[2].start, 1.2, 0.03) && near(notes[2].start + notes[2].length, 1.8, 0.03), JSON.stringify(notes));

  const again = Date.now();
  const cached = await app.send({ type: "clip.pitch", id });
  check("asking again answers from what was found (no second search)", cached.ok && cached.notes.length === 3 && Date.now() - again < 1000, `${Date.now() - again} ms`);

  const refused = await app.send({ type: "clip.pitch", id: "no-such-clip" });
  check("a clip that isn't there is refused", !refused.ok, refused.error);

  // The view: Edit Pitch… in the clip's ▾ menu.
  const mouse = (type, x, y, buttons) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount: 1 });
  const click = async (x, y) => { await mouse("mousePressed", x, y, 1); await mouse("mouseReleased", x, y, 0); };
  const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  const clipRect = await rectOf(`.clip[data-clip-id="${id}"]`);
  await mouse("mouseMoved", clipRect.x + clipRect.width / 2, clipRect.y + clipRect.height / 2, 0);
  await sleep(200);
  const menuButton = await rectOf(`.clip[data-clip-id="${id}"] .clip-menu-button`);
  await click(menuButton.x + menuButton.width / 2, menuButton.y + menuButton.height / 2);
  await sleep(200);
  const item = await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.trim().startsWith("Edit Pitch"))?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  check("the clip's menu has Edit Pitch…", !!item);
  if (item) await click(item.x + item.width / 2, item.y + item.height / 2);
  let view = null;
  for (let i = 0; i < 80 && !view?.notes; i++) {
    await sleep(100);
    view = await app.evaluate(`(() => {
      const v = document.querySelector('section.pitch-view');
      if (!v) return null;
      const grid = v.querySelector('.pitch-grid').getBoundingClientRect();
      const keys = [...v.querySelectorAll('.pr-key')].map(k => ({ name: k.textContent, top: k.getBoundingClientRect().top }));
      return JSON.stringify({
        label: v.getAttribute('aria-label'),
        status: v.querySelector('.pitch-status')?.textContent,
        notes: [...v.querySelectorAll('.pitch-note')].map(n => { const r = n.getBoundingClientRect(); return { x: r.x - grid.x, w: r.width, mid: r.top + r.height / 2 - grid.y, title: n.title }; }),
        curves: v.querySelectorAll('.pitch-curve polyline').length,
        c4: (keys.find(k => k.name === 'C4')?.top ?? 0) - grid.y,
      });
    })()`).then((t) => (t ? JSON.parse(t) : null));
    if (view && view.notes.length === 0) view.notes = null;
  }
  check("…which opens the clip's pitch view", view?.label === "Pitch: Sung on Sung" || /^Pitch: Sung/.test(view?.label ?? ""), view?.label);
  check("…saying how many notes it found", /^3 notes\b/.test(view?.status ?? ""), view?.status);
  const titles = (view?.notes ?? []).map((n) => n.title.split(",")[0]);
  check("…drawing the A3, C4 and E4 as bars, in order, where they play", titles.join(" ") === "A3 C4 E4"
    && (view.notes[1].x - view.notes[0].x) > 0 && near(view.notes[2].x / view.notes[1].x, 1.2 / 0.5, 0.1), JSON.stringify(view?.notes));
  // Rows are 14 px a semitone: C4's row's middle is 7 px below its top; A3 three rows lower, E4 four higher.
  check("…each on its note's row", view && near(view.notes[1].mid, view.c4 + 7, 1.5) && near(view.notes[0].mid, view.c4 + 7 + 3 * 14, 1.5) && near(view.notes[2].mid, view.c4 + 7 - 4 * 14, 1.5),
    JSON.stringify({ c4: view?.c4, mids: view?.notes?.map((n) => n.mid) }));
  check("…with the pitch curve over them, broken at the silence", view?.curves === 2, String(view?.curves));
  await shot(app, "pitch-view");

  const openPitchView = async () => {
    await mouse("mouseMoved", clipRect.x + clipRect.width / 2, clipRect.y + clipRect.height / 2, 0);
    await sleep(200);
    await click(menuButton.x + menuButton.width / 2, menuButton.y + menuButton.height / 2);
    await sleep(200);
    const at = await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.trim().startsWith("Edit Pitch"))?.getBoundingClientRect() ?? null)`).then(JSON.parse);
    if (at) await click(at.x + at.width / 2, at.y + at.height / 2);
    for (let i = 0; i < 50; i++) {
      await sleep(100);
      if (await app.evaluate(`document.querySelectorAll('section.pitch-view .pitch-note').length === 3`)) return true;
    }
    return false;
  };

  // Part 3: correcting. Drag the C4 up a row: it lands on C♯4 and the clip plays a corrected copy.
  const state = async () => (await app.send({ type: "project.state" })).state;
  const clipNow = async () => (await state()).tracks.flatMap((t) => t.clips).find((c) => c.id === id);
  const before = await exportSong();
  check("as recorded, the export sings 220 Hz (A3) then 261.6 Hz (C4)", cents(pitchAt(before, 0.25), 220) < 10 && cents(pitchAt(before, 0.75), 261.63) < 10,
    `${pitchAt(before, 0.25).toFixed(1)} ${pitchAt(before, 0.75).toFixed(1)}`);
  const peaksBefore = (await clipNow()).peaks.key;
  const noteRect = await app.evaluate(`JSON.stringify([...document.querySelectorAll('section.pitch-view .pitch-note')].find(n => n.title.startsWith('C4'))?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (noteRect) {
    const x = noteRect.x + noteRect.width / 2, y = noteRect.y + noteRect.height / 2;
    await mouse("mouseMoved", x, y, 0);
    await mouse("mousePressed", x, y, 1);
    for (let i = 1; i <= 6; i++) { await mouse("mouseMoved", x, y - (15 * i) / 6, 1); await sleep(16); }
    await mouse("mouseReleased", x, y - 15, 0);
    await sleep(300);
  }
  let c = await clipNow();
  check("dragging the C4 a row up moves it a semitone (one edit over its stretch)", c.pitchEdits.length === 1 && near(c.pitchEdits[0][0], 0.5, 0.03) && c.pitchEdits[0][2] === 1,
    JSON.stringify(c.pitchEdits));
  check("…as one undo step", (await state()).undoName === "Edit Pitch", (await state()).undoName);
  // Exported straight away, while the corrected copy may still be being made: the export waits.
  const after = await exportSong();
  let ready = false;
  for (let i = 0; i < 300 && !ready; i++) { await sleep(100); c = await clipNow(); ready = !c.pitchRendering && c.peaks.key !== peaksBefore; }
  check("…and once its corrected copy is made the clip plays it (a new waveform)", ready, JSON.stringify({ rendering: c.pitchRendering }));
  check("the export now sings C♯4 (277.2 Hz) where the C4 was, the A3 as it was", cents(pitchAt(after, 0.75), 277.18) < 10 && cents(pitchAt(after, 0.25), 220) < 10,
    `${pitchAt(after, 0.25).toFixed(1)} ${pitchAt(after, 0.75).toFixed(1)}`);
  check("…the same length as before", after.samples.length === before.samples.length, `${after.samples.length} vs ${before.samples.length}`);
  const viewNow = await app.evaluate(`JSON.stringify([...document.querySelectorAll('section.pitch-view .pitch-note')].map(n => n.title.split('. Drag')[0]))`).then(JSON.parse);
  check("the view shows it on C♯4, sung as C4", viewNow.some((t) => t.startsWith("C♯4") && t.includes("sung C4")), JSON.stringify(viewNow));
  await shot(app, "pitch-corrected");


  await app.send({ type: "edit.undo" });
  for (let i = 0; i < 50; i++) { await sleep(100); c = await clipNow(); if (c.peaks.key === peaksBefore) break; }
  check("undo puts the C4 back, and the clip plays its recording again", c.pitchEdits.length === 0 && c.peaks.key === peaksBefore, JSON.stringify(c.pitchEdits));
  const undone = await exportSong();
  check("…heard in the export", cents(pitchAt(undone, 0.75), 261.63) < 10, pitchAt(undone, 0.75).toFixed(1));
  await app.send({ type: "edit.redo" });
  for (let i = 0; i < 50; i++) { await sleep(100); c = await clipNow(); if (c.peaks.key !== peaksBefore && !c.pitchRendering) break; }
  check("redo brings the corrected copy back at once (it was made already)", c.pitchEdits.length === 1 && c.peaks.key !== peaksBefore, JSON.stringify(c.pitchEdits));

  // Tune All (Chromatic, 100%) tunes each note from where it is now: the moved C♯4 stays (it's on a semitone).
  const clickButton = async (sel) => {
    const r = await rectOf(sel);
    if (r) await click(r.x + r.width / 2, r.y + r.height / 2);
    await sleep(400);
    return !!r;
  };
  await clickButton("section.pitch-view .text-button[title^='Move every note onto']");
  c = await clipNow();
  check("Tune All keeps a moved note where it was moved (it's on a semitone)", c.pitchEdits.length === 1 && c.pitchEdits[0][2] === 1, JSON.stringify(c.pitchEdits));

  // Compare: the recording plays, the edits stay; again, the copy. Saved first: comparing isn't
  // an edit, so the song stays saved.
  fs.rmSync(path.join(scratch, "Compared.label"), { recursive: true, force: true });
  const saved = await app.send({ type: "project.saveAs", path: path.join(scratch, "Compared.label") });
  await sleep(300);
  check("saved, the song isn't marked edited", saved.ok && (await state()).dirty === false, saved.error);
  c = await clipNow();
  const corrected = c.peaks.key; // its corrected copy, where Save As put it
  // Sets Compare (pressed only if it isn't as wanted: a check that failed may have left it on).
  const compareOn = async (want) => {
    c = await clipNow();
    if (c.pitchComparing !== want) await clickButton("section.pitch-view .text-button[aria-pressed]");
    for (let i = 0; i < 30; i++) { await sleep(100); c = await clipNow(); if (c.pitchComparing === want && (c.peaks.key === corrected) !== want) break; }
  };
  const undoBefore = (await state()).undoName;
  await compareOn(true);
  check("Compare plays the recording as sung, the edit kept", c.pitchComparing && c.peaks.key !== corrected && c.pitchEdits.length === 1,
    JSON.stringify({ comparing: c.pitchComparing, edits: c.pitchEdits }));
  await sleep(500);
  const compared = await state();
  check("…as no undo step, the song still saved", compared.undoName === undoBefore && compared.dirty === false,
    JSON.stringify({ undo: compared.undoName, dirty: compared.dirty }));
  await compareOn(false);
  check("…and pressed again, the corrected copy", !c.pitchComparing && c.peaks.key === corrected, JSON.stringify({ comparing: c.pitchComparing }));
  await sleep(500);
  check("…the song still saved", (await state()).dirty === false);

  // An export while comparing has the corrections, and ends Compare.
  await compareOn(true);
  const comparedExport = await exportSong();
  c = await clipNow();
  check("an export while comparing sings the corrected C♯4, and Compare is off after it",
    cents(pitchAt(comparedExport, 0.75), 277.18) < 10 && !c.pitchComparing && c.peaks.key === corrected,
    JSON.stringify({ hz: pitchAt(comparedExport, 0.75).toFixed(1), comparing: c.pitchComparing }));

  // Closing the view ends Compare.
  await compareOn(true);
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  for (let i = 0; i < 30; i++) { await sleep(100); c = await clipNow(); if (!c.pitchComparing && c.peaks.key === corrected) break; }
  check("closing the view while comparing ends Compare (the corrected copy plays)",
    !(await app.evaluate(`!!document.querySelector('section.pitch-view')`)) && !c.pitchComparing && c.peaks.key === corrected,
    JSON.stringify({ comparing: c.pitchComparing }));
  await openPitchView();

  // A corrected clip pasted plays its corrected copy too.
  await app.send({ type: "clip.copy", ids: [id] });
  const pasted = await app.send({ type: "clip.paste", start: 3 });
  let copyClip = null;
  for (let i = 0; i < 50; i++) {
    await sleep(100);
    copyClip = (await state()).tracks.flatMap((t) => t.clips).find((x) => x.id !== id && x.kind === "audio");
    if (copyClip && copyClip.peaks.key === c.peaks.key && !copyClip.pitchRendering) break;
  }
  check("a pasted copy of the clip keeps its pitch edits and plays the corrected audio", pasted.ok && copyClip?.pitchEdits.length === 1 && copyClip?.peaks.key === c.peaks.key,
    JSON.stringify({ pasted: pasted.ok, edits: copyClip?.pitchEdits, same: copyClip?.peaks.key === c.peaks.key }));
  if (copyClip) await app.send({ type: "clip.delete", ids: [copyClip.id] });
  await sleep(300);

  // A minor: C♯ isn't in it. The C♯4 shows striped, and Tune All brings it to C4 (as near as D, so down).
  const setSelect = async (label, value) => app.evaluate(`(() => {
    const s = [...document.querySelectorAll('section.pitch-view select')].find(x => x.getAttribute('aria-label') === ${JSON.stringify(label)});
    if (!s) return false;
    const set = Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, 'value').set;
    set.call(s, ${JSON.stringify(value)});
    s.dispatchEvent(new Event('change', { bubbles: true }));
    return true;
  })()`);
  await setSelect("Scale", "Minor");
  await sleep(200);
  await setSelect("Key", "9");
  await sleep(300);
  const striped = await app.evaluate(`JSON.stringify([...document.querySelectorAll('section.pitch-view .pitch-note')].map(n => [n.title.split(',')[0], n.dataset.outOfScale]))`).then(JSON.parse);
  check("in A minor, only the C♯4 is marked outside the scale", JSON.stringify(striped) === JSON.stringify([["A3", "false"], ["C♯4", "true"], ["E4", "false"]]), JSON.stringify(striped));
  const keyed = await state();
  check("…and A minor is the song's key (an undo step, saved with the song)", JSON.stringify(keyed.key) === JSON.stringify({ root: 9, scale: "Minor" }) && keyed.undoName === "Set Key" && keyed.dirty,
    JSON.stringify({ key: keyed.key, undo: keyed.undoName, dirty: keyed.dirty }));
  await clickButton("section.pitch-view .text-button[title^='Move every note onto']");
  c = await clipNow();
  check("…and Tune All brings it to C4 (no edits left)", c.pitchEdits.length === 0, JSON.stringify(c.pitchEdits));
  await shot(app, "pitch-scale");
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  await sleep(300);
  check("Escape closes it", !(await app.evaluate(`!!document.querySelector('section.pitch-view')`)));

  // Open again: the arrangement's keys still work on the selected clip (the view takes none).
  await mouse("mouseMoved", clipRect.x + clipRect.width / 2, clipRect.y + clipRect.height / 2, 0);
  await sleep(200);
  await click(menuButton.x + menuButton.width / 2, menuButton.y + menuButton.height / 2);
  await sleep(200);
  const again2 = await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.trim().startsWith("Edit Pitch"))?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (again2) await click(again2.x + again2.width / 2, again2.y + again2.height / 2);
  await sleep(500);
  const opened = await app.evaluate(`!!document.querySelector('section.pitch-view')`);
  // The C♯4 back (Tune All undone), and comparing when the clip is deleted.
  await app.send({ type: "edit.undo" });
  await sleep(300);
  await compareOn(true);
  const comparingAtDelete = c.pitchComparing;
  await app.evaluate(`document.activeElement?.blur(); true`);
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Delete", code: "Delete", windowsVirtualKeyCode: 46 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Delete", code: "Delete", windowsVirtualKeyCode: 46 });
  await sleep(500);
  const st = (await app.send({ type: "project.state" })).state;
  const left = st.tracks.flatMap((t) => t.clips).some((c) => c.id === id);
  check("with the view open, Delete still deletes the selected clip (and the view closes with it)",
    opened && !left && !(await app.evaluate(`!!document.querySelector('section.pitch-view')`)), JSON.stringify({ opened, left }));

  // Undone, it comes back playing its corrected copy, not comparing.
  await app.send({ type: "edit.undo" });
  for (let i = 0; i < 30; i++) { await sleep(100); c = await clipNow(); if (c && !c.pitchComparing && c.peaks.key === corrected) break; }
  check("a clip deleted while comparing comes back (undo) playing its corrected copy, not comparing",
    comparingAtDelete && c && c.pitchEdits.length === 1 && !c.pitchComparing && c.peaks.key === corrected,
    JSON.stringify({ comparingAtDelete, back: !!c, edits: c?.pitchEdits, comparing: c?.pitchComparing, corrected: c?.peaks.key === corrected }));

  // Drift: a long A3 wandering 40 cents up and down. Flatten Drift holds it on A3 (in the view and
  // in the export); F on the note puts it back as sung.
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  const driftImport = await app.send({ type: "project.import", paths: [writeDrifting(path.join(scratch, "Drifting.wav"))], start: 0 });
  const driftId = driftImport.clipIds?.[0];
  check("a new song has no key", (await state()).key === null, JSON.stringify((await state()).key));
  const driftClip = async () => (await state()).tracks.flatMap((t) => t.clips).find((x) => x.id === driftId);
  const asSung = await exportSong();
  const sungAt = [0.5, 1.0, 1.5].map((t) => pitchAt(asSung, t));
  check("a drifting A3 comes in, sung 40 cents sharp at 0.5 s and 40 flat at 1.5 s",
    driftImport.ok && cents(sungAt[0], 220 * 2 ** (0.4 / 12)) < 8 && cents(sungAt[2], 220 * 2 ** (-0.4 / 12)) < 8, sungAt.map((h) => h.toFixed(1)).join(" "));
  const driftRect = await rectOf(`.clip[data-clip-id="${driftId}"]`);
  await mouse("mouseMoved", driftRect.x + driftRect.width / 2, driftRect.y + driftRect.height / 2, 0);
  await sleep(200);
  const driftMenu = await rectOf(`.clip[data-clip-id="${driftId}"] .clip-menu-button`);
  await click(driftMenu.x + driftMenu.width / 2, driftMenu.y + driftMenu.height / 2);
  await sleep(200);
  const driftItem = await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.trim().startsWith("Edit Pitch"))?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (driftItem) await click(driftItem.x + driftItem.width / 2, driftItem.y + driftItem.height / 2);
  for (let i = 0; i < 80; i++) {
    await sleep(100);
    if (await app.evaluate(`document.querySelectorAll('section.pitch-view .pitch-note').length === 1`)) break;
  }
  // How far the drawn curve goes up and down in the note's middle (0.4-1.6 s), in rows (semitones).
  const curveSpan = () => app.evaluate(`(() => {
    const line = document.querySelector('section.pitch-view .pitch-curve polyline');
    const note = document.querySelector('section.pitch-view .pitch-note');
    if (!line || !note) return -1;
    const pts = line.getAttribute('points').trim().split(' ').map(p => p.split(',').map(Number));
    const x0 = pts[0][0], x1 = pts[pts.length - 1][0];
    const mid = pts.filter(([x]) => x > x0 + 0.2 * (x1 - x0) && x < x0 + 0.8 * (x1 - x0)).map(([, y]) => y);
    return (Math.max(...mid) - Math.min(...mid)) / 14;
  })()`);
  const spanBefore = await curveSpan();
  check("the view shows one note, its curve wandering about 0.8 of a semitone", near(spanBefore, 0.8, 0.15), spanBefore.toFixed(2));

  await clickButton("section.pitch-view .text-button[title^='Flatten all']");
  let dc = await driftClip();
  const wasFlattened = dc.pitchEdits.length === 1 && dc.pitchEdits[0][2] === 0 && dc.pitchEdits[0][3] === 1;
  check("Flatten Drift (100%) flattens the note: one edit, moved 0, drift 1", wasFlattened, JSON.stringify(dc.pitchEdits));
  const spanAfter = await curveSpan();
  const flatView = await app.evaluate(`JSON.stringify({ flattened: document.querySelector('section.pitch-view .pitch-note')?.dataset.flattened, status: document.querySelector('section.pitch-view .pitch-status')?.textContent })`).then(JSON.parse);
  check("…the curve drawn level (under a tenth of a semitone), the note marked flattened",
    spanAfter >= 0 && spanAfter < 0.1 && flatView.flattened === "true", JSON.stringify({ span: spanAfter.toFixed(3), ...flatView }));
  const flattened = await exportSong();
  const flatAt = [0.5, 1.0, 1.5].map((t) => pitchAt(flattened, t));
  check("…and the export holds it on A3 (220 Hz, within 12 cents all along)", flatAt.every((h) => cents(h, 220) < 12), flatAt.map((h) => h.toFixed(1)).join(" "));
  await shot(app, "pitch-drift");
  const barOut = await toolbarOverflow(app, "section.pitch-view .piano-roll-bar", [1280, 960], (width) => shot(app, `pitch-bar-${width}`));
  check("no button of the pitch view's bar is cut off, at the window's first and narrowest widths", barOut.length === 0, barOut.join("; "));
  for (let i = 0; i < 300; i++) { dc = await driftClip(); if (!dc.pitchRendering) break; await sleep(100); }
  const flatPeaks = dc.peaks.key;

  // F on the focused note: as sung again (one undo step); undo flattens it again, playing the copy made.
  await app.evaluate(`document.querySelector('section.pitch-view .pitch-note')?.focus(); true`);
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "f", code: "KeyF", text: "f", windowsVirtualKeyCode: 70 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "f", code: "KeyF", windowsVirtualKeyCode: 70 });
  await sleep(400);
  dc = await driftClip();
  check("F on the flattened note puts it back as sung (no edits)", wasFlattened && dc.pitchEdits.length === 0, JSON.stringify(dc.pitchEdits));
  await app.send({ type: "edit.undo" });
  for (let i = 0; i < 50; i++) { await sleep(100); dc = await driftClip(); if (dc?.peaks.key === flatPeaks) break; }
  check("…undone, flattened again, playing the copy already made", dc?.pitchEdits.length === 1 && dc.pitchEdits[0][3] === 1 && dc.peaks.key === flatPeaks,
    JSON.stringify(dc?.pitchEdits));
} finally {
  await app.send({ type: "project.new", discardChanges: true });
}

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
