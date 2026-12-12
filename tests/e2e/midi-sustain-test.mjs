// Musical typing's sustain pedal (Tab) and MIDI panic (midi.controller, midi.panic): a note let go
// while Tab is held keeps sounding until Tab comes up; Edit → MIDI Panic stops every note at once.
// Levels come from the transport's ticks while it plays (the track has no clips, so all it plays
// is what's typed). The built-in synth (4OSC) honours the pedal.
// Usage: node midi-sustain-test.mjs   (app running with the DevTools port)
import { connect, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 8000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};
const CTRL = 2;
const key = (type, k, code, vk, modifiers = 0) => app.call("Input.dispatchKeyEvent", { type, key: k, code, windowsVirtualKeyCode: vk, modifiers });
const tap = async (k, code, vk, modifiers = 0) => { await key("keyDown", k, code, vk, modifiers); await key("keyUp", k, code, vk, modifiers); await sleep(200); };
const statusText = () => app.evaluate(`document.querySelector('.musical-typing')?.textContent ?? ""`);

const user = await app.send({ type: "midi.settings" });
await app.send({ type: "midi.set", followSelection: true });
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
await waitFor(async () => (await state()).tracks[0]?.live === true);
const trackId = (await state()).tracks[0].id;

await app.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
const levelNow = async () => {
  const ticks = JSON.parse(await app.evaluate(`JSON.stringify(window.__ticks.splice(0))`));
  return Math.max(-100, ...ticks.map((t) => Math.max(...(t.levels?.[trackId] ?? [-100]))));
};
/** Plays C4 (A) for 300 ms and reads the level from 600 to 900 ms after it's let go. */
const tailAfterRelease = async () => {
  await key("keyDown", "a", "KeyA", 65);
  await sleep(300);
  await key("keyUp", "a", "KeyA", 65);
  await sleep(600);
  await levelNow();
  await sleep(300);
  return levelNow();
};

await app.evaluate("document.activeElement?.blur()");
await tap("k", "KeyK", 75, CTRL);
check("musical typing is on, and says Tab sustains", /Tab sustain/.test(await statusText()), await statusText());
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "transport.play" });
await sleep(500);

const plain = await tailAfterRelease();
await sleep(1500);   // let it fade
await levelNow();

await key("keyDown", "Tab", "Tab", 9);
await sleep(150);
check("holding Tab shows sustain", / · sustain/.test(await statusText()), await statusText());
const sustained = await tailAfterRelease();
check("a note let go while Tab is held keeps sounding", sustained > plain + 15 && sustained > -45, `sustained ${sustained.toFixed(1)} dB, without ${plain.toFixed(1)} dB`);
await key("keyUp", "Tab", "Tab", 9);
await sleep(1200);
await levelNow();
await sleep(300);
const afterPedal = await levelNow();
check("and fades once Tab comes up", afterPedal < sustained - 15, `${afterPedal.toFixed(1)} dB`);
check("Tab didn't move the focus off the page", (await app.evaluate(`document.activeElement === document.body || document.activeElement === null`)) === true);

// ---- Panic -------------------------------------------------------------------------------------
await key("keyDown", "Tab", "Tab", 9);
await key("keyDown", "a", "KeyA", 65);
await sleep(300);
await key("keyUp", "a", "KeyA", 65);
await sleep(300);
const stuck = await levelNow();
await app.send({ type: "midi.panic" });
await sleep(800);
await levelNow();
await sleep(300);
const afterPanic = await levelNow();
check("MIDI panic stops a held note at once (the pedal still down)", afterPanic < stuck - 15 && afterPanic < -50, `before ${stuck.toFixed(1)} dB, after ${afterPanic.toFixed(1)} dB`);
await key("keyUp", "Tab", "Tab", 9);
await app.send({ type: "transport.stop" });
await tap("k", "KeyK", 75, CTRL);

check("Edit has MIDI Panic", await (async () => {
  const box = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.menu-button')].find((b) => b.textContent === 'Edit').getBoundingClientRect())`).then(JSON.parse);
  for (const type of ["mousePressed", "mouseReleased"])
    await app.call("Input.dispatchMouseEvent", { type, x: box.left + 10, y: box.top + 10, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount: 1 });
  await sleep(400);
  const found = await app.evaluate(`[...document.querySelectorAll('[role=menuitem]')].some((e) => e.textContent.startsWith('MIDI Panic'))`);
  await key("keyDown", "Escape", "Escape", 27); await key("keyUp", "Escape", "Escape", 27);
  return found;
})());

await app.send({ type: "midi.set", followSelection: user.followSelection });
await app.send({ type: "project.new", discardChanges: true });
app.close();
