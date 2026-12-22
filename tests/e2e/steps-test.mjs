// The step grid on a drum clip: hits on and off, dragging along a row, loudness, the step size,
// undo, hits played off the grid, and the Notes tool beside it.
// Usage: node steps-test.mjs (app running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, clickCount = 1, modifiers = 0) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount, modifiers });
const drag = async (from, to, modifiers = 0) => {
  await mouse("mousePressed", ...from, 1, modifiers);
  if (from !== to) for (let i = 1; i <= 5; i++) await mouse("mouseMoved", from[0] + ((to[0] - from[0]) * i) / 5, from[1] + ((to[1] - from[1]) * i) / 5, 1, modifiers);
  await mouse("mouseReleased", ...to, 1, modifiers);
};
const press = (at) => drag(at, at);
const press2 = (at) => drag(at, at, 2); // Ctrl
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
};
const byText = (selector, text) => `[...document.querySelectorAll(${JSON.stringify(selector)})].find((e) => e.textContent.trim().startsWith(${JSON.stringify(text)}))`;
const click = async (js) => {
  const b = await box(js);
  if (!b) throw new Error(`Nothing to click: ${js}`);
  await press([b.left + b.width / 2, b.top + b.height / 2]);
};

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const track = await app.send({ type: "track.add", kind: "instrument", preset: "drums" });
const clip = await app.send({ type: "clip.addMidi", trackId: track.id, start: 0, length: 4 });
/** The clip's hits as "36@0.25", in time order. */
const notes = async () => (await state()).tracks[0].clips[0].notes;
const hits = async () => (await notes()).map((n) => `${n.pitch}@${Math.round(n.start * 1000) / 1000}`).sort().join(" ");
const becomes = async (label, want) => check(label, await waitFor(async () => (await hits()) === want, 3000), await hits());

await waitFor(() => app.evaluate(`!!document.querySelector('[data-clip-id="${clip.id}"]')`));
const lane = await box(`document.querySelector('[data-clip-id="${clip.id}"]')`);
await press([lane.left + 40, lane.top + 40]);
await mouse("mousePressed", lane.left + 40, lane.top + 40, 2);
await mouse("mouseReleased", lane.left + 40, lane.top + 40, 2);
check("a drum clip opens on the step grid", await waitFor(() => app.evaluate(`!!document.querySelector(".pr-grid[data-steps]")`)));
await sleep(300);
/** The middle of a drum's step (64 px a beat as it opens). */
const at = async (pitch, beat, size = 0.25) => {
  const grid = await box(`document.querySelector(".pr-grid")`);
  return [grid.left + (beat + size / 2) * 64, grid.top + (127 - pitch) * 14 + 7];
};

check("with the kick in view", await app.evaluate(`document.querySelector('.pr-key[aria-label="Kick"]').getBoundingClientRect().bottom <= document.querySelector(".piano-roll-scroll").getBoundingClientRect().bottom - 8`));
// ---- On, off, several ------------------------------------------------------------------------------
await press(await at(36, 0));
await becomes("a click adds a hit", "36@0");
check("…a step long, at 100", await notes().then(([n]) => Math.abs(n.length - 0.25) < 1e-6 && n.velocity === 100));
await press(await at(36, 0));
await becomes("a click on it takes it out", "");
await drag(await at(42, 0), await at(42, 1.75));
await becomes("dragging along a row fills its steps", "42@0 42@0.25 42@0.5 42@0.75 42@1 42@1.25 42@1.5 42@1.75");
await drag(await at(42, 0.75), await at(42, 0.25));
await becomes("dragging from a hit empties them", "42@0 42@1 42@1.25 42@1.5 42@1.75");
await app.send({ type: "edit.undo" });
await becomes("a drag is one undo step", "42@0 42@0.25 42@0.5 42@0.75 42@1 42@1.25 42@1.5 42@1.75");
const row = await at(36, 2);
await press([row[0], row[1] + 14 * 3]);
await sleep(200);
check("a row without a drum takes no hits", !(await hits()).includes("33@"), await hits());

// ---- Loudness --------------------------------------------------------------------------------------
const hat = await at(42, 1);
await drag(hat, [hat[0], hat[1] + 40]);
check("dragging a hit down makes it quieter, that one only", await waitFor(async () => {
  const all = await notes();
  return all.length === 8 && all.every((n) => n.velocity === (n.start === 1 ? 60 : 100));
}), (await notes()).map((n) => n.velocity).join());
const [from, to] = [await at(43, 0), await at(41, 0.5)];
await drag([from[0] - 6, from[1]], to, 2); // Ctrl: a box over the first three
await drag(await at(42, 0.25), [(await at(42, 0.25))[0], hat[1] - 20]);
check("selected hits change together", await waitFor(async () => (await notes()).filter((n) => n.start < 0.7).every((n) => n.velocity === 120)), (await notes()).map((n) => `${n.start}:${n.velocity}`).join());

await app.send({ type: "clip.setNotes", id: clip.id, notes: [0, 0.5, 1.1, 1.5, 3.5].map((start) => ({ pitch: 42, start, length: 0.25, velocity: 100 })) });
await sleep(200);
await app.evaluate(`document.activeElement?.blur()`);
await key("Escape", "Escape", 27);
await drag(await at(42, 0), await at(42, 1.5), 2); // the box starts on a hit
check("a Ctrl-drag from a hit selects, and moves nothing", await waitFor(() => app.evaluate(`document.querySelectorAll('.pr-note[data-selected="true"]').length === 4`)) && (await hits()) === "42@0 42@0.5 42@1.1 42@1.5 42@3.5", await hits());
await press2(await at(42, 0));
check("a Ctrl-click takes one out of the selection", await waitFor(() => app.evaluate(`document.querySelectorAll('.pr-note[data-selected="true"]').length === 3`)));
await press([(await at(42, 1.25))[0] - 7, (await at(42, 1.25))[1]]);
await becomes("the step after a late hit is its own", "42@0 42@0.5 42@1.1 42@1.25 42@1.5 42@3.5");
await key("a", "KeyA", 65, 2);
await key("d", "KeyD", 68, 2);
check("Ctrl+D repeats the bar in the next bar", await waitFor(async () => (await notes()).filter((n) => n.start >= 4).map((n) => Math.round(n.start * 100) / 100).sort().join() === "4,4.5,5.1,5.25,5.5,7.5"), await hits());

// ---- Step size, played hits ------------------------------------------------------------------------
await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 38, start: 0.97, length: 0.05, velocity: 90 }] });
await waitFor(() => app.evaluate(`document.querySelectorAll(".pr-note").length === 1`));
await click(byText(".piano-roll-bar button", "Step 1/16"));
await click(byText("[role=menuitemradio], [role=menuitem]", "1/8 triplet"));
check("the step size is in the bar", await waitFor(() => app.evaluate(`!!${byText(".piano-roll-bar button", "Step 1/8 triplet")}`)));
await drag(await at(42, 0, 1 / 3), await at(42, 2 / 3, 1 / 3));
await becomes("three triplet steps to a beat", "38@0.97 42@0 42@0.333 42@0.667");
await press(await at(38, 1, 1 / 3));
await becomes("a hit played early is taken out by its step", "42@0 42@0.333 42@0.667");
await click(byText(".piano-roll-bar button", "Step 1/8 triplet"));
await click(byText("[role=menuitemradio], [role=menuitem]", "1/16"));
await waitFor(() => app.evaluate(`!!${byText(".piano-roll-bar button", "Step 1/16")}`));

// ---- Past the clip's end; a picture ----------------------------------------------------------------
const beat = (pitch, starts, velocity = 100) => starts.map((start) => ({ pitch, start, length: 0.25, velocity }));
await app.send({ type: "clip.setNotes", id: clip.id, notes: [...beat(36, [0, 1.5, 2.5, 4, 5.5, 6.5]), ...beat(38, [1, 3, 5, 7], 115), ...beat(42, [0, 0.5, 1, 1.5, 2, 2.5, 3, 4, 4.5, 5, 5.5, 6, 6.5, 7], 70), ...beat(46, [3.5, 7.5], 85)] });
await sleep(300);
await shot(app, "steps");
await press(await at(49, 8));
check("a step past the end makes the clip a bar longer", await waitFor(async () => Math.abs((await state()).tracks[0].clips[0].length - 6) < 0.01), String((await state()).tracks[0].clips[0].length));

// ---- A clip off the beat ------------------------------------------------------------------------------
await app.send({ type: "clip.trim", id: clip.id, start: 0.05, length: 4, offset: 0 }); // a tenth of a beat late
await app.send({ type: "clip.setNotes", id: clip.id, notes: [] });
await sleep(300);
await press([(await at(36, 1))[0] - 6, (await at(36, 1))[1]]);
await becomes("a step in a clip off the beat is on the song's beat", "36@0.9");
await app.send({ type: "clip.trim", id: clip.id, start: 0, length: 4, offset: 0 });
await app.send({ type: "clip.setNotes", id: clip.id, notes: beat(36, [0]) });
await sleep(300);

// ---- The Notes tool --------------------------------------------------------------------------------
await click(byText(".pr-tools button", "Notes"));
check("Notes brings the piano roll's own tools back", await waitFor(() => app.evaluate(`!document.querySelector(".pr-grid[data-steps]") && !!document.querySelector(".piano-roll-grid")`)));
const kick = await at(36, 0);
await drag(kick, [kick[0] + 64, kick[1]]);
check("where dragging moves a note", await waitFor(async () => (await hits()) === "36@1"), await hits());
await click(byText(".pr-tools button", "Steps"));
check("and Steps comes back", await waitFor(() => app.evaluate(`!!document.querySelector(".pr-grid[data-steps]")`)));

await app.send({ type: "project.new", discardChanges: true });
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
