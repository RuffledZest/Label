// The status bar's MIDI light (transport/MidiActivity, the tick's midiIn): dim until a note comes in
// on the MIDI input, lights when one does (with or without a track to play it), and clicking it
// opens Settings on the MIDI tab. Notes go through midi.note, the path musical typing takes.
// Usage: node midi-activity-test.mjs   (app running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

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
check("clicking it opens Settings on the MIDI tab",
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
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
await app.send({ type: "plugin.add", target: "master", effect: "limiter" });
await app.send({ type: "track.add", kind: "audio" }); // the current track now, so a row has one to change
const inMixer = (await app.send({ type: "project.state" })).state.tracks[0].plugins[0].name;
await sleep(500);
await app.evaluate(`document.querySelector('.status-load').click()`);
await sleep(800);
const rows = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.load-panel li')].map((r) => r.innerText.replace(/\\s+/g, " ")))`).then(JSON.parse);
check("clicking it lists the instruments and effects with their load and delay", rows.length === 2 && rows.some((r) => r.startsWith(inMixer) && /%$/.test(r)) && rows.some((r) => /Limiter.*Master.* ms .*%/.test(r)), JSON.stringify(rows));
await shot(app, "load-panel");
const panelOpen = () => app.evaluate(`document.querySelector('.load-panel') !== null`);
const currentTrack = () => app.evaluate(`document.querySelector('.track-header[data-current="true"] .track-name')?.textContent ?? null`);
const trackBefore = await currentTrack();
const row = (name) => `[...document.querySelectorAll('.load-panel li button')].find((b) => b.innerText.includes(${JSON.stringify(name)}))`;
await app.evaluate(`${row("Master")}.click()`);
await sleep(200);
check("the master's row changes nothing: it has no track to select", (await app.evaluate(`${row("Master")}.disabled`)) && (await currentTrack()) === trackBefore, `${trackBefore} -> ${await currentTrack()}`);
await app.evaluate(`${row("Keys")}.click()`);
await sleep(400);
check("a row selects its track, and the list stays", trackBefore !== "Keys" && (await currentTrack()) === "Keys" && (await panelOpen()), `${trackBefore} -> ${await currentTrack()}`);
await app.evaluate(`document.querySelector('.load-panel').dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true }))`);
await sleep(200);
check("Escape closes it, back to its button", !(await panelOpen()) && (await app.evaluate(`document.activeElement.classList.contains('status-load')`)));
await app.evaluate(`document.querySelector('.status-load').click()`);
await sleep(800);
await app.evaluate(`document.querySelector('.load-panel-foot > .text-button').click()`);
await sleep(500);
check("its button opens Settings on the Audio tab",
  (await app.evaluate(`document.querySelector('dialog[open] [role=tab][aria-selected=true]')?.textContent ?? null`)) === "Audio");
await app.evaluate(`[...document.querySelectorAll('dialog[open] button')].find((b) => b.textContent === 'Done')?.click()`);

await app.send({ type: "project.new", discardChanges: true });
app.close();
