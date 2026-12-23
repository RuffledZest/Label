// The Label Vocal plugin's window (M7 step 4), hosted by Label itself: Label scans the plugin, adds
// it as an instrument (it runs in a helper, as any plugin), opens its window, and the test drives
// the plugin's own page (Label's UI in its "plugin" mode) through its DevTools port. Then the song
// is saved, reopened and exported, as a DAW would.
// Usage: node plugin-editor-test.mjs   (app running with the DevTools port; run-all.mjs does it)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, pluginPort, sleep } from "./cdp.mjs";
import { labelVocalDir, recoveryFolder } from "./platform.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const work = path.join(here, ".work");
const recoveryFile = path.join(recoveryFolder, "recovery.json");
const voice = path.join(work, "voice", "Label Test Voice");
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);

if (!fs.existsSync(path.join(labelVocalDir, "Label Vocal.vst3"))) {
  console.log("SKIP  Label Vocal isn't built (configure with -DLABEL_BUILD_PLUGIN=ON)");
  process.exit(0);
}

const app = await connect();
await app.send({ type: "project.new", discardChanges: true });

const scan = await app.send({ type: "plugins.scan", folders: [labelVocalDir] });
const vst3 = scan.plugins?.find((p) => p.name === "Label Vocal" && p.format === "VST3");
check("Label finds Label Vocal", !!vst3, scan.error ?? "");
if (!vst3) process.exit(0);

const added = await app.send({ type: "track.add", kind: "instrument", plugin: vst3.id });
const pluginOf = async () =>
  (await app.send({ type: "project.state" })).state.tracks.find((t) => t.id === added.id)?.plugins.find((p) => p.external);
let plugin = await pluginOf();
check("it goes on an instrument track, in a helper", added.ok && plugin?.isolated, JSON.stringify(plugin ?? added.error));

/** Opens the plugin's window and connects to its page (not `avoid`, a window that was closed). */
async function openWindow(avoid) {
  const p = await pluginOf();
  const opened = await app.send({ type: "plugin.openEditor", id: p.id });
  if (!opened.ok) throw new Error(opened.error);
  const page = await connect(pluginPort, { avoid });
  for (let i = 0; i < 50; i++) {
    if (await page.evaluate("!!document.querySelector('.lv-app .piano-roll')")) break;
    await sleep(200);
  }
  return page;
}

let win;
try {
  win = await openWindow();
} catch (e) {
  check("the plugin's window shows Label's UI", false, String(e.message ?? e));
  process.exit(0);
}

// Never wait forever on a page: a window that closed under the test would leave it hanging.
const state = async () => {
  const reply = await Promise.race([win.send({ type: "plugin.state" }), sleep(5000).then(() => null)]);
  if (!reply) throw new Error("the plugin's window stopped answering");
  return reply.state;
};
const until = async (test, ms = 15000) => {
  for (let t = 0; t < ms; t += 250) {
    const s = await state();
    if (test(s)) return s;
    await sleep(250);
  }
  return state();
};
const box = (selector) => win.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(selector)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1) => win.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const click = async (x, y, clickCount = 1) => {
  await mouse("mousePressed", x, y, 1, clickCount);
  await mouse("mouseReleased", x, y, 0, clickCount);
  await sleep(300);
};
const key = async (k, code, modifiers = 0) => {
  for (const type of ["keyDown", "keyUp"]) await win.call("Input.dispatchKeyEvent", { type, key: k, code, modifiers, windowsVirtualKeyCode: k.toUpperCase().charCodeAt(0) });
  await sleep(300);
};

let s = await state();
check("the window is the Vocal Editor in plugin mode (no clip end, no close button)",
  !!(await box(".lv-app .piano-roll")) && !(await box(".pr-clip-end")) && !(await win.evaluate("!!document.querySelector('[aria-label^=\"Close piano roll\"]')")),
  win.logs.join(" | "));
const size = await win.evaluate("[innerWidth, innerHeight, devicePixelRatio]");
check("the window opens at its default size", size[0] * size[2] >= 1000 && size[1] * size[2] >= 600, size.join(" x "));
check("an empty part says how to start", s.notes.length === 0 && !!(await box(".lv-empty")));

// Voice: the test voicebank, as a path (the chooser is a native dialog).
const chosen = await win.send({ type: "vocal.setVoice", trackId: "part", path: voice });
s = await state();
check("a voice is chosen from the window", chosen.ok && s.voice?.name && s.voice.kind === "utau", JSON.stringify(chosen));

// A note, clicked into the grid like a user.
const scroller = await box(".piano-roll-scroll");
const grid = await box(".pr-grid");
const x = Math.max(grid.left, scroller.left) + 120;
const y = scroller.top + scroller.height / 2;
await click(x, y);
s = await until((st) => st.notes.length === 1, 3000);
check("clicking the grid adds a note to the plugin's part", s.notes.length === 1, JSON.stringify(s.notes));
check("it is one undo step in the plugin's own list", s.canUndo && s.undoName.length > 0, s.undoName);

// Its lyric, typed into it (double-click, type, Enter).
await click(x + 4, y, 2);
const lyricBox = await box(".pr-lyric-field");
if (lyricBox) {
  await win.call("Input.insertText", { text: "ra" });
  await key("Enter", "Enter");
}
s = await state();
// Kept as typed, as in Label's piano roll (romaji is turned into kana when sung).
check("a lyric typed into the note", s.notes[0]?.lyric === "ra", JSON.stringify(s.notes[0]));

// A lyric line that makes notes, then undo and redo.
const line = await win.send({ type: "clip.setLyrics", id: "part", text: "sa ku ra sa ku", from: 0, create: true });
s = await state();
check("a lyric line fills the notes and adds the rest", line.ok && line.created === 4 && s.notes.length === 5 && s.notes[4].lyric === "く",
  JSON.stringify(line));
await key("z", "KeyZ", 2 /* Ctrl */);
s = await state();
check("Ctrl+Z in the window undoes it", s.notes.length === 1 && s.canRedo, `${s.notes.length} notes`);
await key("y", "KeyY", 2);
s = await state();
check("Ctrl+Y redoes it", s.notes.length === 5, `${s.notes.length} notes`);

// The Lyric sheet in the window: the part's one phrase is one line; a line edit is one undo step.
await win.evaluate(`[...document.querySelectorAll('.piano-roll-bar button')].find(b => b.textContent === 'Lyric sheet').click(); true`);
await sleep(300);
const sheetLine = () => win.evaluate(`[...document.querySelectorAll('.lyric-line input')].map(i => i.value).join(" / ")`);
check("the Lyric sheet shows the part's phrase as a line", (await sheetLine()) === "さくらさく", await sheetLine());
const sheetEdit = await win.send({ type: "track.setLyricLine", trackId: "part", notes: [0, 1, 2, 3, 4].map((index) => ({ clipId: "part", index })), text: "そら" });
s = await state();
check("a sheet line sets the phrase's lyrics, holding the rest", sheetEdit.ok && s.notes.map((n) => n.lyric).join(" ") === "そ ら + + +",
  JSON.stringify(sheetEdit) + " " + s.notes.map((n) => n.lyric).join(" "));
await key("z", "KeyZ", 2 /* Ctrl */);
s = await state();
check("Ctrl+Z undoes the line in one step", s.notes.map((n) => n.lyric).join(" ") === "さ く ら さ く", s.notes.map((n) => n.lyric).join(" "));
await win.evaluate(`document.querySelector('.lyric-sheet-head .icon-button').click(); true`);

// Rendering and what the editor draws.
s = await until((st) => st.phrases > 0 && st.rendered >= st.phrases);
check("the part renders", s.phrases > 0 && s.rendered >= s.phrases, `${s.rendered}/${s.phrases}`);
const viewBytes = await win.evaluate(`fetch("${"https://juce.backend/vocal/"}" + ${JSON.stringify(s.view)} + ".bin").then((r) => r.arrayBuffer()).then((b) => b.byteLength)`);
check("the rendered pitch line and waveform reach the editor", viewBytes > 64, `${viewBytes} bytes`);
fs.mkdirSync(path.join(work, "plugin-editor"), { recursive: true });
await sleep(500);
await win.screenshot(path.join(work, "plugin-editor", "window.png")); // to look at, not checked
check("the notes show the sounds they start", s.phonemes.filter(Boolean).length === 5, JSON.stringify(s.phonemes));

// The host's playhead moves in the plugin's window while Label plays.
await win.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "transport.play" });
await sleep(1500);
await app.send({ type: "transport.stop" });
const ticks = await win.evaluate("window.__ticks");
const playing = ticks.filter((t) => t.playing);
check("the host's playhead reaches the plugin's window while playing",
  playing.length > 10 && playing[playing.length - 1].position > playing[0].position + 0.5,
  `${playing.length} ticks, ${playing[0]?.position?.toFixed(2)} -> ${playing[playing.length - 1]?.position?.toFixed(2)} s`);

// Save, reopen: the part comes back from the host's project.
const song = path.join(work, "plugin-editor", "song", "Plugin Editor.label");
fs.rmSync(path.dirname(song), { recursive: true, force: true });
fs.mkdirSync(path.dirname(song), { recursive: true });
check("Label saves the song with the plugin's part in it", (await app.send({ type: "project.saveAs", path: song })).ok);

// An edit in the plugin's window is an edit to Label's song: "Edited" shows, and autosave has it.
const clean = (await app.send({ type: "project.state" })).state.dirty;
await key("z", "KeyZ", 2 /* Ctrl */);
let dirty = false;
for (let i = 0; i < 40 && !(dirty && fs.existsSync(recoveryFile)); i++) {
  await sleep(250);
  dirty = (await app.send({ type: "project.state" })).state.dirty;
}
check("an edit in the plugin's window marks the saved song as edited", clean === false && dirty === true, `${clean} -> ${dirty}`);
check("…and is autosaved, so a crash keeps it", fs.existsSync(recoveryFile));
const closedPage = win.id;
win.close();
check("and opens it again", (await app.send({ type: "project.open", path: song, discardChanges: true })).ok);
try {
  win = await openWindow(closedPage);
  s = await until((st) => st.notes.length === 5, 8000);
  check("the reopened plugin has its notes, lyrics and voice", s.notes.length === 5 && s.notes[1].lyric === "く" && s.voice?.name,
    `${s.notes.length} notes, voice ${s.voice?.name}`);
  check("a reopened part starts with an empty undo list", !s.canUndo);
  win.close();
} catch (e) {
  check("the reopened plugin's window opens", false, String(e.message ?? e));
}

// Bounced: the plugin sings into an export. A track with only a plugin has no clips, so Label sees
// no song to export: the ruler range is bounced, as a range is in a DAW.
const out = path.join(work, "plugin-editor", "bounce.wav");
await app.send({ type: "transport.setRange", start: 0, end: 6 });
const exp = await app.send({ type: "project.export", format: "wav", bitDepth: 32, sampleRate: 48000, path: out, what: "range" });
let peak = 0;
if (exp.ok) {
  const buf = fs.readFileSync(out);
  for (let i = buf.indexOf("data") + 8; i + 4 <= buf.length; i += 4) peak = Math.max(peak, Math.abs(buf.readFloatLE(i)));
}
check("Label Vocal sings into Label's export", exp.ok && peak > 0.02, `peak ${peak.toFixed(3)}${exp.ok ? "" : " " + exp.error}`);

// The CLAP build's window too (Label's own CLAP hosting gives it a native child window).
const clapDir = path.join(labelVocalDir, "..", "CLAP");
if (fs.existsSync(path.join(clapDir, "Label Vocal.clap"))) {
  await app.send({ type: "project.new", discardChanges: true });
  const found = (await app.send({ type: "plugins.scan", folders: [clapDir] })).plugins?.find((p) => p.name === "Label Vocal" && p.format === "CLAP");
  const t = found && (await app.send({ type: "track.add", kind: "instrument", plugin: found.id }));
  const p = t?.ok && (await app.send({ type: "project.state" })).state.tracks.find((x) => x.id === t.id)?.plugins.find((x) => x.external);
  let shows = false;
  if (p && (await app.send({ type: "plugin.openEditor", id: p.id })).ok) {
    try {
      const page = await connect(pluginPort, { avoid: win.id });
      for (let i = 0; i < 50 && !shows; i++) {
        shows = await page.evaluate("!!document.querySelector('.lv-app .piano-roll')");
        if (!shows) await sleep(200);
      }
      page.close();
    } catch {}
  }
  check("the CLAP build's window is the Vocal Editor too", shows, found ? "" : "not found by the scan");
}

// Leave the user's plugin list as it was.
await app.send({ type: "project.new", discardChanges: true });
for (const p of (await app.send({ type: "plugins.list" })).plugins ?? [])
  if (p.name === "Label Vocal") await app.send({ type: "plugins.forget", id: p.id });
app.close();
