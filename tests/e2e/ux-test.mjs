// The UX pass (8 Dec 2026): zoom buttons and Z, the shortcut sheet, Count-in/Punch as words, mixer
// faders in line, each plugin once in + Track, clips named after their track, the voice in the
// Vocal Editor, the status bar's latency.
// Usage: node ux-test.mjs   (app running with the DevTools port; the test voicebank in .work/voice,
// written by run-all.mjs with LabelTests --make-test-voice)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep, toolbarOverflow } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const voice = path.join(here, ".work", "voice", "Label Test Voice");
const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const q = JSON.stringify;
const state = async () => (await app.send({ type: "project.state" })).state;
// Scrolled into view first: a long menu scrolls, and a click must land on what it means.
const rect = (js) => app.evaluate(`(() => { const e = (${js}); e?.scrollIntoView({ block: "nearest" }); return JSON.stringify(e?.getBoundingClientRect() ?? null); })()`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const click = async (r, count = 1) => {
  const x = r.left + r.width / 2, y = r.top + r.height / 2;
  await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y, button: "left", buttons: 0 });
  for (let c = 1; c <= count; c++) {
    await mouse("mousePressed", x, y, 1, c);
    await mouse("mouseReleased", x, y, 0, c);
  }
  await sleep(250);
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "rawKeyDown", key: k, code, modifiers, windowsVirtualKeyCode: vk });
  await app.call("Input.dispatchKeyEvent", { type: "char", key: k, text: k.length === 1 ? k : undefined, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, modifiers, windowsVirtualKeyCode: vk });
  await sleep(300);
};
const waitFor = async (fn, ms = 3000) => {
  for (let t = 0; t < ms; t += 50) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};
const beatPx = () => app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.arrange [style*="--beat-px"]')).getPropertyValue('--beat-px'))`);
const dialogTitle = () => app.evaluate(`document.querySelector("dialog[open] h2")?.textContent ?? null`);

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "track.add", kind: "instrument" });
await app.send({ type: "track.add", kind: "vocal" });
let s = await state();
const keys = s.tracks[0], vocal = s.tracks[1];

// ---- Clips are named after their track ---------------------------------------------------
await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 4 });
await app.send({ type: "clip.addMidi", trackId: vocal.id, start: 60, length: 4 });
s = await state();
check("a new clip is named after its track", s.tracks[0].clips[0]?.name === keys.name, q([s.tracks[0].clips[0]?.name, keys.name]));
check("…on a vocal track too", s.tracks[1].clips[0]?.name === vocal.name, q([s.tracks[1].clips[0]?.name, vocal.name]));

// ---- Zoom: buttons, and Z shows the whole song ---------------------------------------------
await app.evaluate(`document.activeElement?.blur(), true`);
const before = await beatPx();
await click(await rect(`document.querySelector(".zoom-button[aria-label='Zoom in']")`));
const zoomedIn = await beatPx();
check("+ zooms in (twice as wide)", Math.abs(zoomedIn / before - 2) < 0.01, `${before} -> ${zoomedIn}`);
await click(await rect(`document.querySelector(".zoom-button[aria-label='Zoom out']")`));
check("− zooms back out", Math.abs((await beatPx()) - before) < 0.01);
await key("z", "KeyZ", 90);
const songEnd = Math.max(s.length, s.end);
const fits = await app.evaluate(`(() => {
  const el = document.querySelector('.arrange');
  const px = parseFloat(getComputedStyle(document.querySelector('.arrange [style*="--beat-px"]')).getPropertyValue('--beat-px'));
  return JSON.stringify({ scrollLeft: el.scrollLeft, beatPx: px, view: el.clientWidth - ${232} });
})()`).then(JSON.parse);
const secondsShown = (fits.view / fits.beatPx) * (60 / s.bpm);
check("Z shows the whole song from its start", fits.scrollLeft === 0 && secondsShown >= songEnd && secondsShown < songEnd * 1.2,
  q({ ...fits, secondsShown, songEnd }));

// ---- Count-in and Punch say what they are ----------------------------------------------------
const countIn = await app.evaluate(`document.querySelector(".count-in")?.textContent`);
const punch = await app.evaluate(`document.querySelector(".punch")?.textContent`);
check("Count-in and Punch are words, not icons", countIn === "Count-in" && punch === "Punch", q([countIn, punch]));
await click(await rect(`document.querySelector(".count-in")`));
check("…and Count-in still switches count-in", await waitFor(async () => (await state()).countIn === true));
await click(await rect(`document.querySelector(".count-in")`));
await waitFor(async () => (await state()).countIn === false);

// ---- The shortcut sheet ------------------------------------------------------------------------
await key("?", "Slash", 191, 8);
check("? opens the shortcut sheet", (await dialogTitle()) === "Keyboard shortcuts");
check("…with Close focused (not the list)", (await app.evaluate(`document.activeElement?.textContent`)) === "Close");
const sideways = await app.evaluate(`(() => { const s = document.querySelector(".shortcuts-scroll"); return s.scrollWidth - s.clientWidth; })()`);
check("…which scrolls down, never sideways", sideways <= 1, String(sideways));
await key("Escape", "Escape", 27);
check("Escape closes it", await waitFor(async () => (await dialogTitle()) === null));
await key("F1", "F1", 112);
check("F1 opens it too", (await dialogTitle()) === "Keyboard shortcuts");
await key("Escape", "Escape", 27);
await waitFor(async () => (await dialogTitle()) === null);
await click(await rect(`document.querySelector(".status-shortcuts")`));
check("so does the status bar's All shortcuts", (await dialogTitle()) === "Keyboard shortcuts");
await key("Escape", "Escape", 27);
await waitFor(async () => (await dialogTitle()) === null);

// ---- About (Help menu): the version, and only the project's own pages open -------------------------
const info = await app.send({ type: "app.info" });
await click(await rect(`[...document.querySelectorAll(".menus button")].find((b) => b.textContent === "Help")`));
await click(await rect(`[...document.querySelectorAll("[role^=menuitem]")].find((e) => e.textContent.startsWith("About"))`));
check("Help → About shows the name and version", (await dialogTitle()) === `${info.name} ${info.version}`, `${await dialogTitle()}`);
check("…with links to the project's pages", (await app.evaluate(`document.querySelectorAll("dialog[open] .about-link").length`)) === 4);
await key("Escape", "Escape", 27);
await waitFor(async () => (await dialogTitle()) === null);

// Help → Report a Problem…: what would be sent is shown (its page isn't opened here).
await click(await rect(`[...document.querySelectorAll(".menus button")].find((b) => b.textContent === "Help")`));
await click(await rect(`[...document.querySelectorAll("[role^=menuitem]")].find((e) => e.textContent.startsWith("Report a Problem"))`));
check("Help → Report a Problem… asks what happened", (await dialogTitle()) === "Report a Problem" && (await waitFor(() => app.evaluate(`document.activeElement?.matches(".report-happened textarea")`))));
await waitFor(() => app.evaluate(`!!document.querySelector(".report-details")`));
const added = await app.evaluate(`document.querySelector(".report-details")?.textContent ?? ""`);
check("…and shows what it adds: the version, the system, the audio device", added.startsWith(`${info.name} ${info.version}, `) && added.includes("Audio: "), added);
await app.call("Input.insertText", { text: "The bass stopped after I froze it." });
await sleep(300);
check("…and can go to GitHub or, copied, to Discord", await app.evaluate(`(() => { const labels = [...document.querySelectorAll("dialog[open] button")].map((b) => b.textContent); return labels.includes("Continue on GitHub") && labels.includes("Copy and Open Discord"); })()`));
await shot(app, "report");
await key("Escape", "Escape", 27);
await waitFor(async () => (await dialogTitle()) === null);
const refused = await app.send({ type: "app.openLink", url: "https://example.com/" });
const lookalike = await app.send({ type: "app.openLink", url: `${info.repository}Evil` });
const otherInvite = await app.send({ type: "app.openLink", url: `${info.community}x` });
check("Label won't open other addresses", refused.ok === false && lookalike.ok === false && otherInvite.ok === false, JSON.stringify([refused, lookalike, otherInvite]));

// ---- Status bar: the figure says what it is ----------------------------------------------------
const status = await app.evaluate(`document.querySelector(".status-delay")?.textContent ?? ""`);
check("the status bar says the ms figure is the delay", /^Delay \d+\+? ms$/.test(status.trim()), status);

// ---- Mixer: faders in line, even when one strip has more in it ---------------------------------
await app.send({ type: "plugin.add", target: keys.id, effect: "eq" });
await key("x", "KeyX", 88);
await waitFor(() => app.evaluate(`!!document.querySelector(".mixer")`));
await sleep(400);
const faderTops = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".strip .fader")].map((f) => Math.round(f.getBoundingClientRect().top)))`).then(JSON.parse);
check("every strip's fader starts at the same height", faderTops.length >= 3 && new Set(faderTops).size === 1, q(faderTops));
await key("x", "KeyX", 88);

// ---- + Track lists each plugin once ------------------------------------------------------------
await click(await rect(`document.querySelector(".add-track")`));
const items = await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role^=menuitem]")].map((e) => e.textContent))`).then(JSON.parse);
await key("Escape", "Escape", 27);
const names = items.filter((t) => !t.startsWith("Instrument:") && !/Track|Bus/.test(t));
check("+ Track lists no plugin twice", new Set(names.map((n) => n.replace(/ \(.*\)$/, ""))).size === names.length, q(names));

// ---- The Vocal Editor shows the voice ------------------------------------------------------------
if (fs.existsSync(path.join(voice, "oto.ini"))) {
  await app.send({ type: "vocal.setVoice", trackId: vocal.id, path: voice });
  s = await state();
  await key("z", "KeyZ", 90); // the whole song: the clip at 60 s is on screen
  await click(await rect(`document.querySelector('[data-clip-id="${s.tracks[1].clips[0].id}"]')`), 2);
  const shown = await waitFor(() => app.evaluate(`!!document.querySelector(".pr-voice .track-voice-name")`));
  const voiceName = await app.evaluate(`document.querySelector(".pr-voice .track-voice-name")?.textContent ?? ""`);
  check("the Vocal Editor's Track panel shows the voice", shown && voiceName.includes("Label Test Voice"), voiceName);
  await key("Escape", "Escape", 27);
  await key("Escape", "Escape", 27);
} else {
  check("the test voicebank exists (run-all writes it)", false, voice);
}

// ---- The transport bar fits the window -------------------------------------------------------------
// 1280 is the window's first size (engine/app/MainComponent.cpp), 960 the narrowest it goes (Main.cpp).
const barLeft = [];
const barOut = await toolbarOverflow(app, ".transport-bar", [1920, 1280, 1100, 960], async (width) => {
  barLeft.push(await app.evaluate(`(() => { const s = [...document.querySelectorAll(".transport-bar .text-button")].find((b) => b.textContent.trim() === "Save");
    return ${width} + ":" + document.querySelector(".transport-bar").dataset.fit + (s && s.offsetWidth ? "" : " no Save"); })()`));
  await shot(app, `bar-${width}`);
});
check("no button of the transport bar is cut off, from the widest window to the narrowest", barOut.length === 0, barOut.join("; ") || barLeft.join(", "));
check("…and Save is there at each width", !barLeft.some((b) => b.includes("no Save")), barLeft.join(", "));

// Leave the zoom as it was: the suites after this one share the app, and zoomed out, a click on
// the ruler snaps to whole bars (song-end-test's End flag click landed on bar 2).
for (let i = 0; i < 5 && Math.abs((await beatPx()) / before - 1) > 0.001; i++) {
  const area = await rect(`document.querySelector(".arrange")`);
  // Label zooms by exp(-deltaY * 0.0015) per Ctrl+wheel event (Arrange.tsx).
  const deltaY = -Math.log(before / (await beatPx())) / 0.0015;
  await app.call("Input.dispatchMouseEvent", { type: "mouseWheel", x: area.left + 400, y: area.top + 100, deltaX: 0, deltaY, modifiers: 2 });
  await sleep(200);
}
await app.evaluate(`document.querySelector(".arrange").scrollLeft = 0, true`); // the wheel zooms around the pointer
await sleep(200);
check("the zoom is back where it started (for the suites after this one)", Math.abs((await beatPx()) / before - 1) < 0.01, `${await beatPx()} vs ${before}`);

await app.send({ type: "project.new", discardChanges: true });
process.exit(failed ? 1 : 0);
