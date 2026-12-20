// Time and pitch step 6: the pitch and notes of a recording. A sung line (generated: harmonics of
// three notes, a silence between the second and third) goes in as an audio clip; clip.pitch gives
// its pitch every 5 ms and its notes (part 1), and Edit Pitch… in the clip's menu shows them
// (part 2). The unit tests (AudioPitchTests) cover the cases; this checks it end to end.
// Usage: node audio-pitch-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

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
  check("…saying how many notes it found", view?.status === "3 notes", view?.status);
  const titles = (view?.notes ?? []).map((n) => n.title.split(",")[0]);
  check("…drawing the A3, C4 and E4 as bars, in order, where they play", titles.join(" ") === "A3 C4 E4"
    && (view.notes[1].x - view.notes[0].x) > 0 && near(view.notes[2].x / view.notes[1].x, 1.2 / 0.5, 0.1), JSON.stringify(view?.notes));
  // Rows are 14 px a semitone: C4's row's middle is 7 px below its top; A3 three rows lower, E4 four higher.
  check("…each on its note's row", view && near(view.notes[1].mid, view.c4 + 7, 1.5) && near(view.notes[0].mid, view.c4 + 7 + 3 * 14, 1.5) && near(view.notes[2].mid, view.c4 + 7 - 4 * 14, 1.5),
    JSON.stringify({ c4: view?.c4, mids: view?.notes?.map((n) => n.mid) }));
  check("…with the pitch curve over them, broken at the silence", view?.curves === 2, String(view?.curves));
  await shot(app, "pitch-view");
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
  await app.evaluate(`document.activeElement?.blur(); true`);
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Delete", code: "Delete", windowsVirtualKeyCode: 46 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Delete", code: "Delete", windowsVirtualKeyCode: 46 });
  await sleep(500);
  const st = (await app.send({ type: "project.state" })).state;
  const left = st.tracks.flatMap((t) => t.clips).some((c) => c.id === id);
  check("with the view open, Delete still deletes the selected clip (and the view closes with it)",
    opened && !left && !(await app.evaluate(`!!document.querySelector('section.pitch-view')`)), JSON.stringify({ opened, left }));
} finally {
  await app.send({ type: "project.new", discardChanges: true });
}

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
