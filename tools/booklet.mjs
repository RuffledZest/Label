// The picture booklet (a PDF): how each part of Label works, with pictures of the window taken by this script,
// graphs drawn by it and the keys read from the app's own list, so it can be made again after any change.
//
//   node tools/booklet.mjs [--app Label.exe] [--voice folder] [--out folder] [--text]
//
//   --text   keep the pictures of the last run, and only make the pages again (no Label needed)
//
// Label must be closed. The PDF goes to build/booklet unless --out says otherwise. The text is in
// tools/booklet/chapters.mjs, the pictures in shots.mjs, the graphs in graphs.mjs. A picture whose part of the
// window has gone stops it with the part's name: put the callout and its chapter right, then run it again.
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { pathToFileURL } from "node:url";
import { sleep } from "../tests/e2e/cdp.mjs";
import { commandById, keyCommands } from "../ui/src/keys/keymap.ts";
import { shortcutGroups, isGesture } from "../ui/src/help/shortcuts.ts";
import { chapters, glossary } from "./booklet/chapters.mjs";
import { graphs } from "./booklet/graphs.mjs";
import { shots } from "./booklet/shots.mjs";
import { root, startLabel } from "./pictures/label.mjs";
import { buildHarbour } from "./pictures/song.mjs";

const args = process.argv.slice(2);
const option = (name) => (args.includes(name) ? args[args.indexOf(name) + 1] : undefined);
const out = path.resolve(option("--out") ?? path.join(root, "build", "booklet"));
const pictures = path.join(out, "pictures");
const placesFile = path.join(pictures, "places.json");
fs.mkdirSync(pictures, { recursive: true });

// ---- The pictures ---------------------------------------------------------------------------------------
/** A part of the window, as page code: a selector, [selector, its text] or an expression. */
const partCode = (part, within = "document") => {
  if (Array.isArray(part)) return `[...${within}.querySelectorAll(${JSON.stringify(part[0])})].find((e) => e.getBoundingClientRect().width && (e.textContent.trim() === ${JSON.stringify(part[1])} || e.textContent.trim().startsWith(${JSON.stringify(part[1])})))`;
  return `[...${within}.querySelectorAll(${JSON.stringify(part)})].find((e) => e.getBoundingClientRect().width)`;
};

/** What the shots use to find their way round the song. */
function helpers(label, ids) {
  const { state, must, app } = label;
  const trackOf = async (id) => (await state()).tracks.find((t) => t.id === id);
  return {
    song: {
      ...ids,
      clip: async (track, index) => (await trackOf(track)).clips[index].id,
      effect: async (track, type) => (await trackOf(track)).plugins.find((e) => e.type === type),
      volumeKey: async (track) => (await trackOf(track)).automation.volume,
      volumePoints: async () => [[8, -14], [9, -14], [11, -3], [14, -3], [16, -40]].flatMap(([bar, db]) => [bar * ids.bar, Math.exp((db - 6) / 20), 0]),
    },
    label: {
      ...label,
      closeEditor: async () => {
        for (let i = 0; i < 3 && (await app.evaluate(`!!document.querySelector(".piano-roll")`)); i++) await label.key("Escape", "Escape", 27);
      },
      choose: (name) => label.press(`[...document.querySelectorAll(".track-header")].find((h) => h.textContent.includes(${JSON.stringify(name)}))?.querySelector(".track-name")`),
      must,
      /** Drags the edge above the open panel up, for a taller one. */
      taller: async (px) => {
        const b = await label.boxOf(`document.querySelector('.panel-edge[data-side="false"]')`);
        const x = b.x + 400, y = b.y + b.height / 2;
        for (const [type, at, buttons] of [["mousePressed", y, 1], ["mouseMoved", y - px / 2, 1], ["mouseMoved", y - px, 1], ["mouseReleased", y - px, 0]])
          await app.call("Input.dispatchMouseEvent", { type, x, y: at, button: "left", buttons, clickCount: 1 });
        await sleep(400);
      },
      /** Chooses in a list by its row's name: the first choice whose text has these words. */
      set: (row, words) => app.evaluate(`(() => {
        const s = [...document.querySelectorAll(".settings-row")].find((r) => r.textContent.startsWith(${JSON.stringify(row)}))?.querySelector("select");
        const o = [...(s?.options ?? [])].find((x) => x.textContent.startsWith(${JSON.stringify(words)}));
        if (!o) throw new Error("No ${words} under ${row}");
        s.value = o.value; s.dispatchEvent(new Event("change", { bubbles: true })); return true; })()`),
    },
  };
}

/** A song with two takes, written as a file: recording them would need a microphone. */
async function openTakes(label) {
  const { must, work, state } = label;
  const wav = path.join(work, "Guitar.wav"), rate = 48000, frames = rate * 8, data = Buffer.alloc(44 + frames * 2);
  data.write("RIFF", 0); data.writeUInt32LE(36 + frames * 2, 4); data.write("WAVEfmt ", 8); data.writeUInt32LE(16, 16); data.writeUInt16LE(1, 20); data.writeUInt16LE(1, 22);
  data.writeUInt32LE(rate, 24); data.writeUInt32LE(rate * 2, 28); data.writeUInt16LE(2, 32); data.writeUInt16LE(16, 34); data.write("data", 36); data.writeUInt32LE(frames * 2, 40);
  for (let i = 0; i < frames; i++) {
    const t = i / rate, note = Math.floor(t * 4), since = t * 4 - note, hz = [220, 262, 330, 392, 330, 262][note % 6];
    data.writeInt16LE(Math.round(20000 * Math.exp(-3 * since) * (0.6 + 0.4 * Math.sin(note * 2.3)) * Math.sin(2 * Math.PI * hz * t)), 44 + i * 2);
  }
  fs.writeFileSync(wav, data);
  const bundle = path.join(work, "Takes.label"), file = path.join(bundle, "project.json");
  await must({ type: "project.new", discardChanges: true });
  await must({ type: "project.import", paths: [wav], start: 0 });
  await must({ type: "track.rename", id: (await state()).tracks[0].id, name: "Guitar" });
  await must({ type: "project.saveAs", path: bundle });
  await must({ type: "project.new", discardChanges: true });
  const song = JSON.parse(fs.readFileSync(file, "utf8")), { source } = song.tracks[0].clips[0];
  song.tracks[0].clips = [];
  song.tracks[0].takeFolders = [{
    name: "Guitar", start: 0, end: 4, nextTake: 4,
    takes: [1, 2, 3].map((id) => ({ id, name: `Take ${id}`, source, start: 0, end: 4, offset: id - 1, gainDb: 0 })),
    comp: [{ start: 0, end: 1.6, take: 1 }, { start: 1.6, end: 2.9, take: 3 }, { start: 2.9, end: 4, take: 2 }],
  }];
  fs.writeFileSync(file, JSON.stringify(song));
  await must({ type: "project.open", path: bundle });
  await sleep(800);
  await label.press(`document.querySelector("[data-clip-id]")`, 2);
  await sleep(800);
}

async function takePictures() {
  const label = await startLabel({ app: option("--app"), voice: option("--voice") });
  const places = {}, missing = [];
  try {
    const tools = helpers(label, await buildHarbour(label));
    await label.waitFor(async () => (await label.state()).tracks.find((t) => t.kind === "vocal").vocal.silent.length === 0, 120000);
    for (const shot of [...shots.filter((s) => !s.takes), ...shots.filter((s) => s.takes)]) {
      const [width, height] = shot.size, scale = 2;
      await label.size(width, height, scale);
      await sleep(300);
      if (shot.takes) await openTakes(label);
      await shot.show?.(tools);
      await label.app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x: 640, y: 4 });
      const at = async (part, within) => {
        const js = shot.within && within ? partCode(part, `(${shot.within})`) : partCode(part);
        const box = await label.app.evaluate(`(() => { const e = ${js}; if (!e) return ""; const r = e.getBoundingClientRect(); return JSON.stringify([r.x, r.y, r.width, r.height]); })()`).catch(() => "");
        if (!box) missing.push(`${shot.name}: ${Array.isArray(part) ? part.join(" ") : part}`);
        return box ? JSON.parse(box) : null;
      };
      let crop = [0, 0, width, height];
      if (shot.name === "mixer") crop = JSON.parse(await label.app.evaluate(`(() => { const r = (${shot.within}).getBoundingClientRect(); return JSON.stringify([r.x, r.y, r.width, r.height]); })()`));
      else if (shot.card) crop = (await at(`.effect-card:has([data-effect-type="${shot.card === "eq" ? "4bandEq" : "labelCompressor"}"])`)) ?? crop;
      else if (shot.keep) {
        const boxes = (await Promise.all(shot.keep.map((part) => at(part)))).filter(Boolean);
        if (boxes.length) {
          const x = Math.min(...boxes.map((b) => b[0])), y = Math.min(...boxes.map((b) => b[1])) - (shot.above ?? 0);
          crop = [x, y, Math.max(...boxes.map((b) => b[0] + b[2])) - x, Math.max(...boxes.map((b) => b[1] + b[3])) - y];
        }
      }
      if (shot.height) crop[3] = shot.height;
      const x = Math.max(0, crop[0]), y = Math.max(0, crop[1]);
      crop = [x, y, Math.min(width, crop[0] + crop[2]) - x, Math.min(height, crop[1] + crop[3]) - y];
      const { result: { data } } = await label.app.call("Page.captureScreenshot", { format: "png", clip: { x: crop[0], y: crop[1], width: crop[2], height: crop[3], scale: 1 } });
      fs.writeFileSync(path.join(pictures, `${shot.name}.png`), Buffer.from(data, "base64"));
      const dots = [];
      for (const [part, , , where = [0.5, 0.1]] of shot.callouts) {
        const box = await at(part, true);
        const [fx, fy] = { above: [0.5, 0], below: [0.5, 1], left: [0, 0.5] }[where] ?? where;
        if (box) dots.push([(box[0] + box[2] * fx - crop[0]) / crop[2], (box[1] + box[3] * fy - crop[1]) / crop[3]]);
      }
      places[shot.name] = { width: crop[2], height: crop[3], dots };
      const outside = dots.findIndex(([dx, dy]) => dx < -0.01 || dx > 1.01 || dy < -0.01 || dy > 1.01);
      if (outside >= 0) missing.push(`${shot.name}: "${shot.callouts[outside][1]}" is outside its picture`);
      await shot.after?.(tools);
    }
  } finally {
    await label.close();
  }
  if (missing.length) throw new Error(`Parts of the window the booklet names aren't there:\n  ${missing.join("\n  ")}`);
  fs.writeFileSync(placesFile, JSON.stringify(places));
}

// ---- The pages ------------------------------------------------------------------------------------------
const escape = (s) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
const keys = (chord) => chord.split(/\+(?=.)/).map((k) => `<kbd>${escape(k === "Escape" ? "Esc" : k)}</kbd>`).join(" ");
const inline = (words) => escape(words)
  .replace(/\{key:(\w+)\}/g, (_, id) => {
    const command = keyCommands.some((c) => c.id === id) && commandById(id);
    if (!command) throw new Error(`The booklet names a command that isn't there: ${id}`);
    return keys(command.keys[0]);
  })
  .replace(/\[\[([^\]]+)\]\]/g, (_, k) => keys(k))
  .replace(/\*\*([^*]+)\*\*/g, "<b>$1</b>");
const image = (name) => `data:image/png;base64,${fs.readFileSync(path.join(pictures, `${name}.png`)).toString("base64")}`;

function pictureOf(name, caption, places) {
  const shot = shots.find((s) => s.name === name), place = places[name];
  if (!shot || !place) throw new Error(`No picture called ${name}.`);
  const dot = (n, style) => `<span class="dot"${style ? ` style="${style}"` : ""}>${n + 1}</span>`;
  const legend = shot.callouts.length ? `<ol class="legend">${shot.callouts.map(([, title, words], i) => `<li>${dot(i)}<b>${escape(title)}</b>${words ? `: ${inline(words)}` : ""}</li>`).join("")}</ol>` : "";
  const wheres = shot.callouts.map((c) => c[3]), gutters = ["above", "below", "left"].filter((side) => wheres.includes(side));
  /** A number on its part, or in the margin beside the picture with a line to its part, so it hides nothing. */
  const mark = ([x, y], i) => {
    const px = `${(x * 100).toFixed(2)}%`, py = `${(y * 100).toFixed(2)}%`;
    if (wheres[i] === "above") return `<i class="lead" style="left:${px};top:-2mm;width:0;height:calc(${py} + 2mm)"></i>${dot(i, `left:${px};top:-3.4mm`)}`;
    if (wheres[i] === "below") return `<i class="lead" style="left:${px};top:${py};width:0;height:calc(100% - ${py} + 2mm)"></i>${dot(i, `left:${px};top:calc(100% + 3.4mm)`)}`;
    if (wheres[i] === "left") return `<i class="lead" style="left:-2mm;top:${py};height:0;width:calc(${px} + 2mm)"></i>${dot(i, `left:-3.4mm;top:${py}`)}`;
    return dot(i, `left:${px};top:${py}`);
  };
  const beside = place.width < 420; // a narrow one, with its words beside it
  const width = beside ? Math.min(78, place.width * 0.24) : Math.min(gutters.includes("left") ? 171 : 178, place.width * 0.2);
  return `<figure${beside ? ` class="beside"` : ""}><div class="shot ${gutters.join(" ")}" style="width:${width}mm"><img src="${image(name)}" style="max-height:none;width:100%" alt="">${place.dots.map(mark).join("")}</div>${legend}${caption ? `<figcaption>${inline(caption)}</figcaption>` : ""}</figure>`;
}

const parts = {
  text: ({ words }) => words.map((w) => `<p>${inline(w)}</p>`).join(""),
  heading: ({ words, page }) => `<h3${page ? ` class="new-page"` : ""}>${inline(words)}</h3>`,
  steps: ({ title, items, page }) => `<div class="steps${page ? " new-page" : ""}"><h3>${inline(title)}</h3><ol>${items.map((i) => `<li>${inline(i)}</li>`).join("")}</ol></div>`,
  list: ({ items }) => `<ul>${items.map((i) => `<li>${inline(i)}</li>`).join("")}</ul>`,
  example: ({ title, words }) => `<div class="example"><b>Example: ${inline(title)}</b> ${inline(words)}</div>`,
  tip: ({ words }) => `<p class="tip">${inline(words)}</p>`,
  picture: ({ name, caption }, places) => pictureOf(name, caption, places),
  graph: ({ name, caption }) => `<figure>${graphs[name]()}${caption ? `<figcaption>${inline(caption)}</figcaption>` : ""}</figure>`,
  table: ({ head, rows }) => `<table><thead><tr>${head.map((c) => `<th>${inline(c)}</th>`).join("")}</tr></thead><tbody>${rows.map((r) => `<tr>${r.map((c) => `<td>${inline(c)}</td>`).join("")}</tr>`).join("")}</tbody></table>`,
};

function pages(places) {
  const { version } = JSON.parse(fs.readFileSync(path.join(root, "product.json"), "utf8"));
  const titles = [...chapters.map((c) => c.title), "Every key", "Words"];
  const sheet = shortcutGroups().map(({ title, items }) => `<h3>${escape(title)}</h3>${items.map(({ keys: k, what }) => `<div><span>${escape(what)}</span><span>${isGesture(k) || /[←→↑↓]/.test(k) ? escape(k) : k.split(" / ").map(keys).join(" / ")}</span></div>`).join("")}`).join("");
  return `<!doctype html><html lang="en"><head><meta charset="utf-8"><title>Label: the picture booklet</title><style>${fs.readFileSync(path.join(root, "tools", "booklet", "booklet.css"), "utf8")}</style></head><body>
<div class="cover"><div><h1>Label</h1><p>The picture booklet: every part of the window, what it does to the sound, and things to try. No music theory needed.</p></div>
<img src="${image("window")}" alt="Label's window">
<div><ol class="contents">${titles.map((title, i) => `<li><a href="#c${i}">${i + 1}. ${escape(title)}</a></li>`).join("")}</ol><p style="font-size:9.5pt;margin-top:6mm">Version ${version}. On a Mac, Ctrl is Cmd and Alt is Option.</p></div></div>
${chapters.map((c, i) => `<section id="c${i}"><h2>${i + 1}. ${escape(c.title)}</h2>${c.intro ? `<p class="intro">${inline(c.intro)}</p>` : ""}${c.parts.map((part) => parts[part.kind](part, places)).join("\n")}</section>`).join("\n")}
<section id="c${chapters.length}"><h2>${chapters.length + 1}. Every key</h2><p class="intro">The same list is in Label: press ${keys("?")}. Change any of the commands' keys in Settings… → Shortcuts.</p><div class="keys">${sheet}</div></section>
<section id="c${chapters.length + 1}"><h2>${chapters.length + 2}. Words</h2><div class="words">${glossary.map(([word, what]) => `<p><b>${escape(word)}</b>: ${escape(what)}</p>`).join("")}</div></section>
</body></html>`;
}

/** Edge or Chrome, which print a page to PDF. */
function browser() {
  const found = [process.env["ProgramFiles(x86)"] + "/Microsoft/Edge/Application/msedge.exe", process.env.ProgramFiles + "/Microsoft/Edge/Application/msedge.exe", process.env.ProgramFiles + "/Google/Chrome/Application/chrome.exe",
    "/usr/bin/google-chrome", "/usr/bin/chromium", "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"].find((p) => fs.existsSync(p));
  if (!found) throw new Error("Printing the PDF needs Edge or Chrome.");
  return found;
}

if (!args.includes("--text")) await takePictures();
const html = path.join(out, "booklet.html"), pdf = path.join(out, "Label booklet.pdf");
fs.writeFileSync(html, pages(JSON.parse(fs.readFileSync(placesFile, "utf8"))));
const profile = fs.mkdtempSync(path.join(os.tmpdir(), "label-booklet-"));
fs.rmSync(pdf, { force: true });
execFileSync(browser(), ["--headless", "--disable-gpu", `--user-data-dir=${profile}`, "--no-pdf-header-footer", `--print-to-pdf=${pdf}`, pathToFileURL(html).href], { stdio: "ignore" });
fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 300 });
console.log(`${pdf}  ${Math.round(fs.statSync(pdf).size / 1024)} KB`);
