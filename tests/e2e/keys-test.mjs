// The key-command editor (arranging step 7c; Settings → Shortcuts): a command gets new keys, the
// app acts on them (and no longer on the old ones), a key another command uses moves only after
// saying so, and Reset / Reset All bring the defaults back. The user's own shortcuts are put back
// as they were.
// Usage: node keys-test.mjs   (app running with the DevTools port)
import { connect, sleep, shot } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 3000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await fn()) return true;
  return false;
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
};
const clickText = (sel, text) =>
  app.evaluate(`(() => { const b = [...document.querySelectorAll(${JSON.stringify(sel)})].find(e => e.textContent.trim() === ${JSON.stringify(text)}); b?.click(); return !!b; })()`);
const row = (id) => `.shortcut-editor-row[data-command="${id}"]`;
const rowKeys = (id) => app.evaluate(`[...document.querySelectorAll('${row(id)} kbd')].map(k => k.textContent).join(" ")`);

const user = await app.send({ type: "keys.get" });
check("the user's shortcut changes can be read", user.ok && typeof user.bindings === "object", JSON.stringify(user));
await app.send({ type: "project.new", discardChanges: true });

// Settings → Shortcuts.
await key(",", "Comma", 188, 2); // Ctrl+,
await waitFor(async () => app.evaluate(`!!document.querySelector(".settings-tabs, [role=tablist]")`));
check("the Shortcuts tab is in Settings", await clickText("[role=tab]", "Shortcuts"));
await sleep(300);
// Start from the defaults, through the editor itself (the user's changes come back at the end).
await clickText(".shortcut-editor-footer button", "Reset All to Defaults");
await sleep(300);
check("it lists the commands with their keys", (await rowKeys("toggleLoop")) === "L" && (await rowKeys("redo")) === "Ctrl+Shift+Z Ctrl+Y");

// Loop on F6.
await app.evaluate(`document.querySelector('${row("toggleLoop")} button').click(); true`);
await sleep(200);
check("Change waits for keys", (await app.evaluate(`document.querySelector('${row("toggleLoop")} .shortcut-editor-keys').textContent`)) === "Press keys…");
await key("F6", "F6", 117);
await sleep(300);
check("F6 becomes Loop's key", (await rowKeys("toggleLoop")) === "F6");
check("…and is saved", JSON.stringify((await app.send({ type: "keys.get" })).bindings) === JSON.stringify({ toggleLoop: ["F6"] }));

// A key another command has: Mixer on K asks first.
await app.evaluate(`document.querySelector('${row("toggleMixer")} button').click(); true`);
await sleep(200);
await key("k", "KeyK", 75);
await sleep(300);
const alert = await app.evaluate(`document.querySelector(".shortcut-conflict")?.textContent ?? ""`);
check("a key in use says which command has it", alert.includes("Metronome on or off"), alert);
await shot(app, "keys-conflict");
check("…and changes nothing until told", (await rowKeys("toggleMetronome")) === "K" && (await rowKeys("toggleMixer")) === "X");
await clickText(".shortcut-conflict button", "Use it here");
await sleep(300);
check("Use it here moves K to the mixer", (await rowKeys("toggleMixer")) === "K" && (await rowKeys("toggleMetronome")) === "");
await shot(app, "keys-editor");

// Close Settings: the app uses the new keys.
await clickText(".dialog-actions button", "Done");
await sleep(400);
const loopBefore = (await state()).loop;
await key("F6", "F6", 117);
check("F6 now turns looping on or off", await waitFor(async () => (await state()).loop !== loopBefore));
const loopNow = (await state()).loop;
await key("l", "KeyL", 76);
await sleep(400);
check("…and L no longer does", (await state()).loop === loopNow);
const loopLabel = await app.evaluate(`[...document.querySelectorAll("[aria-label], [title]")].map(e => e.getAttribute("aria-label") || e.title).find(t => /^Loop/.test(t)) ?? ""`);
check("the Loop button's label shows the new key", loopLabel.endsWith("(F6)"), loopLabel);

// A clip command on a new key: D duplicates the selected clip, but not while the piano roll is
// open (there the clip being edited is selected, and D must not copy it).
await key(",", "Comma", 188, 2);
await waitFor(async () => app.evaluate(`!!document.querySelector("[role=tablist]")`));
await clickText("[role=tab]", "Shortcuts");
await sleep(300);
await app.evaluate(`document.querySelector('${row("duplicate")} button').click(); true`);
await sleep(200);
await key("g", "KeyG", 71);
await sleep(300);
check("G becomes Duplicate's key", (await rowKeys("duplicate")) === "G");
await clickText(".dialog-actions button", "Done");
await sleep(400);
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const click = async (x, y, clickCount = 1) => {
  for (const type of ["mousePressed", "mouseReleased"])
    await app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount });
  await sleep(250);
};
const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 8 });
const clipCount = async () => (await state()).tracks.find((x) => x.id === t.id).clips.length;
let clipBox = null;
for (let i = 0; i < 50 && !clipBox; i++) { await sleep(100); clipBox = await rect(`[data-clip-id="${c.id}"]`); }
await click(clipBox.left + 40, clipBox.top + 40);
await key("g", "KeyG", 71);
check("G duplicates the selected clip", await waitFor(async () => (await clipCount()) === 2), `${await clipCount()} clips`);
await click(clipBox.left + 40, clipBox.top + 40, 2);
check("double-clicking the clip opens the piano roll", await waitFor(async () => (await rect(".piano-roll")) !== null));
await key("g", "KeyG", 71);
await sleep(600);
check("…where G leaves the clip alone", (await clipCount()) === 2 && (await rect(".piano-roll")) !== null, `${await clipCount()} clips`);
await key("Escape", "Escape", 27);
await sleep(300);

// The piano roll's own keys change here too: Select all notes on Ctrl+Shift+A.
await app.send({ type: "clip.setNotes", id: c.id, notes: [{ pitch: 60, start: 0, length: 1, velocity: 100 }, { pitch: 64, start: 1, length: 1, velocity: 100 }] });
await key(",", "Comma", 188, 2);
await waitFor(async () => app.evaluate(`!!document.querySelector("[role=tablist]")`));
await clickText("[role=tab]", "Shortcuts");
await sleep(300);
check("the piano roll's keys are listed", (await rowKeys("notesSelectAll")) === "Ctrl+A" && (await rowKeys("notesQuantize")) === "Q");
await app.evaluate(`document.querySelector('${row("notesSelectAll")} button').click(); true`);
await sleep(200);
await key("A", "KeyA", 65, 2 | 8); // Ctrl+Shift
await sleep(300);
check("Ctrl+Shift+A becomes Select all notes' key", (await rowKeys("notesSelectAll")) === "Ctrl+Shift+A", await rowKeys("notesSelectAll"));
await clickText(".dialog-actions button", "Done");
await sleep(400);
const selectedNotes = () => app.evaluate(`document.querySelectorAll('.piano-roll [data-note][data-selected="true"]').length`);
clipBox = await rect(`[data-clip-id="${c.id}"]`);
await click(clipBox.left + 40, clipBox.top + 40, 2);
await waitFor(async () => (await rect(".piano-roll")) !== null);
await key("A", "KeyA", 65, 2 | 8);
check("in the piano roll, Ctrl+Shift+A selects every note", await waitFor(async () => (await selectedNotes()) === 2), `${await selectedNotes()} selected`);
await key("Escape", "Escape", 27); // select nothing
await key("a", "KeyA", 65, 2);
await sleep(400);
check("…and Ctrl+A no longer does (nor selects clips behind it)", (await selectedNotes()) === 0 && (await rect(".piano-roll")) !== null, `${await selectedNotes()} selected`);
await key("Escape", "Escape", 27);
await sleep(300);

// Reset All.
await key(",", "Comma", 188, 2);
await waitFor(async () => app.evaluate(`!!document.querySelector("[role=tablist]")`));
await clickText("[role=tab]", "Shortcuts");
await sleep(300);
check("Reset All to Defaults is offered", await clickText(".shortcut-editor-footer button", "Reset All to Defaults"));
await sleep(300);
check("…and brings every default back", (await rowKeys("toggleLoop")) === "L" && (await rowKeys("toggleMixer")) === "X" && (await rowKeys("toggleMetronome")) === "K" && (await rowKeys("duplicate")) === "Ctrl+D" && (await rowKeys("notesSelectAll")) === "Ctrl+A");
check("…with nothing left saved", JSON.stringify((await app.send({ type: "keys.get" })).bindings) === "{}");

// The user's own shortcuts back in Label's settings (the app reads them when it next starts).
// What a key did: a message for a moment, the list under Undo History, and the switch in Settings.
await app.send({ type: "keys.set", bindings: {}, messages: true });
await app.call("Page.reload");
await waitFor(() => app.evaluate(`!!document.querySelector(".key-message-place")`), 10000);
await sleep(500);
const message = () => app.evaluate(`document.querySelector(".key-message")?.textContent ?? ""`);
const loops = (await state()).loop;
await key("l", "KeyL", 76);
check("L says where the loop went", await waitFor(async () => (await message()) === (loops ? "LLoop off" : "LLoop on")), await message());
await shot(app, "keys-message");
check("…and the message goes by itself", await waitFor(async () => (await message()) === "", 4000));
await key("l", "KeyL", 76);
await app.send({ type: "track.add", kind: "audio" });
await sleep(300);
await key("z", "KeyZ", 90, 2);
check("Undo names the step", await waitFor(async () => (await message()).startsWith("Ctrl+ZUndid: ")), await message());
await key("s", "KeyS", 83);
await sleep(400);
check("a key Label answers itself gets no second message", (await message()) === "" && (await app.evaluate(`!!document.querySelector(".notice:not(.sound-off)")`)));
await key("z", "KeyZ", 90, 1 | 2);
await waitFor(() => app.evaluate(`!!document.querySelector("#history-tab-keys")`));
await app.evaluate(`document.querySelector("#history-tab-keys").click(); true`);
await sleep(200);
const pressed = JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll(".history-key")].map((r) => [r.querySelector("kbd").textContent, r.querySelector(".history-name").textContent]))`));
check("Keys pressed lists them, the newest first", pressed.some(([k, x]) => k === "S" && x.startsWith("Place the playhead")) && pressed.findIndex(([k]) => k === "S") < pressed.findIndex(([k]) => k === "L"), JSON.stringify(pressed));
await shot(app, "keys-pressed-list");
await key("Escape", "Escape", 27);
await app.send({ type: "keys.set", messages: false });
check("the switch is saved, and leaves the keys alone", await app.send({ type: "keys.get" }).then((r) => r.messages === false && JSON.stringify(r.bindings) === "{}"));
await app.call("Page.reload");
await waitFor(() => app.evaluate(`!!document.querySelector(".key-message-place")`), 10000);
await sleep(500);
await key("l", "KeyL", 76);
await sleep(300);
check("switched off, no message appears", (await message()) === "");
await key("l", "KeyL", 76);

await app.send({ type: "keys.set", bindings: user.bindings ?? {}, messages: user.messages !== false });
await clickText(".dialog-actions button", "Done");
await app.send({ type: "project.new", discardChanges: true });
await sleep(300);

// ---- Find a command by its name (Ctrl+Shift+P) -----------------------------------------------------
await app.evaluate("document.activeElement?.blur()");
const finder = () => app.evaluate(`!!document.querySelector(".command-finder[open]")`);
const rows = () => app.evaluate(`[...document.querySelectorAll(".command-row .command-label")].map(e => e.textContent)`);
const openFinder = async () => {
  await key("P", "KeyP", 80, 2 + 8);
  return waitFor(finder);
};
await app.send({ type: "track.add", kind: "instrument", preset: "bass" });
await waitFor(async () => (await state()).tracks.length === 1);
await sleep(300);
check("Ctrl+Shift+P opens the command finder", await openFinder());
check("…with everything Label can do in it", (await rows()).length > 60, String((await rows()).length));
check("…but not what needs selected clips, with none selected", !(await rows()).includes("Duplicate the selected clips"));
await shot(app, "keys-finder");
await app.call("Input.insertText", { text: "comp" });
await sleep(150);
check("typing finds an effect for the current track", (await rows())[0]?.startsWith("Add Compressor to "), JSON.stringify((await rows()).slice(0, 4)));
await shot(app, "keys-finder-typed");
await key("Enter", "Enter", 13);
check("Enter adds it, and closes the finder", (await waitFor(async () => (await state()).tracks[0].plugins.length === 2)) && !(await finder()), JSON.stringify((await state()).tracks[0].plugins.map((p) => p.type)));
await openFinder();
check("what was used last is first next time", (await rows())[0]?.startsWith("Add Compressor to "), (await rows())[0]);
await app.call("Input.insertText", { text: "undo hist" });
await sleep(150);
await key("Enter", "Enter", 13);
check("a command that opens a window does", await waitFor(async () => app.evaluate(`!!document.querySelector("dialog[open]:not(.command-finder)")`)));
await key("Escape", "Escape", 27);
await sleep(200);
// What can be done to the current track, as in its menu.
await openFinder();
await app.call("Input.insertText", { text: "track: bass" });
await sleep(150);
const trackRows = await rows();
check("it lists what can be done to the current track, and not what can't be yet", JSON.stringify(trackRows.filter((r) => r.endsWith(" Track: Bass"))) === JSON.stringify(["Duplicate Track: Bass", "Delete Track: Bass"]), JSON.stringify(trackRows));
await key("Escape", "Escape", 27);
await sleep(200);
await openFinder();
await app.call("Input.insertText", { text: "duplicate track" });
await sleep(150);
await key("Enter", "Enter", 13);
check("choosing one does it", await waitFor(async () => (await state()).tracks.length === 2), JSON.stringify((await state()).tracks.map((x) => x.name)));
await app.send({ type: "edit.undo" });
await waitFor(async () => (await state()).tracks.length === 1);
await openFinder();
await app.call("Input.insertText", { text: "qqqq" });
await sleep(150);
check("it says so when nothing fits", (await rows()).length === 0 && (await app.evaluate(`document.querySelector(".command-none")?.textContent ?? ""`)).length > 0);
await key("Escape", "Escape", 27);
await sleep(200);
check("Escape closes it", !(await finder()));

// The user guide (Help → User Guide): its pages, a link between them, a search, and where it was left.
const openGuide = async () => {
  await openFinder();
  await app.call("Input.insertText", { text: "user guide" });
  await sleep(150);
  await key("Enter", "Enter", 13);
  return waitFor(() => app.evaluate(`!!document.querySelector(".guide-dialog[open]")`));
};
const guideTitle = () => app.evaluate(`document.querySelector(".guide-text h3")?.textContent ?? ""`);
check("the guide opens on its first page", (await openGuide()) && (await guideTitle()) === "Label user guide", await guideTitle());
await shot(app, "keys-guide");
await app.evaluate(`[...document.querySelectorAll(".guide-text .guide-link")].find((b) => b.textContent === "Drums").click()`);
check("a link goes to its page", await waitFor(async () => (await guideTitle()) === "Drums"), await guideTitle());
await shot(app, "keys-guide-page");
await app.evaluate(`document.querySelector(".guide-search").focus()`);
await app.call("Input.insertText", { text: "freeze track" });
check("a search lists sections, headings first", await waitFor(async () => (await app.evaluate(`document.querySelector(".guide-hit-title")?.textContent ?? ""`)) === "Freeze a track"));
await shot(app, "keys-guide-search");
await app.evaluate(`document.querySelector(".guide-hit").click()`);
const atHeading = () => app.evaluate(`(() => { const h = document.getElementById("guide-freeze-a-track"), t = document.querySelector(".guide-text"); return !!h && Math.abs(h.getBoundingClientRect().top - t.getBoundingClientRect().top) < 60; })()`);
check("one opens at its section", await waitFor(atHeading));
await key("Escape", "Escape", 27);
await waitFor(() => app.evaluate(`!document.querySelector(".guide-dialog[open]")`));
await openGuide();
check("opened again, it's where it was left", (await guideTitle()) === "Mixing" && (await atHeading()), await guideTitle());
await key("Escape", "Escape", 27);
await sleep(200);

// Sections of the user guide are listed after the commands, and open the guide there (left on another page).
await openGuide();
await app.evaluate(`[...document.querySelectorAll(".guide-page")].find((b) => b.textContent === "Drums").click()`);
await waitFor(async () => (await guideTitle()) === "Drums");
await key("Escape", "Escape", 27);
await sleep(200);
await openFinder();
await app.call("Input.insertText", { text: "freeze" });
await sleep(150);
const groups = await app.evaluate(`[...document.querySelectorAll(".command-row")].map(e => [e.querySelector(".command-label").textContent, e.querySelector(".command-group").textContent === "User Guide"])`);
const sectionAt = groups.findIndex(([label, guide]) => guide && label === "Freeze a track");
check("the finder lists sections of the guide, after the commands", sectionAt >= 0 && groups.findIndex(([, guide]) => guide) === groups.filter(([, guide]) => !guide).length, JSON.stringify(groups));
await shot(app, "keys-finder-guide");
for (let i = 0; i < sectionAt; i++) await key("ArrowDown", "ArrowDown", 40);
await key("Enter", "Enter", 13);
await waitFor(() => app.evaluate(`!!document.querySelector(".guide-dialog[open]")`));
await sleep(300);
const section = await app.evaluate(`(() => { const text = document.querySelector(".guide-text"), h = document.getElementById("guide-freeze-a-track"); return h && Math.round(h.getBoundingClientRect().top - text.getBoundingClientRect().top) + 0; })()`); // + 0: a -0 would come back as nothing
check("Enter opens the guide at that section", section !== null && section >= 0 && section < 120, String(section));
await shot(app, "keys-finder-guide-open");
await key("Escape", "Escape", 27);
await sleep(200);


await app.send({ type: "project.new", discardChanges: true });
app.close();
