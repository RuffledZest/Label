import { fileURLToPath } from "node:url";
// A voice per clip (Vocal Pro step 4): a duet on one track. Two clips of さくら on one vocal
// track; the second is given a second voice, which shows on the clip and in the Vocal Editor's
// voice menu; the menu switches a clip between the track's voice and the song's other voices (one
// undo step each); each clip's sound list and auditions use its own voice; the duet exports with
// both clips heard, and the clip's voice is still there after Save As and reopening.
// The second voice is the synthetic test voicebank renamed, without ら, so whichever clip sings
// with it reports ら missing. Label never ships voices.
// Usage: node clip-voice-test.mjs   (app running with the DevTools port; test voicebank in .work/voice)
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const voice = path.join(scratch, "voice", "Label Test Voice");
const folder = path.join(scratch, "clip-voice");
const second = path.join(folder, "Second Voice");
const songPath = path.join(folder, "Duet.label");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const click = async (x, y, clickCount = 1) => {
  await mouse("mousePressed", x, y, 1, clickCount);
  await mouse("mouseReleased", x, y, 0, clickCount);
  await sleep(250);
};
const dblclick = async (x, y) => { await click(x, y, 1); await click(x, y, 2); };
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(250);
};
const waitFor = async (fn, ms = 10000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};
const CTRL = 2;
const vocalTrack = (s) => s.tracks.find((t) => t.kind === "vocal");
const clipOf = async (id) => vocalTrack(await state()).clips.find((c) => c.id === id);
const rendered = async () => {
  const v = vocalTrack(await state()).vocal;
  return v.phrases > 0 && v.rendered === v.phrases ? v : null;
};
const menuButton = () => app.evaluate(`document.querySelector('.pr-clip-voice')?.textContent ?? null`);
/** Opens the editor's voice menu and returns its entries: [text, checked]. */
const openMenu = async () => {
  const box = await rect(".pr-clip-voice");
  await click(box.left + 10, box.top + box.height / 2);
  await waitFor(async () => (await rect(".menu-list")) !== null, 3000);
  const entries = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.menu-list .menu-item')].map(b => [b.textContent, b.getAttribute('aria-checked')]))`).then(JSON.parse);
  // Without the voices other suites used before (the menu lists those too).
  const before = (await app.send({ type: "vocal.voices" })).voices.filter((v) => ![voice, second].includes(v.path));
  return entries.filter(([label]) => !before.some((v) => (label === v.name || label.startsWith(`${v.name} (`)) && v.name !== "Second Voice"));
};
const pick = async (text) => {
  const box = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.menu-list .menu-item')].find(b => b.textContent === ${JSON.stringify(text)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (box) await click(box.left + 20, box.top + box.height / 2);
  return box !== null;
};
const openClip = async (id) => {
  const box = await rect(`[data-clip-id="${id}"]`);
  await dblclick(box.left + 30, box.top + 30);
  await waitFor(async () => (await app.evaluate(`document.querySelectorAll('.pr-note').length`)) === 3, 5000);
};

// ---- The second voice: the test voice renamed, without ら ----------------------------------------
fs.rmSync(folder, { recursive: true, force: true });
fs.cpSync(voice, second, { recursive: true });
fs.writeFileSync(path.join(second, "character.txt"), "name=Second Voice\r\nauthor=Label tests\r\n");
{
  // oto.ini is Shift-JIS: ら is 0x82 0xE7, and its lines start with its file name "ら.wav".
  const oto = fs.readFileSync(path.join(second, "oto.ini"));
  const ra = Buffer.from([0x82, 0xe7, 0x2e, 0x77, 0x61, 0x76]);
  const lines = [];
  for (let start = 0; start < oto.length;) {
    let end = oto.indexOf(0x0a, start);
    end = end < 0 ? oto.length : end + 1;
    const line = oto.subarray(start, end);
    if (!line.subarray(0, ra.length).equals(ra)) lines.push(line);
    start = end;
  }
  fs.writeFileSync(path.join(second, "oto.ini"), Buffer.concat(lines));
}

// ---- One vocal track (the test voice), さくら at 1 s and again at 4 s (120 BPM: 0.5 s a beat) ----
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const added = await app.send({ type: "track.add", kind: "vocal" });
await app.send({ type: "vocal.setVoice", trackId: added.id, path: voice });
const her = (await app.send({ type: "clip.addMidi", trackId: added.id, start: 1, length: 2 })).id;
const him = (await app.send({ type: "clip.addMidi", trackId: added.id, start: 4, length: 2 })).id;
const sakura = [["さ", 64], ["く", 66], ["ら", 67]].map(([lyric, pitch], i) => ({ pitch, start: i, length: 1, velocity: 100, lyric }));
await app.send({ type: "clip.setNotes", id: her, action: "Notes", notes: sakura });
await app.send({ type: "clip.setNotes", id: him, action: "Notes", notes: sakura });

check("with the track's voice, nothing is missing", await waitFor(async () => (await rendered())?.missing.length === 0, 30000),
  JSON.stringify(vocalTrack(await state()).vocal));

await openClip(him);
check("the editor shows the clip sings with the track's voice", (await menuButton()) === "VoiceLabel Test Voice", await menuButton());
// The Voice menu once made the bar push the editor past the window's edge (Expand and the
// inspector's Lyrics switch off-screen at 1280 px).
const fits = JSON.parse(await app.evaluate(`JSON.stringify({ width: innerWidth,
  right: Math.max(...[".piano-roll", ".pr-inspector"].map((s) => document.querySelector(s)?.getBoundingClientRect().right ?? 0)) })`));
check("the editor fits inside the window", fits.right <= fits.width, `${fits.right} of ${fits.width}`);
// Without "Second Voice": an earlier run of this suite used it, so it's listed as a voice used before.
let entries = (await openMenu()).filter(([label]) => label !== "Second Voice");
check("the menu ticks the track's voice and offers another folder",
  JSON.stringify(entries) === JSON.stringify([["Track's voice: Label Test Voice", "true"], ["Choose voice folder…", null], ["Install voice from ZIP…", null], ["Terms of Label Test Voice…", null]]), JSON.stringify(entries));
await key("Escape", "Escape", 27);

// ---- The second clip gets its own voice (as the folder chooser would give it) -----------------------
const chosen = await app.send({ type: "clip.setVoice", id: him, path: second });
check("a clip can be given its own voice", chosen.ok && chosen.name === "Second Voice", JSON.stringify(chosen));
check("the clip's voice is in the song", (await clipOf(him)).voice?.name === "Second Voice" && !(await clipOf(her)).voice);
check("the clip shows its voice on the timeline", await waitFor(async () =>
  (await app.evaluate(`document.querySelector('[data-clip-id="${him}"] .clip-singer')?.textContent ?? ""`)).includes("Second Voice")));
check("the other clip doesn't", (await app.evaluate(`document.querySelector('[data-clip-id="${her}"] .clip-singer')`)) === null);
check("the editor's menu shows the clip's own voice", await waitFor(async () => (await menuButton()) === "VoiceSecond Voice"), await menuButton());
check("…marked as its own", (await app.evaluate(`document.querySelector('.pr-clip-voice-name')?.dataset.own`)) === "true");
check("only the clip with the second voice misses ら", await waitFor(async () => {
  const v = await rendered();
  return v?.phrases === 2 && JSON.stringify(v.missing) === JSON.stringify(["ら"]);
}, 30000), JSON.stringify(vocalTrack(await state()).vocal));

// Each clip's sound list (the Sounds lane's picker) is its own voice's.
const soundsHim = await app.send({ type: "vocal.sounds", trackId: added.id, clipId: him });
const soundsHer = await app.send({ type: "vocal.sounds", trackId: added.id, clipId: her });
check("the sound picker lists the clip's own voice's sounds", soundsHim.ok && !soundsHim.sounds.includes("ら") && soundsHer.sounds.includes("ら"),
  `${soundsHim.sounds?.length} vs ${soundsHer.sounds?.length}`);
check("a note auditions in the clip's voice", (await app.send({ type: "track.audition", id: added.id, pitch: 64, lyric: "さ", clipId: him })).ok);

// ---- The menu: back to the track's voice, undo, and the song's voices listed --------------------------
entries = await openMenu();
check("the menu ticks the clip's voice",
  JSON.stringify(entries) === JSON.stringify([["Track's voice: Label Test Voice", "false"], ["Second Voice", "true"], ["Choose voice folder…", null], ["Install voice from ZIP…", null], ["Terms of Second Voice…", null]]),
  JSON.stringify(entries));
await pick("Track's voice: Label Test Voice");
check("choosing the track's voice takes the clip's own away", await waitFor(async () => !(await clipOf(him)).voice));
check("…and nothing is missing again", await waitFor(async () => (await rendered())?.missing.length === 0, 30000));
await app.evaluate(`document.activeElement?.blur()`);
await key("z", "KeyZ", 90, CTRL);
check("undo gives the clip its voice back, in one step", await waitFor(async () => (await clipOf(him)).voice?.name === "Second Voice"));

// The first clip can take a voice already in the song from the menu.
await key("Escape", "Escape", 27);
await sleep(300);
await openClip(her);
entries = await openMenu();
check("another clip's menu lists the song's voices", entries.some(([t, c]) => t === "Second Voice" && c === "false"), JSON.stringify(entries));
await pick("Second Voice");
check("picking one gives that clip the voice too", await waitFor(async () => (await clipOf(her)).voice?.name === "Second Voice"));
await app.send({ type: "clip.setVoice", id: her, trackVoice: true });
check("trackVoice takes it away again", await waitFor(async () => !(await clipOf(her)).voice));

// ---- Export: both clips are heard ----------------------------------------------------------------
check("the duet renders", await waitFor(async () => (await rendered())?.phrases === 2, 30000));
const out = path.join(folder, "duet.wav");
const exported = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
check("the duet exports", exported.ok && fs.existsSync(out), JSON.stringify(exported));
if (fs.existsSync(out)) {
  const buf = fs.readFileSync(out);
  const fmt = buf.indexOf("fmt ");
  const channels = buf.readUInt16LE(fmt + 10);
  const rate = buf.readUInt32LE(fmt + 12);
  const data = buf.indexOf("data") + 8;
  const frames = Math.floor((buf.length - data) / 3 / channels);
  const rms = (from, to) => {
    let sum = 0; const a = Math.floor(from * rate), b = Math.min(frames, Math.floor(to * rate));
    for (let i = a; i < b; i++) { const x = buf.readIntLE(data + i * 3 * channels, 3) / 8388608; sum += x * x; }
    return Math.sqrt(sum / Math.max(1, b - a));
  };
  check("her clip (the track's voice) is heard", rms(1.1, 2.4) > 0.02, rms(1.1, 2.4).toFixed(4));
  check("his clip (its own voice) is heard", rms(4.1, 5.0) > 0.02, rms(4.1, 5.0).toFixed(4));
  check("quiet between them", rms(2.9, 3.6) < 0.2 * rms(1.1, 2.4), rms(2.9, 3.6).toFixed(4));
}

// ---- The voice belongs to the clip: copies and split parts keep it ------------------------------
const dup = await app.send({ type: "clip.duplicate", id: him });
check("a copy of the clip keeps its voice", dup.ok && (await clipOf(dup.id))?.voice?.name === "Second Voice", JSON.stringify(dup));
await app.send({ type: "edit.undo" });
const split = await app.send({ type: "clip.split", id: him, time: 5 });
check("both parts of a split clip keep its voice", split.ok && (await clipOf(split.id))?.voice?.name === "Second Voice" && (await clipOf(him))?.voice?.name === "Second Voice",
  JSON.stringify(split));
await app.send({ type: "edit.undo" });
check("undo puts the two clips back", await waitFor(async () => vocalTrack(await state()).clips.length === 2));

// ---- Save As and reopen ----------------------------------------------------------------------
check("Save As works", (await app.send({ type: "project.saveAs", path: songPath })).ok);
const saved = JSON.parse(fs.readFileSync(path.join(songPath, "project.json"), "utf8"));
const savedClips = saved.tracks.find((t) => t.kind === "vocal").clips;
check("project.json keeps the clip's voice", savedClips[1].voice === second && savedClips[0].voice === undefined, JSON.stringify(savedClips.map((c) => c.voice)));
check("the song reopens", (await app.send({ type: "project.open", path: songPath, discardChanges: true })).ok);
const reopened = vocalTrack(await state());
check("the clip still sings with its own voice", reopened.clips[1].voice?.name === "Second Voice" && !reopened.clips[0].voice,
  JSON.stringify(reopened.clips.map((c) => c.voice?.name)));
check("and renders as before", await waitFor(async () => JSON.stringify((await rendered())?.missing) === JSON.stringify(["ら"]), 30000));

app.close();
