// MIDI keyboards in Audio Settings (Audio Settings → MIDI tab → Keyboards): every MIDI keyboard or
// controller connected, each on or off, and "Look again" for one just plugged in. This PC may have
// none, so the list part checks what's there; turning a keyboard off and on runs only when one is
// connected, and puts it back as found (it's the user's real setting).
// Usage: node midi-devices-test.mjs   (app running with the DevTools port)
import { connect, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const waitFor = async (fn, ms = 6000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};

const listed = await app.send({ type: "midi.devices" });
check("the engine lists the keyboards (maybe none)", listed.ok && Array.isArray(listed.keyboards), JSON.stringify(listed.keyboards));
const wrong = await app.send({ type: "midi.setDeviceEnabled", id: "no-such-keyboard", enabled: false });
check("a keyboard that isn't there can't be turned off, and it says so", !wrong.ok && /isn't connected/.test(wrong.error ?? ""), JSON.stringify(wrong));

// ---- In Audio Settings -------------------------------------------------------------------------
await app.evaluate("document.activeElement?.blur()");
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: ",", code: "Comma", windowsVirtualKeyCode: 188, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: ",", code: "Comma", windowsVirtualKeyCode: 188, modifiers: 2 });
check("Audio Settings opens", await waitFor(async () => (await app.evaluate("document.querySelector('dialog[open] h2')?.textContent ?? null")) === "Audio Settings"));
check("it opens on the Audio tab", await waitFor(async () => (await app.evaluate(`document.querySelector('dialog[open] [role=tab][aria-selected=true]')?.textContent ?? null`)) === "Audio"));
check("the Audio tab has no MIDI rows", (await app.evaluate(`!!document.querySelector('dialog[open] .settings-keyboards')`)) === false);
await app.evaluate(`[...document.querySelectorAll('dialog[open] [role=tab]')].find((t) => t.textContent === 'MIDI').click()`);
check("the MIDI tab has a Keyboards row", await waitFor(async () => (await app.evaluate(`!!document.querySelector('dialog[open] #settings-panel-midi .settings-keyboards')`)) === true));
check("and fits without scrolling", await app.evaluate(`(() => { const d = document.querySelector('dialog[open]'); return d.scrollHeight <= d.clientHeight + 1; })()`), await app.evaluate(`(() => { const d = document.querySelector('dialog[open]'); return d.scrollHeight + ' > ' + d.clientHeight; })()`));

const shown = await app.evaluate(`JSON.stringify({
  boxes: document.querySelectorAll('dialog[open] .settings-keyboard-list input[type=checkbox]').length,
  none: document.querySelector('dialog[open] .settings-keyboards-none')?.textContent ?? null })`).then(JSON.parse);
check(listed.keyboards.length ? "a box per keyboard" : "says no keyboard is connected",
  listed.keyboards.length ? shown.boxes === listed.keyboards.length : shown.none === "No MIDI keyboard connected.", JSON.stringify(shown));

await app.evaluate(`document.querySelector('dialog[open] .settings-keyboards-rescan').click()`);
check("Look again searches", await waitFor(async () => (await app.evaluate(`document.querySelector('dialog[open] .settings-keyboards-rescan')?.textContent`)) === "Looking…", 1500));
check("and comes back with the list", await waitFor(async () => (await app.evaluate(`document.querySelector('dialog[open] .settings-keyboards-rescan')?.textContent`)) === "Look again", 6000));

if (listed.keyboards.length) {
  const first = listed.keyboards[0];
  const toggled = await app.send({ type: "midi.setDeviceEnabled", id: first.id, enabled: !first.enabled });
  check(`${first.name} turns ${first.enabled ? "off" : "on"}`, toggled.ok && toggled.keyboards.find((k) => k.id === first.id)?.enabled === !first.enabled);
  const back = await app.send({ type: "midi.setDeviceEnabled", id: first.id, enabled: first.enabled });
  check("and back as it was", back.ok && back.keyboards.find((k) => k.id === first.id)?.enabled === first.enabled);
}

await app.evaluate(`[...document.querySelectorAll('dialog[open] button')].find((b) => b.textContent === 'Done')?.click()`);
check("Done closes it", await waitFor(async () => (await app.evaluate("!!document.querySelector('dialog[open]')")) === false, 3000));
app.close();
