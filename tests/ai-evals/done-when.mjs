// The AI assistant's done-when check (docs/plan-ai.md step 6): "make a 4-bar loop at 90 BPM: a bass
// line, chords and a vocal singing 'la la la'" builds it in Label and one undo removes it, asked
// (1) in Label's own chat and (2) by the user's own agent through LabelMCP.
//
//   node tests/ai-evals/done-when.mjs --mock         free: the stand-in AI plays the chat, and a
//                                                    scripted agent speaks MCP (checks the checks)
//   node tests/ai-evals/done-when.mjs --real --yes-it-costs
//                                                    the chat with the provider in the assistant's
//                                                    settings (the user's key), and Claude Code
//                                                    (`claude -p`) with LabelMCP. Costs money: ask first.
//   --mock-lazy                                      the stand-in AI and the agent only talk: every song check must fail
//   --only chat|mcp                                  one of the two
//   --agent-model <name>                             the model Claude Code uses (its --model; default: its own)
//   --save <folder>                                  keep each built song there (redone after the undo)
//
// Needs the debug Label running with the DevTools port (as the e2e tests run it). Leaves the
// user's assistant settings and agents switch as it found them; ends on an empty song.
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { spawn } from "node:child_process";
import { connect, sleep } from "../e2e/cdp.mjs";
import { startMockAi, lastResults } from "../e2e/mock-ai.mjs";
import { defaultApp, windows } from "../e2e/platform.mjs";

export const request = "Make a 4-bar loop at 90 BPM: a bass line, chords and a vocal singing 'la la la'.";

const args = process.argv.slice(2);
const real = args.includes("--real");
const lazy = args.includes("--mock-lazy");
if (real && !args.includes("--yes-it-costs")) {
  console.error("A real run asks your AI provider and Claude Code, and costs money: add --yes-it-costs.");
  process.exit(2);
}
const only = args.includes("--only") ? args[args.indexOf("--only") + 1] : null;
const agentModel = args.includes("--agent-model") ? args[args.indexOf("--agent-model") + 1] : null;
const saveTo = args.includes("--save") ? path.resolve(args[args.indexOf("--save") + 1]) : null;

let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra !== "" ? "  " + extra : ""}`);
};

const app = await connect();
const state = async () => (await app.send({ type: "project.state" })).state;
const saved = (await app.send({ type: "ai.settings" })).settings;

/** Every note of a track, in song beats. */
function notesOf(s, track) {
  const spb = 60 / s.bpm;
  return track.clips.flatMap((c) => (c.notes ?? []).map((n) => ({ ...n, at: c.start / spb + n.start })));
}

/** The song the request asks for, checked on what Label holds (not on what the AI says). */
function checkSong(before, after, who) {
  const added = after.tracks.filter((t) => !before.tracks.some((b) => b.id === t.id));
  const instruments = added.filter((t) => t.kind !== "vocal" && t.kind !== "bus" && notesOf(after, t).length > 0);
  const vocal = added.find((t) => t.kind === "vocal");
  const vocalNotes = vocal ? notesOf(after, vocal) : [];
  // Chords: notes starting together, three or more, at three or more places.
  const chordTrack = instruments.find((t) => {
    const starts = new Map();
    for (const n of notesOf(after, t)) starts.set(n.at.toFixed(2), (starts.get(n.at.toFixed(2)) ?? 0) + 1);
    return [...starts.values()].filter((k) => k >= 3).length >= 3;
  });
  const bassTrack = instruments.find((t) => t !== chordTrack && notesOf(after, t).length >= 4 && notesOf(after, t).every((n) => n.pitch <= 55));
  const all = added.flatMap((t) => notesOf(after, t));
  const lyrics = vocalNotes.map((n) => (n.lyric ?? "").trim().toLowerCase());
  // "la" as written, or in kana on a Japanese track (ら / ラ: Japanese has one sound for l and r).
  const isLa = (l) => l === "la" || l === "ら" || l === "ラ";
  const range = (t) => t ? `${Math.min(...notesOf(after, t).map((n) => n.pitch))}-${Math.max(...notesOf(after, t).map((n) => n.pitch))}` : "none";

  check(`${who}: the tempo is 90`, Math.abs(after.bpm - 90) < 1e-6, `${after.bpm} BPM`);
  check(`${who}: a bass line (an instrument track, notes at G3 or lower)`, !!bassTrack, bassTrack ? `"${bassTrack.name}", ${notesOf(after, bassTrack).length} notes, ${range(bassTrack)}` : added.map((t) => `${t.name} ${range(t)}`).join("; "));
  check(`${who}: chords (an instrument track with 3+ notes together, 3+ times)`, !!chordTrack, chordTrack ? `"${chordTrack.name}", ${notesOf(after, chordTrack).length} notes` : "");
  check(`${who}: a vocal track singing "la"`, vocalNotes.length >= 3 && lyrics.filter(isLa).length >= 3 && lyrics.every((l) => isLa(l) || l === "+"),
    vocal ? `"${vocal.name}", ${vocalNotes.length} notes: ${lyrics.join(" ")}; voice: ${vocal.vocal?.voice?.name ?? vocal.vocal?.voice ?? "(none chosen yet)"}` : "no vocal track");
  check(`${who}: four bars (notes inside bars 1-4, reaching bar 4)`, all.length > 0 && all.every((n) => n.at >= -1e-6 && n.at + n.length <= 16 + 1e-6) && all.some((n) => n.at >= 12 - 1e-6),
    all.length ? `beats ${Math.min(...all.map((n) => n.at)).toFixed(2)}-${Math.max(...all.map((n) => n.at + n.length)).toFixed(2)}` : "");
  check(`${who}: it is one undo step named for the AI`, /^AI: /.test(after.undoName ?? ""), after.undoName);
}

async function undoAndKeep(before, who, file) {
  await app.send({ type: "edit.undo" });
  const undone = await state();
  check(`${who}: one undo removes it all`, undone.tracks.length === before.tracks.length && Math.abs(undone.bpm - before.bpm) < 1e-6,
    `${undone.tracks.length} tracks, ${undone.bpm} BPM`);
  if (saveTo) {
    await app.send({ type: "edit.redo" });
    fs.mkdirSync(saveTo, { recursive: true });
    const target = path.join(saveTo, file);
    fs.rmSync(target, { recursive: true, force: true });
    const r = await app.send({ type: "project.saveAs", path: target });
    console.log(r.ok ? `      saved (redone) as ${target}` : `      couldn't save: ${r.error}`);
  }
}

// The calls a model doing it right makes (the stand-in AI's script, and the scripted agent's).
const bassNotes = [33, 29, 36, 31].flatMap((p, bar) => [0, 1.5, 2, 3].map((b, i) => ({ pitch: p + (i === 2 ? 12 : 0), start: bar * 4 + b, length: i === 1 ? 0.5 : 0.9 })));
const chordNotes = [[57, 60, 64], [53, 57, 60], [48, 52, 55], [55, 59, 62]].flatMap((ch, bar) => ch.map((pitch) => ({ pitch, start: bar * 4, length: 3.75, velocity: 80 })));
const vocalNotes = [69, 67, 64, 65, 64, 60, 62, 64].map((pitch, i) => ({ pitch, start: i * 2, length: 1.75, lyric: "la" }));

// ---- 1. Label's chat --------------------------------------------------------------------------
async function viaChat() {
  const ai = real ? null : await startMockAi();
  await app.evaluate(`(() => {
    window.__ai = [];
    if (!window.__aiEventsHooked) {
      window.__aiEventsHooked = true;
      for (const name of ["ai.text", "ai.tool", "ai.confirm", "ai.done", "ai.busy", "ai.note"])
        window.__JUCE__.backend.addEventListener(name, (p) => window.__ai.push({ ...p, event: name }));
    }
    return true;
  })()`);
  try {
    if (ai) {
      await app.send({ type: "ai.setSettings", protocol: "anthropic", baseUrl: ai.url, model: "claude-opus-5-5", effort: "medium" });
      await app.send({ type: "ai.setKey", key: "done-when-mock-key" });
      ai.script((req, n) => lazy ? { text: "Done, your loop is ready." } : (() => {
        const r = lastResults(req);
        if (n === 1) return { calls: [{ name: "set_tempo", args: { bpm: 90 } },
          { name: "add_track", args: { kind: "instrument", preset: "bass", name: "Bass" } },
          { name: "add_track", args: { kind: "instrument", preset: "keys", name: "Chords" } },
          { name: "add_track", args: { kind: "vocal", name: "Vocal" } }] };
        if (n === 2) return { calls: [1, 2, 3].map((i) => ({ name: "add_midi_clip", args: { track_id: r[i].track_id, start_beat: 0, length_beats: 16 } })) };
        if (n === 3) return { calls: [{ name: "set_notes", args: { clip_id: r[0].clip_id, notes: bassNotes } },
          { name: "set_notes", args: { clip_id: r[1].clip_id, notes: chordNotes } },
          { name: "set_notes", args: { clip_id: r[2].clip_id, notes: vocalNotes } }] };
        return { text: "Made a 4-bar loop at 90 BPM: Bass, Chords (Am F C G) and a Vocal singing la la la." };
      })());
    }
    const settings = (await app.send({ type: "ai.settings" })).settings;
    console.log(`\n── Label's chat (${ai ? "stand-in AI" : `${settings.protocol} ${settings.model}`})`);
    await app.send({ type: "project.new", discardChanges: true });
    await app.send({ type: "ai.newChat" });
    await app.evaluate("(window.__ai = [], true)");
    const before = await state();
    const started = Date.now();
    const asked = await app.send({ type: "ai.ask", text: request, focus: { selection: [], editorClip: null } });
    let done = null;
    while (asked.ok && !done && Date.now() - started < 300000) {
      const ev = await app.evaluate("window.__ai");
      for (const q of ev.filter((e) => e.event === "ai.confirm")) await app.send({ type: "ai.confirm", id: q.id, yes: false });
      done = ev.find((e) => e.event === "ai.done") ?? null;
      if (!done) await sleep(250);
    }
    const ev = await app.evaluate("window.__ai");
    const tools = ev.filter((e) => e.event === "ai.tool");
    const texts = ev.filter((e) => e.event === "ai.text");
    check("chat: the request finished without an error", !!done && !done.error && !done.stopped, done?.error ?? (asked.ok ? (done ? "" : "timed out") : asked.error));
    console.log(`      ${tools.length} tool calls (${tools.filter((t) => !t.ok).length} failed), ${((Date.now() - started) / 1000).toFixed(1)} s` +
      (done?.usage ? `, ${done.usage.input + done.usage.cacheRead + done.usage.cacheWrite} in / ${done.usage.output} out tokens` : ""));
    if (texts.length) console.log(`      it said: ${texts[texts.length - 1].text.replace(/\s+/g, " ").slice(0, 400)}`);
    checkSong(before, await state(), "chat");
    await undoAndKeep(before, "chat", "Done-when (Label chat).label");
  } finally {
    await app.send({ type: "ai.stop" });
    if (ai) {
      await app.send({ type: "ai.setKey", key: "" });
      await app.send({ type: "ai.setSettings", protocol: saved.protocol, baseUrl: saved.baseUrl, model: saved.model, effort: saved.effort, fallback: saved.fallback });
      await ai.close();
    }
  }
}

// ---- 2. The user's own agent through LabelMCP -------------------------------------------------
const helper = path.join(path.dirname(defaultApp), windows ? "LabelMCP.exe" : "LabelMCP");

/** A scripted agent: speaks MCP to the helper as Claude Code would, making the right calls. */
async function scriptedAgent() {
  const child = spawn(helper, [], { stdio: ["pipe", "pipe", "pipe"] });
  let buffer = "", id = 0;
  const waiting = new Map();
  child.stdout.on("data", (d) => {
    buffer += d.toString("utf8");
    for (let nl; (nl = buffer.indexOf("\n")) >= 0; ) {
      const line = buffer.slice(0, nl);
      buffer = buffer.slice(nl + 1);
      if (line.trim()) { const m = JSON.parse(line); waiting.get(m.id)?.(m); waiting.delete(m.id); }
    }
  });
  const rpc = (method, params) => new Promise((resolve) => { const n = ++id; waiting.set(n, resolve); child.stdin.write(JSON.stringify({ jsonrpc: "2.0", id: n, method, params }) + "\n"); });
  const call = async (name, a) => JSON.parse((await rpc("tools/call", { name, arguments: a })).result?.content?.[0]?.text || "{}");
  await rpc("initialize", { protocolVersion: "2025-06-18", capabilities: {}, clientInfo: { name: "scripted-agent", version: "1" } });
  child.stdin.write(JSON.stringify({ jsonrpc: "2.0", method: "notifications/initialized", params: {} }) + "\n");
  if (lazy) {
    child.stdin.end();
    await new Promise((r) => child.on("exit", r));
    return { text: "(talked only)" };
  }
  await call("set_tempo", { bpm: 90 });
  const tracks = [];
  for (const t of [{ kind: "instrument", preset: "bass", name: "Bass" }, { kind: "instrument", preset: "keys", name: "Chords" }, { kind: "vocal", name: "Vocal" }])
    tracks.push((await call("add_track", t)).track_id);
  const clips = [];
  for (const t of tracks) clips.push((await call("add_midi_clip", { track_id: t, start_beat: 0, length_beats: 16 })).clip_id);
  await call("set_notes", { clip_id: clips[0], notes: bassNotes });
  await call("set_notes", { clip_id: clips[1], notes: chordNotes });
  await call("set_notes", { clip_id: clips[2], notes: vocalNotes });
  child.stdin.end();
  await new Promise((r) => child.on("exit", r));
  return { text: "(scripted)" };
}

/** Claude Code, headless, with LabelMCP as its only MCP server and only Label's tools allowed. */
async function claudeCode() {
  const work = fs.mkdtempSync(path.join(os.tmpdir(), "label-done-when-"));
  const config = path.join(work, "mcp.json");
  fs.writeFileSync(config, JSON.stringify({ mcpServers: { label: { command: helper, args: [] } } }));
  const child = spawn("claude", ["-p", request, "--mcp-config", config, "--strict-mcp-config", "--allowedTools", "mcp__label",
                                 "--output-format", "json", ...(agentModel ? ["--model", agentModel] : [])], { cwd: work, stdio: ["ignore", "pipe", "pipe"] });
  let out = "", err = "";
  child.stdout.on("data", (d) => (out += d));
  child.stderr.on("data", (d) => (err += d));
  const code = await new Promise((r) => child.on("exit", r));
  fs.rmSync(work, { recursive: true, force: true });
  try {
    const j = JSON.parse(out);
    return { text: j.result ?? "", cost: j.total_cost_usd, turns: j.num_turns, error: j.is_error ? (j.result || "error") : null };
  } catch {
    return { text: "", error: `claude exited ${code}: ${(err || out).slice(0, 400)}` };
  }
}

async function viaMcp() {
  if (!fs.existsSync(helper)) { check("mcp: LabelMCP is built", false, helper); return; }
  console.log(`\n── LabelMCP (${real ? "Claude Code" : "scripted agent"})`);
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "ai.setAgents", on: true });
  try {
    const before = await state();
    const started = Date.now();
    const r = real ? await claudeCode() : await scriptedAgent();
    check("mcp: the agent finished without an error", !r.error, r.error ?? "");
    console.log(`      ${((Date.now() - started) / 1000).toFixed(1)} s` + (r.turns != null ? `, ${r.turns} turns` : "") + (r.cost != null ? `, about $${r.cost.toFixed(3)}` : ""));
    if (real && r.text) console.log(`      it said: ${r.text.replace(/\s+/g, " ").slice(0, 400)}`);
    // The agent's step stays open (two quiet minutes); the undo below ends it, as the user's would.
    await sleep(1000);
    checkSong(before, await state(), "mcp");
    await undoAndKeep(before, "mcp", "Done-when (Claude Code via LabelMCP).label");
  } finally {
    await app.send({ type: "ai.setAgents", on: !!saved.agents });
  }
}

try {
  if (!only || only === "chat") await viaChat();
  if (!only || only === "mcp") await viaMcp();
} finally {
  await app.send({ type: "project.new", discardChanges: true });
  const now = (await app.send({ type: "ai.settings" })).settings;
  check("the user's assistant settings are as they were", now.protocol === saved.protocol && now.baseUrl === saved.baseUrl && now.model === saved.model && now.agents === saved.agents,
    `${now.protocol} ${now.model}, agents ${now.agents ? "on" : "off"}`);
  app.close();
}
console.log(`\n${failed ? `${failed} check(s) failed` : "all checks passed"}`);
process.exit(failed ? 1 : 0);
