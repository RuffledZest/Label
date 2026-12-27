// The "?" on each panel (ui/src/help/HelpButton): its card opens inside the window with the panel's own
// words, Escape and a press elsewhere close it and nothing else, and it leads to its place in the guide.
// Usage: node help-test.mjs   (app running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const waitFor = async (fn, ms = 4000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await fn()) return true;
  return false;
};
const box = async (sel) => JSON.parse(await app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`));
const press = async (sel, clicks = 1) => {
  const r = await box(sel);
  if (!r) throw new Error(`Nothing at ${sel}`);
  for (const [type, buttons] of [["mousePressed", 1], ["mouseReleased", 0]])
    await app.call("Input.dispatchMouseEvent", { type, x: r.left + r.width / 2, y: r.top + r.height / 2, button: "left", buttons, clickCount: clicks });
  await sleep(250);
};
const escape = async () => {
  for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  await sleep(250);
};
const card = () => app.evaluate(`document.querySelector(".help-card h2")?.textContent ?? null`);
const inside = () => app.evaluate(`(() => { const r = document.querySelector(".help-card").getBoundingClientRect(); return r.left >= 0 && r.top >= 0 && r.right <= innerWidth && r.bottom <= innerHeight; })()`);
const has = (sel) => app.evaluate(`!!document.querySelector(${JSON.stringify(sel)})`);

/** Opens a panel's card, looks at it, and closes it with Escape, which must leave the panel open. */
async function look(name, panel, title) {
  await waitFor(() => has(`${panel} .help-button`));
  await press(`${panel} .help-button`);
  check(`${name}: "?" opens its card`, (await card()) === title, String(await card()));
  check("...inside the window", await inside());
  await shot(app, name);
  await escape();
  check("...Escape closes the card, not the panel", (await card()) === null && (await has(panel)));
}

await app.send({ type: "project.new", discardChanges: true });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const drums = await app.send({ type: "track.add", kind: "instrument", preset: "drums" });
const vocal = await app.send({ type: "track.add", kind: "vocal" });
const clips = {};
for (const [name, track] of [["notes", keys], ["steps", drums], ["vocal", vocal]]) clips[name] = await app.send({ type: "clip.addMidi", trackId: track.id, start: 0, length: 8 });
await waitFor(() => has(`[data-clip-id="${clips.vocal.id}"]`));

await press(".status-load");
await look("load", ".load-panel", "Audio load");
await escape();
for (const [name, title] of [["notes", "Writing notes"], ["steps", "Drum steps"], ["vocal", "The Vocal Editor"]]) {
  await press(`[data-clip-id="${clips[name].id}"]`, 2);
  await look(name, ".piano-roll", title);
  await escape();
  await escape();
}
await app.evaluate(`document.activeElement?.blur()`);
const key = async (k, code, vk) => {
  for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: k, code, windowsVirtualKeyCode: vk });
  await sleep(300);
};
await key("x", "KeyX", 88);
await look("mixer", ".mixer", "The mixer");
await key("x", "KeyX", 88);
await key("d", "KeyD", 68);
await look("effects", ".effects-panel", "Effects, side by side");

await press(".effects-panel .help-button");
await press(".position");
check("a press elsewhere closes it", (await card()) === null);
await press(".effects-panel .help-button");
await app.evaluate(`document.querySelector(".help-card .text-button").click(); true`);
check("More in the guide opens the guide there", await waitFor(() => app.evaluate(`document.activeElement?.id === "guide-effects"`)), await app.evaluate(`document.activeElement?.id ?? ""`));
await escape();
await key("d", "KeyD", 68);

const browserOpen = await has(".browser");
if (!browserOpen) await key("b", "KeyB", 66);
await look("browser", ".browser", "The browser");
if (!browserOpen) await key("b", "KeyB", 66);

await app.send({ type: "project.new", discardChanges: true });
process.exit(0);
