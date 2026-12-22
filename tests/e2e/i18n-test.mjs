// The interface's languages (ui/src/i18n): choosing Japanese in Settings, everything following at
// once, the choice kept over a relaunch, and Enter while a Japanese input method is choosing
// characters. The choice is kept beside the user's own (LABEL_FORGET_PANELS=language).
// Usage: node i18n-test.mjs <exe>   (launches and kills the app itself)
import { spawn } from "node:child_process";
import { connect, debugEnv, shot, sleep, toolbarOverflow, useHook } from "./cdp.mjs";
import { kill } from "./platform.mjs";

const exe = process.argv[2];
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const launch = async () => {
  spawn(exe, [], { env: { ...debugEnv, LABEL_FORGET_PANELS: "language" }, detached: true, stdio: "ignore" }).unref();
  await sleep(1500); // connect waits for the page itself
  const opened = await connect();
  // The app was stopped with a song unsaved: answer "Restore unsaved work?", which has the keyboard.
  await opened.send({ type: "project.recover", restore: false });
  return opened;
};
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 50) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};

kill();
await sleep(1000);
let app = await launch();
const lang = () => app.evaluate("document.documentElement.lang");
const addTrack = () => app.evaluate(`document.querySelector(".add-track")?.textContent.replace("+", "").trim() ?? null`);
const heading = () => app.evaluate("document.querySelector('dialog[open] h2')?.textContent ?? null");
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(250);
};
const openSettings = async (tab) => {
  // Just after a launch the page may not be listening for keys yet: wait for its toolbar first.
  await waitFor(() => app.evaluate("!!document.querySelector('.transport-bar')"), 10000);
  await key(",", "Comma", 188, 2);
  await waitFor(() => app.evaluate("!!document.querySelector('#settings-tab-audio')"), 20000); // it lists the audio devices first
  await app.evaluate(`document.getElementById("settings-tab-${tab}").click()`);
  await sleep(200);
};
const chooseLanguage = async (id) => {
  await app.evaluate(`(() => { const s = document.querySelector("#settings-panel-language select");
    s.value = ${JSON.stringify(id)}; s.dispatchEvent(new Event("change", { bubbles: true })); })()`);
  await waitFor(async () => (await lang()) === id);
};

try {
  if ((await lang()) !== "en") { // left by a run that was cut short
    await app.send({ type: "ui.setLanguage", language: "en" });
    app.close(); kill(); await sleep(1500);
    app = await launch();
  }
  await app.send({ type: "project.new", discardChanges: true });
  check("starts in English", (await lang()) === "en" && (await addTrack()) === "Track", `${await lang()} ${await addTrack()}`);

  await openSettings("language");
  await chooseLanguage("ja");
  check("choosing Japanese in Settings: the open window follows at once", (await heading()) === "オーディオ設定", await heading());
  check("…and what is behind it", (await addTrack()) === "トラック", String(await addTrack()));
  await app.evaluate(`document.getElementById("settings-tab-shortcuts").click()`);
  await sleep(200);
  check("the shortcut list is in Japanese", await app.evaluate(`document.querySelector('[data-command="togglePlay"] .shortcut-editor-label')?.textContent === "再生または停止"`));
  await shot(app, "shortcuts-ja");
  await app.evaluate(`document.getElementById("settings-tab-audio").click()`);
  await sleep(200);
  await shot(app, "settings-ja");
  await key("Escape", "Escape", 27);

  const instrument = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
  const vocal = await app.send({ type: "track.add", kind: "vocal" });
  await waitFor(() => app.evaluate("document.querySelectorAll('.track-name').length === 2"));
  await shot(app, "window-ja");
  const cut = await toolbarOverflow(app, ".transport-bar", [1920, 1280, 960]);
  check("nothing in the transport bar is cut off in Japanese", cut.length === 0, cut.join("; "));

  // The Vocal Editor and the piano roll.
  for (const [track, name, hint] of [[vocal, "vocal", "歌詞シート"], [instrument, "piano", "クオンタイズ"]]) {
    const clip = await app.send({ type: "clip.addMidi", trackId: track.id, start: 0, length: 4 });
    await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 60, start: 0, length: 2, velocity: 100, ...(name === "vocal" ? { lyric: "あ" } : {}) }] });
    await waitFor(() => app.evaluate(`!!document.querySelector('[data-clip-id="${clip.id}"]')`));
    await app.evaluate(`document.querySelector('[data-clip-id="${clip.id}"]').dispatchEvent(new MouseEvent("dblclick", { bubbles: true }))`);
    check(`the ${name === "vocal" ? "Vocal Editor" : "piano roll"} opens in Japanese`, await waitFor(() => app.evaluate(`!!document.querySelector(".piano-roll")?.textContent.includes("${hint}")`)));
    await sleep(300);
    await shot(app, `${name}-ja`);
    const editorCut = await toolbarOverflow(app, ".piano-roll-bar", [1920, 1280]);
    check("…and nothing in its bar is cut off", editorCut.length === 0, editorCut.join("; "));
    await app.evaluate(`document.querySelector('.piano-roll [aria-label="ピアノロールを閉じる (Esc)"]').click()`);
    await sleep(200);
  }

  // A name typed with an input method: Enter first accepts the characters, and only the next
  // Enter is the text box's.
  if (!useHook) {
    await app.evaluate(`document.querySelector(".track-name").dispatchEvent(new MouseEvent("dblclick", { bubbles: true }))`);
    const typing = () => app.evaluate(`document.activeElement?.localName === "input" && document.activeElement.getAttribute("aria-label") === "トラック名"`);
    await waitFor(typing);
    await app.evaluate("document.activeElement.select()");
    await app.call("Input.imeSetComposition", { text: "うた", selectionStart: 2, selectionEnd: 2 });
    await key("Enter", "Enter", 229);
    check("Enter while choosing characters leaves the name open", await typing());
    await app.call("Input.insertText", { text: "歌" });
    await key("Enter", "Enter", 13);
    const name = (await app.send({ type: "project.state" })).state.tracks.find((t) => t.id === instrument.id)?.name;
    check("…and the next Enter keeps what was chosen", name === "歌" && !(await typing()), String(name));
  }

  const bad = await app.send({ type: "ui.setLanguage", language: "../x" });
  check("something that isn't a language code is refused", bad.ok === false, bad.error ?? "");

  app.close(); kill(); await sleep(1500);
  app = await launch();
  const given = await app.evaluate("[window.__JUCE__.initialisationData.language].flat()[0]");
  check("after a relaunch Label gives the page Japanese as it loads", given === "ja" && (await lang()) === "ja" && (await addTrack()) === "トラック", `${given} ${await addTrack()}`);

  await app.send({ type: "project.new", discardChanges: true });
  await openSettings("language");
  await chooseLanguage("en");
  check("…and back to English", (await heading()) === "Audio Settings" && (await addTrack()) === "Track");
} finally {
  await app.send({ type: "ui.setLanguage", language: "en" });
  await app.send({ type: "project.new", discardChanges: true });
  const errors = app.logs.filter((l) => /error|EXCEPTION/i.test(l));
  check("no page errors", errors.length === 0, errors.join("\n"));
  app.close();
  kill();
}
process.exitCode = failed ? 1 : 0;
