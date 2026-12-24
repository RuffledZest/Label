// The status bar's MIDI light (transport/MidiActivity, the tick's midiIn): dim until a note comes in
// on the MIDI input, lights when one does (with or without a track to play it), and clicking it
// opens Audio Settings on the MIDI tab. Notes go through midi.note, the path musical typing takes.
// Usage: node midi-activity-test.mjs   (app running with the DevTools port)
import { connect, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const light = () => app.evaluate(`document.querySelector('.status-midi-light')?.dataset.on ?? null`);
/** Plays a note and watches the light every 15 ms for up to a second: did it come on? */
const lightsFor = async (pitch) => {
  await app.evaluate(`window.__lit = false; window.__watch = setInterval(() => { if (document.querySelector('.status-midi-light')?.dataset.on === 'true') window.__lit = true; }, 15); true`);
  await app.send({ type: "midi.note", note: pitch, velocity: 0.8 });
  await sleep(200);
  await app.send({ type: "midi.note", note: pitch, velocity: 0 });
  await sleep(800);
  return app.evaluate(`(() => { clearInterval(window.__watch); return window.__lit; })()`);
};

await app.send({ type: "project.new", discardChanges: true });
await sleep(400);
check("the status bar has a MIDI light", (await light()) !== null);
await sleep(500);
check("dim with nothing coming in", (await light()) === "false");

check("a note lights it, even with no track to play it", await lightsFor(60));
check("and it goes dim again", (await light()) === "false");

await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
await sleep(500);
check("a note on the selected track lights it too", await lightsFor(64));

await app.evaluate(`document.activeElement?.blur(); document.querySelector('.status-midi').click()`);
await sleep(800);
check("clicking it opens Audio Settings on the MIDI tab",
  (await app.evaluate(`document.querySelector('dialog[open] [role=tab][aria-selected=true]')?.textContent ?? null`)) === "MIDI");
await app.evaluate(`[...document.querySelectorAll('dialog[open] button')].find((b) => b.textContent === 'Done')?.click()`);
await sleep(400);
await app.evaluate(`document.querySelector('.status-device').click()`);
await sleep(800);
check("the device button still opens it on the Audio tab",
  (await app.evaluate(`document.querySelector('dialog[open] [role=tab][aria-selected=true]')?.textContent ?? null`)) === "Audio");
await app.evaluate(`[...document.querySelectorAll('dialog[open] button')].find((b) => b.textContent === 'Done')?.click()`);

// Beside it, the audio load (transport/EngineLoad): a share of the engine's time, once a second.
await sleep(1500);
const load = await app.evaluate(`(() => { const b = document.querySelector('.status-load'); return b && { text: b.querySelector('.status-load-text').textContent, state: b.dataset.state, wide: b.scrollWidth <= b.clientWidth }; })()`);
check("the audio load shows a percentage", /^\d{1,3}%$/.test(load?.text ?? "") && load.wide, JSON.stringify(load));
await app.evaluate(`document.querySelector('.status-load').click()`);
await sleep(800);
check("clicking it opens Settings on the Audio tab",
  (await app.evaluate(`document.querySelector('dialog[open] [role=tab][aria-selected=true]')?.textContent ?? null`)) === "Audio");
await app.evaluate(`[...document.querySelectorAll('dialog[open] button')].find((b) => b.textContent === 'Done')?.click()`);

await app.send({ type: "project.new", discardChanges: true });
app.close();
