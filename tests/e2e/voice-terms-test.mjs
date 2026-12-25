// A voice's terms and the song's credits (vocal/core/VoiceTerms, ui/src/vocal/VoiceTerms.tsx):
// a voice with a readme and a Shift-JIS terms file brings up the first-use reminder; Read terms
// shows both files; Done remembers them (no reminder again, also after reopening the song); a
// changed readme brings it back; a DiffSinger voice whose bundled vocoder is CC BY-NC gets the
// warning; the clip's Voice menu opens the terms; File → Song Credits lists the voice and saves.
// The voices are the synthetic test voicebank with files added, and a fake DiffSinger folder
// (only read, never sung). Label never ships voices.
// Usage: node voice-terms-test.mjs   (app running with the DevTools port; test voicebank in .work/voice)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const testVoice = path.join(scratch, "voice", "Label Test Voice");
const folder = path.join(scratch, "voice-terms");
const voice = path.join(folder, "Terms Voice");
const dsVoice = path.join(folder, "Fake DS Voice");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const evaluate = (js) => app.evaluate(js);
const rect = (sel) => evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const click = async (x, y, clickCount = 1) => {
  await mouse("mousePressed", x, y, 1, clickCount);
  await mouse("mouseReleased", x, y, 0, clickCount);
  await sleep(250);
};
const clickOn = async (sel) => {
  const box = await rect(sel);
  if (box) await click(box.left + box.width / 2, box.top + box.height / 2);
  return box !== null;
};
const clickText = async (sel, text) => {
  const box = await evaluate(`JSON.stringify([...document.querySelectorAll(${JSON.stringify(sel)})].find(b => b.textContent.trim() === ${JSON.stringify(text)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (box) await click(box.left + box.width / 2, box.top + box.height / 2);
  return box !== null;
};
const waitFor = async (fn, ms = 8000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};
const text = (sel) => evaluate(`document.querySelector(${JSON.stringify(sel)})?.textContent ?? null`);

// ---- The voices -------------------------------------------------------------------------------
fs.rmSync(folder, { recursive: true, force: true });
fs.cpSync(testVoice, voice, { recursive: true });
fs.writeFileSync(path.join(voice, "character.txt"), "name=Terms Voice\r\nauthor=Label tests\r\nweb=https://example.com/terms-voice\r\n");
fs.writeFileSync(path.join(voice, "readme.txt"), "Thank you for using Terms Voice.\r\nCredit: Terms Voice by Label tests\r\n");
// 利用規約.txt in Shift-JIS: "利用規約: 商用利用OK"
fs.writeFileSync(path.join(voice, "利用規約.txt"),
  Buffer.from([0x97, 0x98, 0x97, 0x70, 0x8b, 0x4b, 0x96, 0xf1, 0x3a, 0x20, 0x8f, 0xa4, 0x97, 0x70, 0x97, 0x98, 0x97, 0x70, 0x4f, 0x4b]));
fs.writeFileSync(path.join(voice, "credits.txt"), "Recorded by Label tests\r\n");

fs.mkdirSync(path.join(dsVoice, "dsvocoder", "documents"), { recursive: true });
fs.writeFileSync(path.join(dsVoice, "character.yaml"), "name: Fake DS Voice\nsinger_type: diffsinger\n");
fs.writeFileSync(path.join(dsVoice, "dsconfig.yaml"), "phonemes: phonemes.txt\n");
fs.writeFileSync(path.join(dsVoice, "terms.txt"), "Commercial use is fine.\n");
fs.writeFileSync(path.join(dsVoice, "dsvocoder", "vocoder.yaml"), "name: tuned_hifigan\nmodel: tuned.onnx\n");
fs.writeFileSync(path.join(dsVoice, "dsvocoder", "documents", "LICENSE.txt"), "CC-BY-NC 4.0 License for \"tuned_hifigan\"\n");

// ---- The engine's view of them -----------------------------------------------------------------
let terms = await app.send({ type: "voice.terms", path: voice });
check("a voice's terms: name, author, web", terms.ok && terms.name === "Terms Voice" && terms.author === "Label tests" && terms.web === "https://example.com/terms-voice",
  JSON.stringify({ name: terms.name, author: terms.author }));
check("its files, the terms first, Shift-JIS decoded",
  terms.documents?.map((d) => d.name).join(",") === "利用規約.txt,readme.txt,credits.txt" && terms.documents[0].text === "利用規約: 商用利用OK",
  JSON.stringify(terms.documents?.map((d) => [d.name, d.text])));
check("not read yet", terms.read === false);
const ds = await app.send({ type: "voice.terms", path: dsVoice });
check("a DiffSinger voice's bundled vocoder with a non-commercial licence is spotted",
  ds.ok && ds.vocoder?.bundled && ds.vocoder.name === "tuned_hifigan" && ds.vocoder.nonCommercial && ds.vocoder.nonCommercialLine.startsWith("CC-BY-NC"),
  JSON.stringify(ds.vocoder));
check("a folder that isn't there is refused", !(await app.send({ type: "voice.terms", path: path.join(folder, "Nope") })).ok);

// ---- First use: the reminder -------------------------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
const track = await app.send({ type: "track.add", kind: "vocal" });
check("the voice is set", (await app.send({ type: "vocal.setVoice", trackId: track.id, path: voice })).ok);
const clip = (await app.send({ type: "clip.addMidi", trackId: track.id, start: 0, length: 2 })).id;
await app.send({ type: "clip.setNotes", id: clip, action: "Notes", notes: [{ pitch: 64, start: 0, length: 1, velocity: 100, lyric: "さ" }] });

check("the reminder shows for its unread terms", await waitFor(async () => (await text(".terms-reminder"))?.includes("Terms Voice")),
  String(await text(".terms-reminder")));
check("it sits in the status bar, covering nothing", await evaluate(`!!document.querySelector('.status-bar .terms-reminder')`));

check("Read terms opens them", await clickOn(".terms-reminder-read") && await waitFor(async () => (await rect(".voice-terms-dialog")) !== null));
check("the reminder steps aside while they're open", (await rect(".terms-reminder")) === null);
const tabs = JSON.parse(await evaluate(`JSON.stringify([...document.querySelectorAll('.terms-tab')].map(t => t.textContent))`));
check("one tab per file", JSON.stringify(tabs) === JSON.stringify(["利用規約.txt", "readme.txt", "credits.txt"]), JSON.stringify(tabs));
check("the first file is shown", (await text(".terms-text"))?.includes("商用利用OK"), String(await text(".terms-text")));
await clickText(".terms-tab", "readme.txt");
check("another tab shows its file", (await text(".terms-text"))?.includes("Thank you for using Terms Voice."));
check("who made it is shown", (await text(".terms-who"))?.includes("Label tests") && (await text(".terms-who"))?.includes("https://example.com/terms-voice"),
  String(await text(".terms-who")));
check("no warning for a voice without a vocoder", (await rect(".terms-warning")) === null);
await clickText(".voice-terms-dialog .dialog-button", "Done");
check("Done closes it", await waitFor(async () => (await rect(".voice-terms-dialog")) === null));
check("and remembers it", (await app.send({ type: "voice.terms", path: voice, brief: true })).read === true);
check("the reminder is gone", (await rect(".terms-reminder")) === null);

// ---- Updated terms come back --------------------------------------------------------------------
fs.writeFileSync(path.join(voice, "readme.txt"), "Thank you for using Terms Voice, version 2, with new terms.\r\n");
check("a changed readme counts as unread", (await app.send({ type: "voice.terms", path: voice, brief: true })).read === false);
await app.send({ type: "voice.markTermsRead", path: voice });

// ---- A long voice list keeps its actions in sight --------------------------------------------------
await app.call("Emulation.setDeviceMetricsOverride", { width: 1280, height: 380, deviceScaleFactor: 0, mobile: false });
await sleep(400);
await clickOn(".track-voice-name");
await waitFor(async () => (await rect(".menu-pinned")) !== null);
const inSight = JSON.parse(await evaluate(`JSON.stringify((() => {
  const list = document.querySelector(".menu-list");
  return { scrolls: list.scrollHeight > list.clientHeight + 1, hidden: [...list.querySelectorAll(".menu-pinned .menu-item")].filter((b) => {
    const r = b.getBoundingClientRect();
    return document.elementFromPoint(r.left + 20, r.top + r.height / 2)?.closest(".menu-item") !== b;
  }).map((b) => b.textContent) };
})())`));
check("in a short window the voice list scrolls and its actions stay in sight", inSight.scrolls && inSight.hidden.length === 0, JSON.stringify(inSight));
await shot(app, "terms-short-list");
const covered = [];
for (let i = 0; i < 40; i++) {
  const at = JSON.parse(await evaluate(`JSON.stringify((() => {
    const b = document.activeElement, p = document.querySelector(".menu-pinned");
    return { pinned: p.contains(b), text: b.textContent, clear: b.getBoundingClientRect().bottom <= p.getBoundingClientRect().top + 1 };
  })())`));
  if (at.pinned) break;
  if (!at.clear) covered.push(at.text);
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "ArrowDown", code: "ArrowDown", windowsVirtualKeyCode: 40 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "ArrowDown", code: "ArrowDown", windowsVirtualKeyCode: 40 });
}
check("a voice reached with the arrow keys isn't behind them", covered.length === 0, covered.join());
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await app.call("Emulation.clearDeviceMetricsOverride");
await sleep(400);

// ---- The clip's Voice menu opens them ------------------------------------------------------------
const clipBox = await rect(`[data-clip-id="${clip}"]`);
await click(clipBox.left + 20, clipBox.top + 20, 1);
await click(clipBox.left + 20, clipBox.top + 20, 2);
check("the editor opens", await waitFor(async () => (await rect(".pr-clip-voice")) !== null));
await clickOn(".pr-clip-voice");
check("the Voice menu offers the voice's terms", await waitFor(async () => (await rect(".menu-list")) !== null) && await clickText(".menu-list .menu-item", "Terms of Terms Voice…"));
check("and opens them", await waitFor(async () => (await rect(".voice-terms-dialog")) !== null));
await clickText(".voice-terms-dialog .dialog-button", "Done");
await waitFor(async () => (await rect(".voice-terms-dialog")) === null);

// ---- The DiffSinger voice's warning (the dialog, opened directly) ---------------------------------
await evaluate(`window.__labelOpenVoiceTerms?.(${JSON.stringify(dsVoice)})`);
const dialogShown = await waitFor(async () => (await rect(".voice-terms-dialog")) !== null, 3000);
if (dialogShown) {
  await waitFor(async () => (await rect(".terms-tab")) !== null, 5000);
  check("a non-commercial vocoder is pointed out", (await text(".terms-warning"))?.includes("tuned_hifigan") && (await text(".terms-warning"))?.includes("CC-BY-NC"),
    String(await text(".terms-warning")));
  const dsTabs = JSON.parse(await evaluate(`JSON.stringify([...document.querySelectorAll('.terms-tab')].map(t => t.textContent))`));
  const groups = await evaluate(`[...document.querySelectorAll('.terms-tab-group')].map(g => g.textContent).join()`);
  check("a Vocoder heading before the vocoder's files", groups === "Vocoder", groups);
  check("its tabs: the voice's terms, then the vocoder's licence", JSON.stringify(dsTabs) === JSON.stringify(["terms.txt", "LICENSE.txt"]), JSON.stringify(dsTabs));
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  check("Escape closes it without marking it read", await waitFor(async () => (await rect(".voice-terms-dialog")) === null)
    && (await app.send({ type: "voice.terms", path: dsVoice, brief: true })).read === false);
} else {
  check("the DiffSinger voice's dialog opens", false, "no test hook");
}

// ---- Song credits -------------------------------------------------------------------------------
const credits = await app.send({ type: "project.credits" });
check("the song's credits name the voice, its author and its credits file",
  credits.ok && credits.voices === 1 && credits.text.includes("Voice: Terms Voice (UTAU)\nAuthor: Label tests\nWeb: https://example.com/terms-voice")
  && credits.text.includes("Recorded by Label tests") && credits.text.trim().endsWith("Made with Label"), JSON.stringify(credits.text));
await clickText(".menus .menu-button", "File");
check("File has Song Credits…", await waitFor(async () => (await rect(".menu-list")) !== null) && await clickText(".menu-list .menu-item", "Song Credits…"));
check("which shows them", await waitFor(async () => (await evaluate(`document.querySelector('.credits-text')?.value ?? ''`)).includes("Terms Voice")));
await clickText(".credits-dialog .dialog-button", "Close");
const saved = path.join(folder, "credits.txt");
const save = await app.send({ type: "app.saveText", text: credits.text, name: "Song - credits.txt", path: saved });
check("credits save to a file", save.ok && fs.readFileSync(saved, "utf8").includes("Terms Voice"));

await app.send({ type: "project.new", discardChanges: true });
app.close();
