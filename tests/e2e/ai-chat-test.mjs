// The assistant's chat kept per song (docs/plan-ai.md step 5, part 2), against the stand-in AI:
// a chat follows its song through Save As, another song has its own, reopening shows it again and
// the AI carries on the same conversation; another model, or a request the provider finds too
// long, starts afresh from Label's summary (a note in the panel); New chat removes it.
// The chat files live in Label's data folder (Chats), never in the song. The user's assistant
// settings are put back; the mock's key is stored under the mock's address only and removed.
// Usage: node ai-chat-test.mjs   (app running with the DevTools port; run-all.mjs does it)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";
import { startMockAi } from "./mock-ai.mjs";
import { dataFolder, windows } from "./platform.mjs";

const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const app = await connect();
const ai = await startMockAi();
const out = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "test-out");
const song = path.join(out, `Chat Song ${Date.now()}.label`);
const chats = path.join(dataFolder, "Chats");

await app.evaluate(`(() => {
  window.__ai = [];
  if (!window.__aiEventsHooked) {
    window.__aiEventsHooked = true;
    for (const name of ["ai.text", "ai.tool", "ai.confirm", "ai.done", "ai.busy", "ai.note"])
      window.__JUCE__.backend.addEventListener(name, (p) => window.__ai.push({ ...p, event: name }));
  }
  return true;
})()`);
const events = () => app.evaluate("window.__ai");
const clearEvents = () => app.evaluate("(window.__ai = [], true)");
async function ask(text) {
  await clearEvents();
  const asked = await app.send({ type: "ai.ask", text });
  for (let t = 0; asked.ok && t < 30000; t += 100) {
    const ev = await events();
    const done = ev.find((e) => e.event === "ai.done");
    if (done) return { done, ev };
    await sleep(100);
  }
  return { done: null, ev: await events(), error: asked.error };
}
const transcript = async () => (await app.send({ type: "ai.chat" })).entries ?? [];
const firstUserText = (req) => {
  const m = req?.body?.messages?.[0];
  return typeof m?.content === "string" ? m.content : "";
};
/** The chat file for a song (found by the song it names: the file name is a hash). */
function chatFileFor(bundle) {
  const want = windows ? bundle.toLowerCase() : bundle;
  for (const f of fs.existsSync(chats) ? fs.readdirSync(chats) : []) {
    try {
      const c = JSON.parse(fs.readFileSync(path.join(chats, f), "utf8"));
      if (c.song === want) return { file: path.join(chats, f), chat: c };
    } catch {}
  }
  return null;
}

const saved = (await app.send({ type: "ai.settings" })).settings;
const use = async (settings, key) => {
  const set = await app.send({ type: "ai.setSettings", effort: "", fallback: true, ...settings });
  return key !== undefined && set.ok ? app.send({ type: "ai.setKey", key }) : set;
};

try {
  fs.mkdirSync(out, { recursive: true });
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "ai.newChat" });
  const set = await use({ protocol: "anthropic", baseUrl: ai.url, model: "claude-opus-5-5", effort: "medium" }, "chat-test-key");
  check("the assistant points at the stand-in AI", set.ok && set.settings.baseUrl === ai.url, JSON.stringify(set.error ?? ""));

  // ---- A chat in an untitled song, then Save As ---------------------------------------------
  ai.script((req, n) => n === 1
    ? { calls: [{ name: "add_track", args: { kind: "instrument", preset: "bass", name: "Chat Bass" } }] }
    : { text: "Added a bass track." });
  let r = await ask("add a bass track");
  check("a request in an untitled song", r.done && !r.done.error, JSON.stringify(r.done ?? r.error));
  let t = await transcript();
  check("the chat holds the request, the answer and the change", t.length === 2 && t[0].text === "add a bass track"
    && t[1].text === "Added a bass track." && t[1].tools?.[0]?.name === "add_track" && t[1].tools[0].ok, JSON.stringify(t).slice(0, 300));

  const savedAs = await app.send({ type: "project.saveAs", path: song });
  check("Save As", savedAs.ok, savedAs.error ?? "");
  const kept = chatFileFor(song);
  check("the chat is kept for the saved song, in Label's data folder", !!kept && kept.chat.transcript.length === 2 && kept.chat.history.length >= 3,
    kept ? `${kept.chat.transcript.length} entries, ${kept.chat.history.length} messages` : "no file");
  check("nothing of the chat is written inside the song", !fs.readdirSync(song).some((f) => /chat/i.test(f)), fs.readdirSync(song).join(","));

  // ---- Another song has its own (empty) chat ------------------------------------------------
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(200);
  check("a new song starts with an empty chat", (await transcript()).length === 0);

  // ---- Reopen: the chat is back, and the same AI carries the conversation on ------------------
  const opened = await app.send({ type: "project.open", path: song, discardChanges: true });
  check("reopen the song", opened.ok, opened.error ?? "");
  t = await transcript();
  check("its chat is back", t.length === 2 && t[1].text === "Added a bass track.", `${t.length} entries`);

  ai.requests.length = 0;
  ai.script(() => ({ text: "It's called Chat Bass." }));
  r = await ask("what is the bass track called?");
  const req = ai.requests[0];
  check("the same AI gets the whole earlier conversation, as it was", r.done && !r.done.error && req?.body?.messages?.length >= 5
    && firstUserText(req).includes("add a bass track") && !firstUserText(req).includes("<earlier-chat>"),
    `${req?.body?.messages?.length} messages`);

  // ---- Another model: a fresh conversation from Label's summary --------------------------------
  await use({ protocol: "anthropic", baseUrl: ai.url, model: "claude-sonnet-5-5", effort: "medium" });
  ai.requests.length = 0;
  ai.script(() => ({ text: "Noted." }));
  r = await ask("thanks");
  const fresh = ai.requests[0];
  const note = r.ev.find((e) => e.event === "ai.note");
  check("another model starts afresh from Label's summary", r.done && !r.done.error && fresh?.body?.messages?.length === 1
    && firstUserText(fresh).startsWith("<earlier-chat>") && firstUserText(fresh).includes("add_track") && firstUserText(fresh).includes("thanks"),
    `${fresh?.body?.messages?.length} messages`);
  check("the panel is told (a note before the request)", !!note && /summary/.test(note.text), note?.text ?? "");
  t = await transcript();
  check("the note is kept in the chat, before its request", t.length === 7 && t[4].role === "note" && t[5].text === "thanks", t.map((e) => e.role).join(","));

  // ---- Too long for the model: carried on from the summary in the same request ------------------
  ai.requests.length = 0;
  ai.script((req, n) => n === 1
    ? { status: 400, body: { type: "error", error: { type: "invalid_request_error", message: "prompt is too long: 250000 tokens > 200000 maximum" } } }
    : { text: "Done from the summary." });
  r = await ask("one more thing");
  const retried = ai.requests[1];
  check("a request the provider finds too long carries on from the summary", r.done && !r.done.error && ai.requests.length === 2
    && retried?.body?.messages?.length === 1 && firstUserText(retried).includes("<earlier-chat>") && firstUserText(retried).includes("Carry on"),
    JSON.stringify(r.done));
  check("…and the user sees the answer and a note", r.ev.some((e) => e.event === "ai.note") && (await transcript()).at(-1)?.text === "Done from the summary.");

  // ---- The panel shows a reopened chat ------------------------------------------------------
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "project.open", path: song, discardChanges: true });
  await sleep(300);
  const toggle = `document.querySelector('.transport-bar button[title^="Assistant"]')`;
  const opened2 = await app.evaluate(`(() => { const b = ${toggle}; if (b && b.getAttribute("aria-pressed") !== "true") { b.click(); return "opened"; } return b ? "was open" : "no button"; })()`);
  const shown = opened2 !== "no button";
  await sleep(300);
  const panel = await app.evaluate(`({
    users: [...document.querySelectorAll(".assistant-user")].map((e) => e.textContent),
    notes: document.querySelectorAll(".assistant-note").length,
  })`);
  check("the panel shows the reopened chat, notes included", shown && panel.users?.[0] === "add a bass track" && panel.users.length === 4 && panel.notes === 2,
    JSON.stringify(panel));
  if (opened2 === "opened") await app.evaluate(`(${toggle}.click(), true)`);

  // ---- New chat removes it ----------------------------------------------------------------
  const cleared = await app.send({ type: "ai.newChat" });
  check("New chat empties the chat and removes its file", cleared.ok && (await transcript()).length === 0 && !chatFileFor(song));
} finally {
  await app.send({ type: "ai.stop" });
  await app.send({ type: "ai.newChat" });
  await use({ protocol: "anthropic", baseUrl: ai.url, model: "x" }, "");
  await app.send({ type: "ai.setSettings", protocol: saved.protocol, baseUrl: saved.baseUrl, model: saved.model, effort: saved.effort, fallback: saved.fallback });
  const back = (await app.send({ type: "ai.settings" })).settings;
  check("the user's assistant settings are as they were", back.protocol === saved.protocol && back.baseUrl === saved.baseUrl && back.model === saved.model && back.hasKey === saved.hasKey);
  await app.send({ type: "project.new", discardChanges: true });
  const leftover = chatFileFor(song);
  if (leftover) fs.rmSync(leftover.file, { force: true });
  fs.rmSync(song, { recursive: true, force: true });
  await ai.close();
  app.close();
}
