// The assistant's loop against a stand-in AI (mock-ai.mjs; docs/plan-ai.md step 3): Label sends
// the request (key, version, tools, history with thinking blocks unchanged), runs the AI's tool
// calls (a bass line on a new track), sends the results back, streams the answer to the page,
// and the whole request is one undo step. Also: asking before deleting the user's own track,
// Stop, a refused key, and an OpenAI-compatible provider.
// The user's own assistant settings are put back at the end; the mock's key is stored under the
// mock's own address (never the user's real provider) and removed.
// Usage: node ai-assistant-test.mjs   (app running with the DevTools port; run-all.mjs does it)
import { connect, sleep } from "./cdp.mjs";
import { startMockAi, lastResults } from "./mock-ai.mjs";

const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const app = await connect();
const ai = await startMockAi();
const state = async () => (await app.send({ type: "project.state" })).state;

// The page hears the assistant's events; keep them for the checks. Hooked once per page: the
// suites share one Label, and a second set of listeners would count every event twice.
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
async function waitForDone(ms = 30000) {
  for (let t = 0; t < ms; t += 100) {
    const done = (await events()).find((e) => e.event === "ai.done");
    if (done) return done;
    await sleep(100);
  }
  return null;
}

const saved = (await app.send({ type: "ai.settings" })).settings;
const use = async (settings, key) => {
  const set = await app.send({ type: "ai.setSettings", effort: "", fallback: true, ...settings });
  return key !== undefined && set.ok ? app.send({ type: "ai.setKey", key }) : set;
};

try {
  await app.send({ type: "project.new", discardChanges: true });
  const before = await state();

  // ---- Anthropic: a bass line in four rounds of tools ------------------------------------------
  const set = await use({ protocol: "anthropic", baseUrl: ai.url, model: "claude-opus-5-5", effort: "medium" }, "test-key-123");
  check("the assistant's settings point at the stand-in AI", set.ok && set.settings.baseUrl === ai.url && set.settings.hasKey, JSON.stringify(set.error ?? ""));

  ai.script((req, n) => {
    const results = lastResults(req);
    if (n === 1) return { text: "Let me look at the song. ", calls: [{ name: "get_song" }] };
    if (n === 2) return { calls: [{ name: "set_tempo", args: { bpm: 100 } }, { name: "add_track", args: { kind: "instrument", preset: "bass", name: "AI Bass" } }] };
    if (n === 3) return { calls: [{ name: "add_midi_clip", args: { track_id: results[1].track_id, start_beat: 0, length_beats: 8 } }] };
    if (n === 4) return { calls: [{ name: "set_notes", args: { clip_id: results[0].clip_id, notes: [
      { pitch: 36, start: 0, length: 2 }, { pitch: 43, start: 2, length: 2 }, { pitch: 41, start: 4, length: 2 }, { pitch: 38, start: 6, length: 2 }] } }] };
    return { text: "Added a bass line on a new track, AI Bass, at 100 BPM." };
  });

  await clearEvents();
  const asked = await app.send({ type: "ai.ask", text: "make a bass line" });
  check("Label takes the request", asked.ok, asked.error ?? "");
  const done = await waitForDone();
  const ev = await events();
  check("the assistant finishes", !!done && !done.error && !done.stopped, JSON.stringify(done));

  const tools = ev.filter((e) => e.event === "ai.tool");
  check("each tool the AI used reaches the page, and worked", tools.map((t) => t.name).join(",") === "get_song,set_tempo,add_track,add_midi_clip,set_notes" && tools.every((t) => t.ok),
    tools.map((t) => `${t.name}:${t.ok}${t.error ? " " + t.error : ""}`).join(", "));
  const texts = ev.filter((e) => e.event === "ai.text").map((e) => e.text);
  check("the answer streams to the page", texts.some((t) => t.startsWith("Added a")) && texts[texts.length - 1] === "Added a bass line on a new track, AI Bass, at 100 BPM.",
    JSON.stringify(texts.slice(-2)));
  check("busy, then not", ev.filter((e) => e.event === "ai.busy").map((e) => e.busy).join(",") === "true,false" || ev.some((e) => e.event === "ai.busy" && !e.busy));

  // What Label sent.
  const first = ai.requests[0];
  check("Label sends the key, the API version and its tools", first.headers["x-api-key"] === "test-key-123" && first.headers["anthropic-version"] === "2026-10-21"
    && first.body.tools.some((t) => t.name === "set_notes") && first.body.model === "claude-opus-5-5" && first.body.stream === true,
    `${first.headers["anthropic-version"]} ${first.body.model}`);
  const second = ai.requests[1].body.messages;
  check("the AI's own blocks go back unchanged (thinking signature), then the tool results",
    second[1].role === "assistant" && second[1].content[0].type === "thinking" && second[1].content[0].signature === "sig-1"
      && second[2].content[0].type === "tool_result" && JSON.parse(second[2].content[0].content).ok === true,
    JSON.stringify(second[1].content[0]));
  const instructions = first.body.system?.[0];
  check("the system prompt tells the AI about beats and Label's tools", /beats/.test(instructions?.text) && /get_song/.test(instructions?.text));
  check("…as a cache point every chat shares", instructions?.cache_control?.type === "ephemeral");

  // What happened to the song: one undo step for all of it.
  let s = await state();
  const bass = s.tracks.find((t) => t.name === "AI Bass");
  check("the song has the bass line", Math.abs(s.bpm - 100) < 1e-6 && bass?.clips[0]?.notes.length === 4, `${s.bpm} BPM, ${bass?.clips[0]?.notes.length} notes`);
  check("the request is one undo step", s.undoName === "AI: make a bass line", s.undoName);
  await app.send({ type: "edit.undo" });
  s = await state();
  check("one undo takes it all back", s.tracks.length === before.tracks.length && Math.abs(s.bpm - before.bpm) < 1e-6);

  // ---- Asking before deleting the user's own track ------------------------------------------------
  const mine = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
  ai.requests.length = 0;
  ai.script((req, n) => n === 1 ? { calls: [{ name: "delete_track", args: { track_id: mine.id } }] } : { text: "OK, I left it." });
  await clearEvents();
  await app.send({ type: "ai.ask", text: "tidy up" });
  let question = null;
  for (let t = 0; t < 10000 && !question; t += 100) { question = (await events()).find((e) => e.event === "ai.confirm"); if (!question) await sleep(100); }
  check("the assistant asks before deleting the user's track", !!question && /Keys/.test(question.question), question?.question ?? "no question");
  if (question) await app.send({ type: "ai.confirm", id: question.id, yes: false });
  const tidy = await waitForDone();
  s = await state();
  check("a no keeps the track, and the AI hears why", !!tidy && s.tracks.some((t) => t.id === mine.id)
    && lastResults(ai.requests[1])[0]?.ok === false && /didn't agree/.test(lastResults(ai.requests[1])[0]?.error ?? ""), JSON.stringify(lastResults(ai.requests[1] ?? {})));

  // ---- Stop -----------------------------------------------------------------------------------------
  ai.script(() => ({ stall: true }));
  await clearEvents();
  await app.send({ type: "ai.ask", text: "think forever" });
  await sleep(800);
  const stopAt = Date.now();
  await app.send({ type: "ai.stop" });
  const stopped = await waitForDone(10000);
  check("Stop ends a request that is still waiting for the AI", stopped?.stopped === true && Date.now() - stopAt < 5000, `${Date.now() - stopAt} ms ${JSON.stringify(stopped)}`);

  // ---- A tool that renders the song -------------------------------------------------------------
  // Its result comes when the render is over, and Stop doesn't wait for it.
  await app.send({ type: "ai.newChat" });
  const part = await app.send({ type: "track.add", kind: "instrument", preset: "bass" });
  const bar = await app.send({ type: "clip.addMidi", trackId: part.id, start: 0, length: 2 });
  await app.send({ type: "clip.setNotes", id: bar.id, notes: [{ pitch: 40, start: 0, length: 3, velocity: 100 }] });
  let measured = null;
  ai.script((req) => { const got = lastResults(req); if (got.length) { measured = got[0]; return { text: "Measured." }; } return { text: "", calls: [{ name: "measure_sound", args: {} }] }; });
  await clearEvents();
  await app.send({ type: "ai.ask", text: "how loud is it?" });
  const heard = await waitForDone();
  check("the assistant waits for a measurement and gets its figures", !!heard && !heard.error && measured?.ok && typeof measured.mix?.lufs === "number", JSON.stringify([heard, measured]));

  const longNote = await app.send({ type: "clip.addMidi", trackId: part.id, start: 2, length: 3000 });
  await app.send({ type: "clip.setNotes", id: longNote.id, notes: [{ pitch: 40, start: 0, length: 5900, velocity: 100 }] });
  await clearEvents();
  await app.send({ type: "ai.ask", text: "and now?" });
  await sleep(1500);
  const halfway = Date.now();
  await app.send({ type: "ai.stop" });
  const cut = await waitForDone(10000);
  check("Stop ends a measurement halfway", cut?.stopped === true && Date.now() - halfway < 5000, `${Date.now() - halfway} ms ${JSON.stringify(cut)}`);
  let free = null;
  for (let i = 0; i < 50 && !free?.ok; i++) { free = await app.send({ type: "project.measure", what: "mix", from: 0, to: 2 }); if (!free.ok) await sleep(200); }
  check("…and the song can be rendered again at once", free?.ok, free?.error ?? "");

  // ---- A refused key --------------------------------------------------------------------------------
  ai.script(() => ({ status: 401, body: { type: "error", error: { type: "authentication_error", message: "invalid x-api-key" } } }));
  await clearEvents();
  await app.send({ type: "ai.ask", text: "hello" });
  const refused = await waitForDone();
  check("a refused key comes back in words", /refused the key/.test(refused?.error ?? ""), refused?.error ?? "");

  // ---- OpenAI-compatible -------------------------------------------------------------------------------
  await use({ protocol: "openai", baseUrl: ai.url + "/v1", model: "mock-model" }, "");
  ai.requests.length = 0;
  ai.script((req, n) => n === 1 ? { text: "Setting the tempo.", calls: [{ name: "set_tempo", args: { bpm: 84 } }] } : { text: "Tempo is 84." });
  await clearEvents();
  await app.send({ type: "ai.ask", text: "84 bpm" });
  const openai = await waitForDone();
  s = await state();
  check("an OpenAI-compatible provider works too (no key: a local model)", !openai?.error && Math.abs(s.bpm - 84) < 1e-6
    && ai.requests[0].url === "/v1/chat/completions" && !ai.requests[0].headers.authorization && lastResults(ai.requests[1])[0]?.ok === true,
    `${s.bpm} BPM ${openai?.error ?? ""}`);
} finally {
  // The user's own settings back, the mock's key gone.
  await app.send({ type: "ai.stop" });
  await use({ protocol: "anthropic", baseUrl: ai.url, model: "x" }, "");
  await app.send({ type: "ai.setSettings", protocol: saved.protocol, baseUrl: saved.baseUrl, model: saved.model, effort: saved.effort, fallback: saved.fallback });
  const back = (await app.send({ type: "ai.settings" })).settings;
  check("the user's assistant settings are as they were", back.protocol === saved.protocol && back.baseUrl === saved.baseUrl && back.model === saved.model && back.hasKey === saved.hasKey);
  await app.send({ type: "project.new", discardChanges: true });
  await ai.close();
  app.close();
}
