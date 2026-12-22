// The effects panel (D): the current track's instrument and effects side by side; add, fold, bypass,
// change, reorder by drag and keyboard, remove. Usage: node effects-panel-test.mjs (app running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const waitFor = async (test, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};
const mouse = (type, x, y, extra = {}) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount: 1, ...extra });
const click = async (js) => {
  const b = await box(js);
  if (!b) throw new Error(`Nothing to click: ${js}`);
  await mouse("mousePressed", b.left + b.width / 2, b.top + b.height / 2);
  await mouse("mouseReleased", b.left + b.width / 2, b.top + b.height / 2);
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
};
const one = (s) => `document.querySelector(${JSON.stringify(s)})`;
const card = (name, rest = "") => one(`.effect-card[aria-label="${name}"]${rest}`);
const cards = () => app.evaluate(`[...document.querySelectorAll(".effect-card")].map((c) => c.getAttribute("aria-label")).join(",")`);
const saved = async () => (await state()).tracks[0].plugins.map((p) => p.name).join(",");

await app.send({ type: "project.new", discardChanges: true });
const track = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
await waitFor(() => app.evaluate(`!!${one(".track-header")}`));

await key("d", "KeyD", 68);
check("D opens the effects panel", await waitFor(() => app.evaluate(`!!${one(".effects-panel")}`)));
await click(one(".track-header .track-name"));
check("it follows the current track", await waitFor(async () => (await cards()) === (await saved()) && (await cards()) !== ""), await cards());
const instrument = await cards();

const add = async (name) => {
  await click(one(".effects-add .insert-add"));
  await waitFor(() => app.evaluate(`!!${one("[role=menuitem]")}`));
  await click(`[...document.querySelectorAll("[role=menuitem]")].find((e) => e.textContent === ${JSON.stringify(name)})`);
  return waitFor(async () => (await cards()).split(",").includes(name));
};
check("+ Effect adds an EQ after the instrument", (await add("EQ")) && (await cards()) === `${instrument},EQ`, await cards());
check("…and a Compressor after that", (await add("Compressor")) && (await cards()) === `${instrument},EQ,Compressor`, await cards());
check("an EQ has no key to choose", await app.evaluate(`!${card("EQ", " .effect-key")}`));
check("a compressor's key can be chosen on its card", await app.evaluate(`!!${card("Compressor", " .effect-key select")}`));
await shot(app, "effects-panel");

// One slider drag is one undo step.
const eqValue = async () => (await state()).tracks[0].plugins.find((p) => p.name === "EQ").params[0].value;
const before = await eqValue();
const slider = await box(card("EQ", " .effect-param input"));
const y = slider.top + slider.height / 2;
await mouse("mousePressed", slider.left + slider.width * 0.2, y);
for (let i = 1; i <= 4; i++) await mouse("mouseMoved", slider.left + slider.width * (0.2 + 0.15 * i), y);
await mouse("mouseReleased", slider.left + slider.width * 0.8, y);
check("a slider on the card changes the effect", await waitFor(async () => Math.abs((await eqValue()) - before) > 1e-6), `${before} -> ${await eqValue()}`);
await app.send({ type: "edit.undo" });
check("…and one undo takes the whole drag back", await waitFor(async () => Math.abs((await eqValue()) - before) < 1e-6), String(await eqValue()));

await click(card("EQ", " .insert-power"));
check("the dot bypasses an effect", await waitFor(async () => (await state()).tracks[0].plugins.find((p) => p.name === "EQ").enabled === false));
await click(card("EQ", " .insert-power"));

await click(card("EQ", " .effect-card-name"));
check("clicking a title folds the card", await waitFor(async () => (await box(card("EQ"))).width < 40));
await key("d", "KeyD", 68);
await waitFor(() => app.evaluate(`!${one(".effects-panel")}`));
await key("d", "KeyD", 68);
check("a folded card is still folded when the panel opens again", await waitFor(async () => (await box(card("EQ")))?.width < 40));
await click(card("EQ", " .effect-card-name"));
check("…and opens with another click", await waitFor(async () => (await box(card("EQ"))).width > 200));

// Drag the compressor's title in front of the EQ, and past the instrument (it stays first).
const drag = async (name, toX, modifiers = 0) => {
  const from = await box(card(name, " .effect-card-name"));
  const at = from.top + from.height / 2;
  await mouse("mousePressed", from.left + 20, at);
  for (let i = 1; i <= 5; i++) await mouse("mouseMoved", from.left + 20 + ((toX - from.left - 20) * i) / 5, at, { modifiers });
  const line = await waitFor(() => app.evaluate(`!!${one(".effects-drop-line")}`), 1000);
  await mouse("mouseReleased", toX, at, { modifiers });
  return line;
};
const eqBox = await box(card("EQ"));
const line = await drag("Compressor", eqBox.left + 30);
check("dragging a title shows where it will go", line);
check("…and moves the effect there", await waitFor(async () => (await saved()) === `${instrument},Compressor,EQ` && (await cards()) === (await saved())), await cards());
check("a drag doesn't fold the card", (await box(card("Compressor"))).width > 200);
await drag("EQ", (await box(one(".effect-card"))).left + 10);
check("nothing goes before the instrument", await waitFor(async () => (await saved()) === `${instrument},EQ,Compressor`), await saved());

await app.evaluate(`${card("EQ", " .effect-card-name")}.focus()`);
await key("ArrowRight", "ArrowRight", 39, 1);
check("Alt+Right moves the focused effect", await waitFor(async () => (await cards()) === `${instrument},Compressor,EQ`), await cards());
check("…which keeps the keyboard", await waitFor(() => app.evaluate(`document.activeElement === ${card("EQ", " .effect-card-name")}`)));

await click(card("EQ", " .insert-more"));
await waitFor(() => app.evaluate(`!!${one("[role=menuitem]")}`));
await click(`[...document.querySelectorAll("[role=menuitem]")].find((e) => e.textContent === "Remove")`);
check("Remove takes the effect off", await waitFor(async () => (await saved()) === `${instrument},Compressor` && (await cards()) === (await saved())), await cards());

// The mixer and the panel share the place under the song.
await key("x", "KeyX", 88);
check("the mixer takes the panel's place", await waitFor(() => app.evaluate(`!!${one(".mixer")} && !${one(".effects-panel")}`)));
await key("d", "KeyD", 68);
check("…and the panel the mixer's", await waitFor(() => app.evaluate(`!${one(".mixer")} && !!${one(".effects-panel")}`)));

await app.send({ type: "track.delete", id: track.id });
check("with no track the panel says what to do", await waitFor(async () => (await app.evaluate(`${one(".effects-empty")}?.textContent ?? ""`)).startsWith("Select a track")));
await click(one(".effects-panel .icon-button"));
check("× closes it", await waitFor(() => app.evaluate(`!${one(".effects-panel")}`)));
const errors = app.logs.filter((l) => l.startsWith("EXCEPTION"));
check("no page errors", errors.length === 0, errors.join("\n"));
process.exit(0);
