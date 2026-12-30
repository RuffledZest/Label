// The effects panel (D): the current track's instrument and effects side by side; add, fold, bypass,
// change, reorder by drag and keyboard, remove. Usage: node effects-panel-test.mjs (app running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
// In the middle of the panel first: a card can be scrolled out of it.
const rawBox = (js) => app.evaluate(`JSON.stringify(${js}.getBoundingClientRect())`).then(JSON.parse);
const box = (js) => app.evaluate(`(() => { const e = ${js}, r = e?.getBoundingClientRect(), p = e?.closest(".effects-chain")?.getBoundingClientRect(); p && (r.left < p.left || r.right > p.right - 110) && e.scrollIntoView({ block: "nearest", inline: "center" }); return JSON.stringify(e?.getBoundingClientRect() ?? null); })()`).then(JSON.parse);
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
// Its top border is on screen: the drag edge over it once kept older pixels there (panelEdge.css).
await sleep(1200); // it has slid in
const top = (await rawBox(one(".effects-panel"))).top;
const picture = (await app.call("Page.captureScreenshot", { format: "png", clip: { x: 700, y: Math.round(top) - 4, width: 1, height: 9, scale: 1 } }))?.result?.data;
if (picture) {
  const rows = JSON.parse(await app.evaluate(`(async () => {
    const image = new Image();
    image.src = "data:image/png;base64,${picture}";
    await image.decode();
    const c = Object.assign(document.createElement("canvas"), { width: image.width, height: image.height }).getContext("2d");
    c.drawImage(image, 0, 0);
    const d = c.getImageData(0, 0, 1, image.height).data;
    return JSON.stringify(Array.from({ length: image.height }, (_, y) => d[y * 4]));
  })()`));
  check("its top border shows", Math.max(...rows) - Math.min(...rows) > 10, rows.join());
}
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
check("an effect added is in view", await app.evaluate(`(() => { const c = ${card("Compressor")}.getBoundingClientRect(), p = ${one(".effects-chain")}.getBoundingClientRect(); return c.left >= p.left && c.right <= p.right; })()`));
check("a compressor's key can be chosen on its card", await app.evaluate(`!!${card("Compressor", " .effect-key select")}`));
await shot(app, "effects-panel");
await app.evaluate(`${card(instrument, " .effect-card-name")}.click(); true`); // folded, so the other cards are in sight
await waitFor(async () => (await box(card(instrument))).width < 60);

// Dragging a point of the EQ's curve changes its frequency and gain together, as one undo step.
const paramOf = async (effect, id) => (await state()).tracks[0].plugins.find((p) => p.name === effect).params.find((p) => p.id === id).value;
const eqPoint = async () => [await paramOf("EQ", "Mid freq 1"), await paramOf("EQ", "Mid gain 1")];
const before = await eqPoint();
const dragBy = async (selector, dx, dy) => {
  const at = await box(selector), x = at.left + at.width / 2, y = at.top + at.height / 2;
  await mouse("mousePressed", x, y);
  for (let i = 1; i <= 4; i++) await mouse("mouseMoved", x + (dx * i) / 4, y + (dy * i) / 4);
  await mouse("mouseReleased", x + dx, y + dy);
};
await dragBy(card("EQ", ' .own-point[data-band="1"] .own-point-dot'), -60, -30);
check("dragging a point of the EQ's curve lowers its frequency and raises its gain", await waitFor(async () => {
  const [freq, gain] = await eqPoint();
  return freq < before[0] / 2 && gain > 6 && gain < 14;
}), `${before} -> ${await eqPoint()}`);
check("…and chooses its band's knobs", await app.evaluate(`${card("EQ", ' .eq-bands [aria-checked="true"]')}.textContent === "Band 1"`));
await shot(app, "eq-point");
for (const name of ["EQ", "Compressor"]) {
  const room = JSON.parse(await app.evaluate(`JSON.stringify((({ scrollHeight, clientHeight, scrollWidth, clientWidth }) => ({ scrollHeight, clientHeight, scrollWidth, clientWidth }))(${card(name, " .effect-card-body")}))`));
  check(`the ${name}'s knobs are all in sight`, room.scrollHeight <= room.clientHeight + 1 && room.scrollWidth <= room.clientWidth + 1, JSON.stringify(room));
}
await app.send({ type: "edit.undo" });
check("…and one undo takes both back", await waitFor(async () => (await eqPoint()).every((v, i) => Math.abs(v - before[i]) < 1e-3)), String(await eqPoint()));
const point = await box(card("EQ", ' .own-point[data-band="1"] .own-point-dot'));
await app.call("Input.dispatchMouseEvent", { type: "mouseWheel", x: point.left + point.width / 2, y: point.top + point.height / 2, deltaX: 0, deltaY: -100 });
check("scrolling over a point makes its band narrower", await waitFor(async () => (await paramOf("EQ", "Mid Q 1")) > 0.55), String(await paramOf("EQ", "Mid Q 1")));

// The spectrum behind the curve: there while the song plays, highest near the note, gone after.
const drawn = () => app.evaluate(`${card("EQ", " .own-spectrum")}?.getAttribute("d") ?? "missing"`);
check("the EQ draws no spectrum while nothing plays", (await drawn()) === "", await drawn());
const tune = await app.send({ type: "clip.addMidi", trackId: track.id, start: 0, length: 8 });
await app.send({ type: "clip.setNotes", id: tune.id, notes: [{ pitch: 69, start: 0, length: 16, velocity: 110 }] });
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "transport.play" });
const peak = async () => {
  const points = (await drawn()).slice(1, -1).split("L").map((p) => p.split(" ").map(Number)).filter(([, y]) => y < 149);
  if (!points.length) return null;
  const [x, y] = points.reduce((top, p) => (p[1] < top[1] ? p : top));
  return { hz: 20 * 1000 ** (x / 400), y };
};
const heard = await waitFor(async () => { const p = await peak(); return p && p.y < 100 && p.hz > 380 && p.hz < 1500; });
check("while it plays, the sound's spectrum shows, highest at the note or its first harmonics", heard, JSON.stringify(await peak()));
await shot(app, "eq-spectrum");
await app.send({ type: "transport.stop" });
check("…and falls away when it stops", await waitFor(async () => (await drawn()) === "", 8000));
await app.send({ type: "clip.delete", id: tune.id });

const threshold = await paramOf("Compressor", "threshold");
await dragBy(card("Compressor", " .levels-point .own-point-dot"), -30, 0);
check("the compressor's threshold is dragged on its curve", await waitFor(async () => (await paramOf("Compressor", "threshold")) < threshold - 5), `${threshold} -> ${await paramOf("Compressor", "threshold")}`);
await dragBy(card("Compressor", ' .own-knob[data-param="ratio"] .knob-dial'), 0, -40);
check("turning Ratio up compresses more", await waitFor(async () => (await paramOf("Compressor", "ratio")) > 5), String(await paramOf("Compressor", "ratio")));
await shot(app, "effect-knobs");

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

// ---- The synth's own panel: waves, knobs, envelopes, its effects ---------------------------------
const synth = async () => (await state()).tracks[0].plugins[0];
const param = async (id) => (await synth()).params.find((p) => p.id === id).value;
await sleep(400); // a title takes no click right after a drag
await app.evaluate(`${card(instrument, " .effect-card-name")}.click(); true`);
await waitFor(() => app.evaluate(`!!${one(".synth")}`));
check("the synth's card shows its oscillators, filter, envelopes and effects", await app.evaluate(`document.querySelectorAll(".effect-card .synth-part").length === 5`));
await shot(app, "synth-panel");
await click(one('.synth-waves button[aria-label="Saw"]'));
check("a click chooses a wave", await waitFor(async () => (await synth()).synth.waves[0] === 3), JSON.stringify((await synth()).synth.waves));
await app.send({ type: "edit.undo" });
check("...as one undo step", await waitFor(async () => (await synth()).synth.waves[0] === 1), JSON.stringify((await synth()).synth.waves));
const wasAttack = await param("ampAttack");
const handle = await box(one('.synth-part[data-part="amp"] .synth-handle[data-stage="attack"] .synth-handle-dot'));
const at = { x: handle.left + handle.width / 2, y: handle.top + handle.height / 2 };
await mouse("mousePressed", at.x, at.y);
for (const k of [8, 16, 24]) await mouse("mouseMoved", at.x + k, at.y);
await mouse("mouseReleased", at.x + 24, at.y);
check("dragging the envelope's first handle lengthens the attack", await waitFor(async () => (await param("ampAttack")) > wasAttack * 2), `${wasAttack} -> ${await param("ampAttack")}`);
const now = await rawBox(one('.synth-part[data-part="amp"] .synth-handle[data-stage="attack"] .synth-handle-dot'));
check("...and the handle stays under the pointer", Math.abs(now.left + now.width / 2 - at.x - 24) < 1.5, `${now.left + now.width / 2 - at.x}`);
await app.send({ type: "edit.undo" });
check("...as one undo step", await waitFor(async () => Math.abs((await param("ampAttack")) - wasAttack) < 1e-6), `${await param("ampAttack")}`);
await click(one('.synth-effect[data-effect="Reverb"] .synth-switch'));
check("its reverb turns on with a level that can be heard", await waitFor(async () => (await synth()).synth.reverb && (await param("reverbMix")) > 0.1), `${await param("reverbMix")}`);

// ---- The delay and the filter ----------------------------------------------------------------------
const added = async (effect) => (await app.send({ type: "plugin.add", target: (await state()).tracks[0].id, effect })).id;
const echo = await added("delay"), sweep = await added("filter");
await waitFor(async () => (await box(card("Filter")))?.width > 200);
check("a new delay keeps to a note, and its time knob waits", await app.evaluate(`${card("Delay", ' .own-choices [aria-checked="true"]')}.textContent === "Note" && ${card("Delay", ' .own-knob[data-param="time"]')}.dataset.off === "true"`));
await click(card("Delay", " .own-choices button:last-child"));
check("…until it is set to a time", await waitFor(async () => (await paramOf("Delay", "sync")) === 0 && (await app.evaluate(`!${card("Delay", " .own-row select")}`))));
await dragBy(card("Filter", " .own-point .own-point-dot"), -50, -40);
check("dragging the filter's point down in frequency and up sets both", await waitFor(async () => (await paramOf("Filter", "cutoff")) < 1500 && (await paramOf("Filter", "resonance")) > 0.2), `${await paramOf("Filter", "cutoff")} ${await paramOf("Filter", "resonance")}`);
await click(card("Filter", " .own-choices button:nth-child(2)"));
check("its kind can be chosen", await waitFor(async () => (await paramOf("Filter", "kind")) === 1));
await shot(app, "delay-filter");
for (const id of [echo, sweep]) await app.send({ type: "plugin.remove", id });
await waitFor(async () => (await cards()) === `${instrument},Compressor`);

// ---- An arpeggiator goes before the synth and stays there ------------------------------------------
await app.evaluate(`${card(instrument, " .effect-card-name")}.click(); true`);
await click(one(".effects-add .insert-add"));
await waitFor(() => app.evaluate(`!!${one("[role=menuitem]")}`));
await click(`[...document.querySelectorAll("[role=menuitem]")].find((e) => e.textContent === "Arpeggiator")`);
check("+ Effect puts an arpeggiator before the instrument", await waitFor(async () => (await cards()) === `Arpeggiator,${instrument},Compressor`), await cards());
await shot(app, "arpeggiator");
const arpParam = async (id) => (await synth()).params.find((p) => p.id === id).value;
await click(one('.arp-orders button[aria-label="Up and down"]'));
check("its order can be chosen", await waitFor(async () => (await arpParam("order")) === 2), `${await arpParam("order")}`);
const wide = await waitFor(() => app.evaluate(`${one(".arp-order-name")}.textContent === "Up and down" && ${one(".arp-hold")}.getBoundingClientRect().right <= ${card("Arpeggiator")}.getBoundingClientRect().right`));
check("a long name leaves the card its width", wide);
const refused = await app.send({ type: "plugin.add", target: "master", effect: "arpeggiator" });
check("the master has no notes for one", !refused.ok && refused.error.includes("instrument track"), refused.error);
// Chords go before it: one finger, then its notes in turn.
await click(one(".effects-add .insert-add"));
await waitFor(() => app.evaluate(`!!${one("[role=menuitem]")}`));
await click(`[...document.querySelectorAll("[role=menuitem]")].find((e) => e.textContent === "Chords")`);
check("+ Effect puts Chords before the arpeggiator", await waitFor(async () => (await cards()) === `Chords,Arpeggiator,${instrument},Compressor`), await cards());
check("a song without a key says which chords these are", (await app.evaluate(`${one(".chords-key p")}?.textContent`))?.includes("C major"));
await app.send({ type: "song.setKey", root: 9, scale: "Minor" });
check("…and with one shows it", await waitFor(() => app.evaluate(`${one(".chords-key select")}.value === "9" && !${one(".chords-key p")}`)));
await app.evaluate(`(() => { const s = ${one(".chords > label select")}; s.value = "1"; s.dispatchEvent(new Event("change", { bubbles: true })); })()`);
const chordsPlugin = async () => (await state()).tracks.flatMap((x) => x.plugins).find((p) => p.type === "labelChords");
check("its chord can be chosen", await waitFor(async () => (await chordsPlugin()).params.find((p) => p.id === "chord").text === "Seventh in key"));
await shot(app, "chords");
await app.send({ type: "song.setKey", scale: "Chromatic" });
await app.send({ type: "plugin.remove", id: (await chordsPlugin()).id });
await waitFor(async () => (await cards()) === `Arpeggiator,${instrument},Compressor`);
await app.send({ type: "plugin.remove", id: (await synth()).id });
await waitFor(async () => (await cards()) === `${instrument},Compressor`);

// The mixer and the panel share the place under the song.
await key("x", "KeyX", 88);
check("the mixer takes the panel's place", await waitFor(() => app.evaluate(`!!${one(".mixer")} && !${one(".effects-panel")}`)));
await key("d", "KeyD", 68);
check("…and the panel the mixer's", await waitFor(() => app.evaluate(`!${one(".mixer")} && !!${one(".effects-panel")}`)));

await app.send({ type: "track.delete", id: track.id });
check("with no track the panel says what to do", await waitFor(async () => (await app.evaluate(`${one(".effects-empty")}?.textContent ?? ""`)).startsWith("Select a track")));
await click(one(".effects-panel .icon-button:not(.help-button)"));
check("× closes it", await waitFor(() => app.evaluate(`!${one(".effects-panel")}`)));
const errors = app.logs.filter((l) => l.startsWith("EXCEPTION"));
check("no page errors", errors.length === 0, errors.join("\n"));
process.exit(0);
