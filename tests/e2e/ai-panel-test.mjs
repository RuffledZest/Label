// The assistant's chat panel, used as a person would (docs/plan-ai.md step 3), against the stand-in
// AI (mock-ai.mjs): open it from the transport bar, set it up in its settings, type a request,
// watch the answer stream in with a plain record of every change, answer a question before it
// deletes your own track, Stop, and undo a request in one click.
// The user's assistant settings are put back at the end; the mock's key never touches theirs.
// Screenshots land in tests/e2e/.work/ai-panel/ (to look at, not checked).
// Usage: node ai-panel-test.mjs   (app running with the DevTools port; run-all.mjs does it)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";
import { startMockAi } from "./mock-ai.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const shots = path.join(here, ".work", "ai-panel");
fs.mkdirSync(shots, { recursive: true });
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);

const app = await connect();
const ai = await startMockAi();
const state = async () => (await app.send({ type: "project.state" })).state;
const saved = (await app.send({ type: "ai.settings" })).settings;

const q = (selector) => JSON.stringify(selector);
const box = (selector) => app.evaluate(`JSON.stringify(document.querySelector(${q(selector)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const text = (selector) => app.evaluate(`document.querySelector(${q(selector)})?.textContent ?? null`);
const all = (selector) => app.evaluate(`[...document.querySelectorAll(${q(selector)})].map((e) => e.textContent)`);
const mouse = (type, x, y, buttons) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount: 1 });
async function clickAt(b) {
  await mouse("mousePressed", b.left + b.width / 2, b.top + b.height / 2, 1);
  await mouse("mouseReleased", b.left + b.width / 2, b.top + b.height / 2, 0);
  await sleep(250);
}
/** Clicks the button (or element) whose text is `label`, inside `within`. Scrolled to first: with agents
    let in, the settings are longer than the test's window and Save is below its edge. */
async function clickText(label, within = "body") {
  await app.evaluate(`[...document.querySelector(${q(within)})?.querySelectorAll("button") ?? []]
    .find((e) => e.textContent.trim() === ${q(label)})?.scrollIntoView({ block: "nearest" })`);
  const b = await app.evaluate(`JSON.stringify([...document.querySelector(${q(within)})?.querySelectorAll("button") ?? []]
    .find((e) => e.textContent.trim() === ${q(label)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (!b) throw new Error(`no "${label}" button`);
  await clickAt(b);
}
async function typeInto(selector, value) {
  await clickAt(await box(selector));
  await app.evaluate(`(() => { const e = document.querySelector(${q(selector)}); e.select?.(); return true; })()`);
  await app.call("Input.insertText", { text: value });
  await sleep(100);
}
const pressEnter = async () => {
  for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: "Enter", code: "Enter", windowsVirtualKeyCode: 13 });
  await sleep(200);
};
async function waitFor(test, ms = 15000) {
  for (let t = 0; t < ms; t += 100) {
    if (await test()) return true;
    await sleep(100);
  }
  return false;
}

try {
  await app.send({ type: "project.new", discardChanges: true });
  // A first-time user: no key for this (mock) provider yet.
  await app.send({ type: "ai.setSettings", protocol: "anthropic", baseUrl: ai.url, model: "claude-opus-5-5", effort: "medium" });
  await app.send({ type: "ai.setKey", key: "" });

  await clickText("Assistant", ".transport-bar");
  const panel = await box(".assistant");
  const arrange = await box(".arrange");
  check("the Assistant button opens a panel on the right of the song", panel && panel.width > 250 && arrange && panel.left >= arrange.right - 1,
    JSON.stringify({ panel, arrangeRight: arrange?.right }));
  check("without a key it offers to set it up", /Add your Anthropic key/.test((await text(".assistant-empty")) ?? ""));
  await app.screenshot(path.join(shots, "1-first-open.png"));

  // Settings, filled in as a person would.
  await clickText("Set up the assistant", ".assistant");
  check("the settings show where the key is kept", /Credential Manager|Keychain|until Label closes/.test((await text(".assistant-settings")) ?? ""));
  // Never type a test key unless the form points at the stand-in AI: a key goes to the provider
  // and address the form shows, and those may be the user's real ones.
  const address = await app.evaluate(`document.querySelector(".assistant-settings input[type=url]").value`);
  check("the settings show the provider's current address", address === ai.url, address);
  if (address !== ai.url) throw new Error("the settings form doesn't show the stand-in AI's address; stopping before typing a key");
  await typeInto(".assistant-settings input[type=password]", "test-key-panel");
  await app.screenshot(path.join(shots, "2-settings.png"));
  await clickText("Save", ".assistant-settings");
  const afterSave = (await app.send({ type: "ai.settings" })).settings;
  check("saving stores the key (the page never gets it back)", afterSave.hasKey && !JSON.stringify(afterSave).includes("test-key-panel"));
  check("and goes back to the conversation, with suggestions", (await all(".assistant-suggestion")).length === 3);

  // A request: typed, Enter.
  ai.requests.length = 0;
  ai.script((req, n) => {
    if (n === 1) return { text: "Adding a pad. ", calls: [{ name: "add_track", args: { kind: "instrument", preset: "pad", name: "AI Pad" } }] };
    if (n === 2) return { calls: [{ name: "set_tempo", args: { bpm: 96 } }] };
    return { text: "Added a pad track and set the tempo to 96 BPM." };
  });
  await typeInto(".assistant-compose textarea", "add a warm pad");
  await pressEnter();
  check("the message shows as sent", (await all(".assistant-user")).includes("add a warm pad"));
  const answered = await waitFor(async () => (await text(".assistant-reply:last-child .assistant-text")) === "Added a pad track and set the tempo to 96 BPM.");
  check("the answer streams into the panel", answered, (await text(".assistant-reply:last-child")) ?? "");
  const activity = await all(".assistant-activity li");
  check("each change is listed plainly", activity.some((a) => /Added a pad track “AI Pad”/.test(a)) && activity.some((a) => /96 BPM/.test(a)), JSON.stringify(activity));
  check("the box is empty again, ready for the next one", (await app.evaluate(`document.querySelector(".assistant-compose textarea").value`)) === "");
  await app.screenshot(path.join(shots, "3-answer.png"));

  let s = await state();
  check("the song changed", s.tracks.some((t) => t.name === "AI Pad") && Math.abs(s.bpm - 96) < 1e-6);
  await clickText("Undo these changes", ".assistant");
  s = await state();
  check("“Undo these changes” takes the whole request back", !s.tracks.some((t) => t.name === "AI Pad") && Math.abs(s.bpm - 120) < 1e-6, `${s.tracks.length} tracks, ${s.bpm}`);

  // A question before deleting the user's own track, answered in the panel.
  const mine = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
  ai.requests.length = 0;
  ai.script((req, n) => n === 1 ? { calls: [{ name: "delete_track", args: { track_id: mine.id } }] } : { text: "Deleted it." });
  await typeInto(".assistant-compose textarea", "remove the keys");
  await pressEnter();
  const asked = await waitFor(async () => !!(await box(".assistant-question")));
  check("the panel asks before the AI deletes the user's track", asked && /Keys/.test((await text(".assistant-question")) ?? ""));
  await app.screenshot(path.join(shots, "4-question.png"));
  await clickText("Delete", ".assistant-question");
  await waitFor(async () => (await text(".assistant-reply:last-child .assistant-text")) === "Deleted it.");
  s = await state();
  check("Delete lets it go ahead", !s.tracks.some((t) => t.id === mine.id));

  // Unpacking the user's folder asks to unpack (its tracks stay), not to delete.
  const pad = await app.send({ type: "track.add", kind: "instrument", preset: "pad" });
  const group = await app.send({ type: "track.add", kind: "folder", tracks: [pad.id] });
  ai.requests.length = 0;
  ai.script((req, n) => n === 1 ? { calls: [{ name: "unpack_folder", args: { folder_id: group.id } }] } : { text: "Unpacked it." });
  await typeInto(".assistant-compose textarea", "no folders please");
  await pressEnter();
  const askedUnpack = await waitFor(async () => /unpack/.test((await text(".assistant-question")) ?? ""));
  const buttons = await all(".assistant-question button");
  check("unpacking the user's folder asks to unpack it, with an Unpack button", askedUnpack && buttons.includes("Unpack") && !buttons.includes("Delete"),
    `${(await text(".assistant-question")) ?? ""} ${JSON.stringify(buttons)}`);
  await clickText("Unpack", ".assistant-question");
  await waitFor(async () => (await text(".assistant-reply:last-child .assistant-text")) === "Unpacked it.");
  s = await state();
  check("Unpack lets it go ahead; the track stays", !s.tracks.some((t) => t.id === group.id) && s.tracks.some((t) => t.id === pad.id));

  // Stop while the AI is still thinking.
  ai.script(() => ({ stall: true }));
  await typeInto(".assistant-compose textarea", "take your time");
  await pressEnter();
  await waitFor(async () => (await all(".assistant-compose button")).includes("Stop"), 5000);
  await clickText("Stop", ".assistant-compose");
  const stopped = await waitFor(async () => (await text(".assistant-reply:last-child .assistant-meta")) === "Stopped.", 5000);
  check("Stop ends it, and says so", stopped && (await all(".assistant-compose button")).includes("Send"));

  // Typing in the panel doesn't drive the transport (Space is play elsewhere).
  const playingBefore = (await state()).playing ?? false;
  await typeInto(".assistant-compose textarea", "a b");
  check("typing a space in the panel doesn't start playback", ((await state()).playing ?? false) === playingBefore
    && (await app.evaluate(`document.querySelector(".assistant-compose textarea").value`)) === "a b");

  await clickText("New chat", ".assistant");
  check("New chat clears the conversation", (await all(".assistant-user")).length === 0);
  await app.screenshot(path.join(shots, "5-new-chat.png"));

  await clickAt(await box(".assistant [aria-label='Close the assistant']"));
  check("closing gives the song its width back", !(await box(".assistant")) || (await box(".assistant")).width === 0);
} finally {
  await app.send({ type: "ai.stop" });
  await app.send({ type: "ai.setSettings", protocol: "anthropic", baseUrl: ai.url, model: "x", effort: "" });
  await app.send({ type: "ai.setKey", key: "" });
  await app.send({ type: "ai.setSettings", protocol: saved.protocol, baseUrl: saved.baseUrl, model: saved.model, effort: saved.effort, fallback: saved.fallback });
  const back = (await app.send({ type: "ai.settings" })).settings;
  check("the user's assistant settings are as they were", back.protocol === saved.protocol && back.baseUrl === saved.baseUrl && back.hasKey === saved.hasKey);
  await app.send({ type: "project.new", discardChanges: true });
  await ai.close();
  app.close();
}
