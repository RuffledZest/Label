// How smooth Label's window is while it's used: does what a user does with the mouse (scroll, zoom,
// drag a clip, draw and drag notes, move a fader) in a running Label and times every frame drawn.
//
// Usage: node tools/perf/ui-smoothness.mjs [path/to/Label.exe] [--song song.label] [--out file.json]
//
// Without --song it uses the demo song. Make a big one with
// `node tools/perf/session-perf.mjs --tracks 60 --save <song.label>`; a copy is opened, never the
// song itself. Like the other tools here it launches Label (the Release build if there is one),
// closes it at the end, and must not be run while someone is using Label. Windows only (DevTools).
//
// Figures, per action: the time between frames (middle, 95th percentile, worst), how many frames
// came late (over 1.5 times the display's own interval), and how long a mouse event took to be
// handled. An action during which nothing moved on screen is reported as such, not as smooth.
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { spawn } from "node:child_process";
import { connect, port, sleep, timingEnv } from "../../tests/e2e/cdp.mjs";
import { appName, buildDir, defaultApp, isRunning, kill, recoveryFolder } from "../../tests/e2e/platform.mjs";

const args = process.argv.slice(2);
const option = (name) => {
  const i = args.indexOf(`--${name}`);
  return i >= 0 ? args[i + 1] : undefined;
};
const positional = args.filter((a, i) => !a.startsWith("--") && !["--song", "--out"].includes(args[i - 1]));
const releaseApp = path.join(buildDir, "engine", "LabelApp_artefacts", "Release", appName);
const exe = path.resolve(positional[0] ?? (fs.existsSync(releaseApp) ? releaseApp : defaultApp));
const song = option("song") && path.resolve(option("song"));

const stop = (why) => { console.error(why); process.exit(2); };
if (process.platform !== "win32") stop("Windows only: it measures through WebView2's DevTools port.");
if (song && !fs.existsSync(path.join(song, "project.json"))) stop(`No song at ${song}.`);
if (isRunning()) stop("Label is running. Close it first.");
if (!fs.existsSync(exe)) stop(`No Label at ${exe}. Build it first.`);
if (fs.existsSync(recoveryFolder) && fs.readdirSync(recoveryFolder).length > 0)
  stop(`Label has a song to recover (${recoveryFolder}): open Label and restore or discard it first.`);

const work = fs.mkdtempSync(path.join(os.tmpdir(), "label-smooth-"));
const started = Date.now();
spawn(exe, [], { env: timingEnv, detached: true, stdio: "ignore" }).unref();
for (let t = 0; t < 60000; t += 100) {
  try {
    const pages = await (await fetch(`http://127.0.0.1:${port}/json`)).json();
    if (pages.some((p) => p.type === "page" && p.url !== "about:blank")) break;
  } catch {}
  await sleep(100);
}

let app;
let failed = false;
const results = [];
try {
  app = await connect();
  const readyMs = Date.now() - started;
  await run(readyMs);
} catch (e) {
  failed = true;
  console.error(e?.stack ?? String(e));
} finally {
  try { await app?.send({ type: "project.new", discardChanges: true }); app?.close(); } catch {}
  kill();
  await sleep(1000);
  fs.rmSync(recoveryFolder, { recursive: true, force: true });
  fs.rmSync(work, { recursive: true, force: true });
}
process.exit(failed ? 1 : 0);

async function run(readyMs) {
  const send = async (command) => {
    const r = await app.send(command);
    if (r?.ok === false) throw new Error(`${command.type}: ${r.error}`);
    return r;
  };
  const rect = async (sel) => {
    const r = JSON.parse(await app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`));
    if (!r) throw new Error(`Nothing on screen matches ${sel}`);
    return r;
  };
  const input = async (params) => {
    const t = performance.now();
    await app.call("Input.dispatchMouseEvent", { button: "none", buttons: 0, ...params });
    handled.push(performance.now() - t);
  };
  let handled = [];
  const press = (x, y, clickCount = 1) => input({ type: "mousePressed", x, y, button: "left", buttons: 1, clickCount });
  const release = (x, y, clickCount = 1) => input({ type: "mouseReleased", x, y, button: "left", clickCount });
  const moveTo = (x, y) => input({ type: "mouseMoved", x, y, button: "left", buttons: 1 });

  if (song) {
    const copy = path.join(work, path.basename(song));
    fs.cpSync(song, copy, { recursive: true });
    await send({ type: "project.open", path: copy, discardChanges: true });
  } else await send({ type: "project.new", template: "demo", discardChanges: true });
  await sleep(3000);
  const state = async () => (await send({ type: "project.state" })).state;
  const s = await state();
  const clips = s.tracks.flatMap((t) => t.clips ?? []);

  await app.evaluate(`(() => {
    const m = (window.__frames = { on: false, times: [], long: [] });
    const tick = (t) => { if (m.on) m.times.push(t); requestAnimationFrame(tick); };
    requestAnimationFrame(tick);
    new PerformanceObserver((l) => { if (m.on) for (const e of l.getEntries()) m.long.push(e.duration); }).observe({ entryTypes: ["longtask"] });
  })()`);
  const at = (list, p) => [...list].sort((a, b) => a - b)[Math.min(list.length - 1, Math.floor(list.length * p))] ?? 0;
  const collect = async (act) => {
    handled = [];
    await app.evaluate("__frames.times = []; __frames.long = []; __frames.on = true");
    await act();
    const raw = JSON.parse(await app.evaluate("__frames.on = false; JSON.stringify(__frames)"));
    return { gaps: raw.times.slice(1).map((t, i) => t - raw.times[i]), long: raw.long };
  };

  // The display's own interval, with nothing going on.
  const idle = await collect(() => sleep(1500));
  const interval = at(idle.gaps, 0.5);

  /** probe: page code whose value must change, or the action did nothing. */
  async function measure(name, act, probe) {
    const before = probe && await app.evaluate(probe);
    const { gaps, long } = await collect(act);
    const moved = !probe || before !== await app.evaluate(probe);
    const late = gaps.filter((g) => g > interval * 1.5).length;
    const r = { name, moved, frames: gaps.length, medianMs: at(gaps, 0.5), p95Ms: at(gaps, 0.95), worstMs: Math.max(0, ...gaps),
                late, latePercent: gaps.length ? (100 * late) / gaps.length : 0, longTasks: long.length, longestTaskMs: Math.max(0, ...long),
                inputP95Ms: at(handled, 0.95) };
    results.push(r);
    console.log(`${name.padEnd(34)} ${r.medianMs.toFixed(1).padStart(6)} ${r.p95Ms.toFixed(1).padStart(7)} ${r.worstMs.toFixed(0).padStart(7)} ${`${r.latePercent.toFixed(0)}%`.padStart(6)} ${r.longestTaskMs.toFixed(0).padStart(8)} ${r.inputP95Ms.toFixed(1).padStart(8)}${moved ? "" : "   NOTHING MOVED"}`);
  }
  console.log(`${path.basename(path.dirname(exe))} build; ${s.tracks.length} tracks, ${clips.length} clips. Ready to use in ${readyMs} ms. Display: ${interval.toFixed(1)} ms a frame.`);
  console.log(`${"ms between frames:".padEnd(34)} ${"middle".padStart(6)} ${"95%".padStart(7)} ${"worst".padStart(7)} ${"late".padStart(6)} ${"longtask".padStart(8)} ${"input95".padStart(8)}`);

  const wheel = async (sel, deltaX, deltaY, modifiers, n = 60) => {
    const r = await rect(sel);
    const view = JSON.parse(await app.evaluate("JSON.stringify({ w: innerWidth, h: innerHeight })"));
    const x = Math.min(view.w - 40, Math.max(r.left, 0) + 300), y = Math.min(view.h - 40, Math.max(r.top, 0) + 60);
    for (let i = 0; i < n; i++) {
      const back = i >= n / 2 ? -1 : 1;
      await input({ type: "mouseWheel", x, y, deltaX: deltaX * back, deltaY: deltaY * back, modifiers });
      await sleep(8);
    }
  };

  // ---- The arrangement --------------------------------------------------------------------------
  // (Wheel actions end where they began, so what moved is watched during them: a running total.)
  await app.evaluate(`(() => {
    window.__moves = 0;
    addEventListener("scroll", () => __moves++, true);
    new MutationObserver(() => __moves++).observe(document.body, { subtree: true, attributes: true, childList: true });
  })()`);
  const moves = "__moves";
  await measure("Zoom the timeline (Ctrl+wheel)", () => wheel(".arrange-lanes", 0, -100, 2), moves);
  await measure("Scroll the timeline", () => wheel(".arrange-lanes", 120, 0, 0), moves);

  const clipSel = "[data-clip-id]";
  const clipsAt = "document.querySelector('[data-clip-id]').getBoundingClientRect().left";
  await measure("Drag a clip", async () => {
    const c = await rect(clipSel);
    const x = Math.max(c.left, 0) + Math.min(40, c.width / 2), y = c.top + c.height * 0.6;
    await press(x, y);
    for (let i = 1; i <= 90; i++) { await moveTo(x + i * 3, y); await sleep(6); }
    await release(x + 270, y);
    await sleep(300);
  }, clipsAt);
  await app.send({ type: "edit.undo" });
  await sleep(500);

  await send({ type: "transport.seek", time: 0 });
  await send({ type: "transport.play" });
  await sleep(700);
  await measure("Play, watching", () => sleep(4000), moves);
  await measure("Play while zooming", () => wheel(".arrange-lanes", 0, -100, 2), moves);
  await send({ type: "transport.stop" });

  // ---- The piano roll ---------------------------------------------------------------------------
  const midi = s.tracks.filter((t) => t.kind === "instrument").flatMap((t) => t.clips ?? []).sort((a, b) => (b.notes?.length ?? 0) - (a.notes?.length ?? 0))[0];
  if (midi) {
    const sel = `[data-clip-id="${midi.id}"]`;
    await app.evaluate(`document.querySelector(${JSON.stringify(sel)}).scrollIntoView({ block: "center" })`);
    await sleep(400);
    const c = await rect(sel);
    const x = Math.max(c.left, 0) + 20, y = c.top + c.height * 0.6;
    await measure(`Open the piano roll (${midi.notes?.length ?? 0} notes)`, async () => {
      await press(x, y); await release(x, y);
      await press(x, y, 2); await release(x, y, 2);
      await sleep(800);
    }, "!!document.querySelector('.piano-roll')");
    await measure("Scroll the piano roll", () => wheel(".pr-grid", 0, 60, 0), moves);
    await measure("Zoom the piano roll (Ctrl+wheel)", () => wheel(".pr-grid", 0, -100, 2), moves);

    // The note nearest the middle of what's on screen.
    const noteAt = async () => JSON.parse(await app.evaluate(`(() => {
      const main = document.querySelector(".pr-main").getBoundingClientRect();
      const seen = [...document.querySelectorAll(".pr-note")].map((n) => n.getBoundingClientRect())
        .filter((r) => r.top > main.top + 40 && r.bottom < main.bottom - 20 && r.left > main.left + 60 && r.right < main.right - 260);
      const r = seen[Math.floor(seen.length / 2)];
      return JSON.stringify(r ? { x: r.left + r.width / 2, y: r.top + r.height / 2 } : null);
    })()`));
    const note = await noteAt();
    if (note) {
      await measure("Drag a note", async () => {
        await press(note.x, note.y);
        for (let i = 1; i <= 90; i++) { await moveTo(note.x + i * 2, note.y + Math.sin(i / 8) * 20); await sleep(6); }
        await release(note.x + 180, note.y);
        await sleep(300);
      }, "[...document.querySelectorAll('.pr-note')].map((n) => Math.round(n.getBoundingClientRect().left)).join()");
    } else console.log("Drag a note: no note on screen, left out");

    const grid = await rect(".pr-main");
    await measure("Add 16 notes quickly", async () => {
      for (let i = 0; i < 16; i++) {
        const nx = grid.left + 110 + i * 37, ny = grid.top + 70 + (i % 5) * 28;
        await press(nx, ny); await release(nx, ny);
        await sleep(60);
      }
      await sleep(300);
    }, "document.querySelectorAll('.pr-note').length");
  }

  const out = path.resolve(option("out") ?? path.join(buildDir, "perf", `smoothness-${new Date().toISOString().slice(0, 19).replace(/[T:]/g, "-")}.json`));
  fs.mkdirSync(path.dirname(out), { recursive: true });
  fs.writeFileSync(out, JSON.stringify({ date: new Date().toISOString(), exe, tracks: s.tracks.length, clips: clips.length, readyMs, intervalMs: interval,
    machine: { cpu: os.cpus()[0]?.model.trim(), memoryGB: Math.round(os.totalmem() / 2 ** 30) }, results }, null, 2));
  console.log(`Saved ${out}`);
}
