// LabelMCP, as the user's own agent uses it (docs/plan-ai.md step 4): the helper is started the
// way Claude Code starts an MCP server (stdin/stdout, JSON-RPC, one message per line). It lists
// Label's tools even when agents aren't allowed; its calls are refused (with how to allow them)
// until the user turns agents on; then they change the song, as one undo step named for the
// agent, pauses between calls included, split where the user edits in between; deleting the user's own track is refused; turning agents off closes the door again.
// An agent that is killed doesn't keep the next one out, and agents choose among the user's voices.
// The user's own "agents" setting is put back at the end.
// Usage: node mcp-test.mjs   (app running with the DevTools port; run-all.mjs does it)
import fs from "node:fs";
import path from "node:path";
import { spawn } from "node:child_process";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";
import { defaultApp, windows } from "./platform.mjs";

const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const helper = path.join(path.dirname(defaultApp), windows ? "LabelMCP.exe" : "LabelMCP");
if (!fs.existsSync(helper)) {
  console.log(`SKIP  ${helper} isn't built`);
  process.exit(0);
}

const app = await connect();
const state = async () => (await app.send({ type: "project.state" })).state;
const before = (await app.send({ type: "ai.settings" })).settings;

/** The helper, spoken to as an MCP client does. */
function startHelper() {
  const child = spawn(helper, [], { stdio: ["pipe", "pipe", "pipe"] });
  let buffer = "";
  const waiting = new Map();
  let id = 0;
  child.stdout.on("data", (d) => {
    buffer += d.toString("utf8");
    for (let nl; (nl = buffer.indexOf("\n")) >= 0; ) {
      const line = buffer.slice(0, nl);
      buffer = buffer.slice(nl + 1);
      if (!line.trim()) continue;
      const message = JSON.parse(line);
      waiting.get(message.id)?.(message);
      waiting.delete(message.id);
    }
  });
  const request = (method, params) => new Promise((resolve, reject) => {
    const n = ++id;
    waiting.set(n, resolve);
    child.stdin.write(JSON.stringify({ jsonrpc: "2.0", id: n, method, params }) + "\n");
    setTimeout(() => waiting.has(n) && reject(new Error(`${method}: no answer`)), 30000);
  });
  const notify = (method, params) => child.stdin.write(JSON.stringify({ jsonrpc: "2.0", method, params }) + "\n");
  const call = async (name, args = {}) => (await request("tools/call", { name, arguments: args })).result;
  return { request, notify, call, kill: () => { child.kill("SIGKILL"); return new Promise((r) => child.on("exit", r)); },
    close: () => { child.stdin.end(); return new Promise((r) => child.on("exit", r)); } };
}
const textOf = (result) => result?.content?.[0]?.text ?? "";

try {
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "ai.setAgents", on: false });

  let mcp = startHelper();
  const init = await mcp.request("initialize", { protocolVersion: "2025-06-18", capabilities: {}, clientInfo: { name: "test-agent", version: "1" } });
  check("the helper answers MCP's initialize", init.result?.serverInfo?.name === "label" && init.result?.capabilities?.tools && init.result?.protocolVersion === "2025-06-18",
    JSON.stringify(init.result?.serverInfo));
  check("and tells the agent how to use the tools", /beats/.test(init.result?.instructions ?? ""));
  mcp.notify("notifications/initialized", {});

  const listed = await mcp.request("tools/list", {});
  const names = (listed.result?.tools ?? []).map((t) => t.name);
  check("the tools are listed even with agents not allowed", names.includes("set_notes") && names.length >= 20 && listed.result.tools.every((t) => t.inputSchema?.type === "object"),
    `${names.length} tools`);

  const closed = await mcp.call("set_tempo", { bpm: 101 });
  check("a call is refused until the user allows agents, saying how", closed?.isError && /Let AI agents/.test(textOf(closed)), textOf(closed));
  check("and the song is untouched", Math.abs((await state()).bpm - 120) < 1e-6);

  // The user's own track, made before the agent starts.
  const mine = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });

  // The user allows agents.
  const allowed = await app.send({ type: "ai.setAgents", on: true });
  check("the settings say agents may come in, and where the helper is", allowed.ok && allowed.settings.agents && /LabelMCP/.test(allowed.settings.agentHelper),
    allowed.settings?.agentHelper);

  const r1 = await mcp.call("set_tempo", { bpm: 101 });
  const r2 = await mcp.call("add_track", { kind: "instrument", preset: "lead", name: "Agent Lead" });
  const track = JSON.parse(textOf(r2) || "{}").track_id;
  const r3 = await mcp.call("add_midi_clip", { track_id: track, start_beat: 0, length_beats: 4 });
  const clip = JSON.parse(textOf(r3) || "{}").clip_id;
  const r4 = await mcp.call("set_notes", { clip_id: clip, notes: [{ pitch: 72, start: 0, length: 1 }, { pitch: 74, start: 1, length: 1 }] });
  check("the agent's calls work", [r1, r2, r3, r4].every((r) => r && !r.isError), [r1, r2, r3, r4].map(textOf).join(" | "));
  let s = await state();
  const lead = s.tracks.find((t) => t.name === "Agent Lead");
  check("and change the song", Math.abs(s.bpm - 101) < 1e-6 && lead?.clips[0]?.notes.length === 2);

  const bad = await mcp.call("set_tempo", { bpm: "fast" });
  check("a bad call comes back as an error the agent can read", bad?.isError && /bpm/.test(textOf(bad)), textOf(bad));

  // Deleting the user's own track: not for outside agents.
  const del = await mcp.call("delete_track", { track_id: mine.id });
  s = await state();
  check("deleting the user's own track is refused, and the track stays", del?.isError && /outside agents/.test(textOf(del)) && s.tracks.some((t) => t.id === mine.id), textOf(del));

  // A slow agent: real ones think for tens of seconds between calls (Claude Code on the done-when
  // request: ~30 s). A pause doesn't end its step; only two quiet minutes or the user do.
  await sleep(10000);
  const r5 = await mcp.call("set_tempo", { bpm: 103 });
  s = await state();
  check("the agent's calls, a pause included, are one undo step named for it", !r5?.isError && s.undoName === "AI: test-agent", s.undoName);
  await app.send({ type: "edit.undo" });
  s = await state();
  check("one undo takes them all back, and leaves the user's own track", !s.tracks.some((t) => t.name === "Agent Lead") && Math.abs(s.bpm - 120) < 1e-6
    && s.tracks.some((t) => t.id === mine.id), `${s.bpm} BPM, ${s.tracks.map((t) => t.name).join(", ")}`);

  // The user edits while the agent works: the edit is its own step, the agent's calls before and
  // after it are separate steps, and nothing of the user's joins the agent's.
  await mcp.call("set_tempo", { bpm: 104 });
  await app.send({ type: "track.rename", id: mine.id, name: "My Keys" });
  const r6 = await mcp.call("add_track", { kind: "instrument", preset: "pad", name: "Agent Pad" });
  check("the agent carries on after the user's edit", r6 && !r6.isError, textOf(r6));
  s = await state();
  check("its calls after the edit are a new step named for it", s.undoName === "AI: test-agent", s.undoName);
  await app.send({ type: "edit.undo" });
  s = await state();
  check("undo takes back only the agent's calls after the edit", !s.tracks.some((t) => t.name === "Agent Pad") && s.tracks.some((t) => t.name === "My Keys")
    && Math.abs(s.bpm - 104) < 1e-6, `${s.bpm} BPM, ${s.tracks.map((t) => t.name).join(", ")}`);
  await app.send({ type: "edit.undo" });
  s = await state();
  check("the next undo takes back the user's own edit, and only that", s.tracks.some((t) => t.id === mine.id && t.name !== "My Keys") && Math.abs(s.bpm - 104) < 1e-6,
    `${s.bpm} BPM, ${s.tracks.map((t) => t.name).join(", ")}`);
  await app.send({ type: "edit.undo" });
  s = await state();
  check("and the next one the agent's calls before it", Math.abs(s.bpm - 120) < 1e-6, `${s.bpm} BPM`);

  // An agent that is killed in the middle of a turn doesn't keep the next one out.
  const doomed = startHelper();
  await mcp.close();
  await doomed.request("initialize", { protocolVersion: "2025-06-18", capabilities: {}, clientInfo: { name: "doomed-agent", version: "1" } });
  const d1 = await doomed.call("set_tempo", { bpm: 105 });
  await doomed.kill();
  mcp = startHelper();
  await mcp.request("initialize", { protocolVersion: "2025-06-18", capabilities: {}, clientInfo: { name: "test-agent", version: "1" } });
  const next = await mcp.call("set_tempo", { bpm: 106 });
  check("an agent gets in at once after one that was killed", !d1?.isError && next && !next.isError, `${textOf(d1)} | ${textOf(next)}`);
  await app.send({ type: "edit.undo" });
  check("and what each did is its own step", Math.abs((await state()).bpm - 105) < 1e-6, `${(await state()).bpm} BPM`);

  // Voices: only by name, only the user's.
  const sung = JSON.parse(textOf(await mcp.call("add_track", { kind: "vocal", name: "Agent Vocal" })) || "{}").track_id;
  const nobody = await mcp.call("set_voice", { track_id: sung, voice: "No Such Voice" });
  check("a voice the user doesn't have is refused", nobody?.isError, textOf(nobody));
  // The test voice under a name of its own: the other suites' copies share theirs.
  const work = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
  const folder = path.join(work, "mcp", "Agent Voice");
  fs.cpSync(path.join(work, "voice", "Label Test Voice"), folder, { recursive: true });
  fs.writeFileSync(path.join(folder, "character.txt"), "name=Agent Voice\n");
  const other = await app.send({ type: "track.add", kind: "vocal" });
  await app.send({ type: "vocal.setVoice", trackId: other.id, path: folder });
  const listedVoices = textOf(await mcp.call("list_voices"));
  const testVoice = JSON.parse(listedVoices || "{}").voices?.find((v) => v.name === "Agent Voice");
  check("the user's voices are listed by name, without their folders", !!testVoice && !/[\\/]/.test(listedVoices), listedVoices.slice(0, 200));
  const chose = await mcp.call("set_voice", { track_id: sung, voice: testVoice?.name, kind: testVoice?.kind });
  const singer = (await state()).tracks.find((t) => t.id === sung);
  check("an agent chooses a track's voice", !chose?.isError && singer?.vocal?.voice?.name === "Agent Voice", `${textOf(chose)} ${singer?.vocal?.voice?.name}`);
  const atEnd = (await state()).bpm;

  // The user turns agents off: the door closes.
  await app.send({ type: "ai.setAgents", on: false });
  await sleep(300);
  const again = await mcp.call("set_tempo", { bpm: 99 });
  check("turning agents off closes the door again", again?.isError && Math.abs((await state()).bpm - atEnd) < 1e-6, textOf(again));

  await mcp.close();
  check("the helper ends when its agent closes it", true);
} finally {
  await app.send({ type: "ai.setAgents", on: !!before.agents });
  check("the user's agents setting is as it was", (await app.send({ type: "ai.settings" })).settings.agents === !!before.agents);
  await app.send({ type: "project.new", discardChanges: true });
  app.close();
}
