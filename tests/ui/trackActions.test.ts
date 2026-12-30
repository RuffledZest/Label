// What can be done to a whole track (ui/src/arrange/trackActions.ts), for its colour-bar menu and
// the command finder: which actions each kind of track gets, when they're greyed out, what each
// sends the engine and what the user is told. The engine is a stand-in for the WebView bridge
// that answers each command as the test says. Run: node --test tests/ui
import "./hooks/ts-resolve.ts"; // trackActions.ts imports "../bridge/client" without an extension
import { test } from "node:test";
import assert from "node:assert/strict";
import type { TrackState } from "../../ui/src/bridge/protocol.ts";

type Command = { type: string; id?: string };
type Listener = (payload: unknown) => void;

/** Commands the window sent, and how the stand-in answers the next one of each type. */
const sent: Command[] = [];
const answers = new Map<string, unknown>();
const listeners = new Map<string, Listener[]>();

(globalThis as { window?: unknown }).window = {
  __JUCE__: {
    initialisationData: { __juce__functions: ["label_invoke"] },
    backend: {
      addEventListener(eventId: string, fn: Listener): [string, number] {
        const list = listeners.get(eventId) ?? [];
        list.push(fn);
        listeners.set(eventId, list);
        return [eventId, list.length - 1];
      },
      removeEventListener() {},
      emitEvent(eventId: string, payload: unknown) {
        if (eventId !== "__juce__invoke") return;
        const { params, resultId } = payload as { params: [Command]; resultId: number };
        sent.push(params[0]);
        const result = answers.get(params[0].type) ?? { ok: true };
        queueMicrotask(() => listeners.get("__juce__complete")?.forEach((fn) => fn({ promiseId: resultId, result })));
      },
    },
  },
};

const { send } = await import("../../ui/src/bridge/client.ts");
const { trackActions } = await import("../../ui/src/arrange/trackActions.ts");
const { deleteAsked, askToDelete } = await import("../../ui/src/arrange/deleteTrack.ts");
const { harmonyAsked, askForHarmony } = await import("../../ui/src/vocal/harmony.ts");

// The client holds every command until "ui.ready" is answered, as the window does at start.
await send({ type: "ui.ready" } as never);

/** Lets the stand-in's answers and the actions' follow-ups run. */
const settle = () => new Promise((resolve) => setImmediate(resolve));

const clip = { id: "c1" } as unknown as TrackState["clips"][number];
const track = (kind: TrackState["kind"], more: Partial<TrackState> = {}): TrackState =>
  ({ id: "t1", kind, name: "Lead", colour: "#fff", mute: false, solo: false, volumeDb: 0, pan: 0, plugins: [], sends: [], clips: [clip], ...more }) as TrackState;

/** Runs one action as a click would, and gives what it sent and what the user was told. */
async function run(t: TrackState, id: string, answer?: unknown) {
  sent.length = 0;
  answers.clear();
  if (answer) answers.set(`track.${id}`, answer);
  const notices: string[] = [];
  const chosen: string[] = [];
  const action = trackActions(t, (m) => notices.push(m), (c) => chosen.push(c)).find((a) => a.id === id);
  assert.ok(action, `no ${id} action`);
  action.onSelect();
  await settle();
  return { sent: [...sent], notices, chosen };
}

const ids = (t: TrackState) => trackActions(t, () => {}).map((a) => a.id);
const disabled = (t: TrackState) => trackActions(t, () => {}).filter((a) => a.disabled).map((a) => a.id);

test("audio and instrument tracks: duplicate, bounce, freeze, delete", () => {
  for (const kind of ["audio", "instrument"] as const)
    assert.deepEqual(ids(track(kind)), ["duplicate", "bounce", "freeze", "delete"], kind);
});

test("vocal tracks also add a harmony and a voice, after duplicate", () => {
  assert.deepEqual(ids(track("vocal")), ["duplicate", "harmony", "voice", "voiceZip", "bounce", "freeze", "delete"]);
});

test("a frozen track offers unfreeze in freeze's place", () => {
  assert.deepEqual(ids(track("audio", { frozen: true })), ["duplicate", "bounce", "unfreeze", "delete"]);
});

test("a track with a plugin of the user's own can rest, and a resting one play live", async () => {
  const plugins = [{ id: "p1", external: true }] as unknown as TrackState["plugins"];
  assert.deepEqual(ids(track("instrument", { plugins })), ["duplicate", "bounce", "freeze", "rest", "delete"]);
  assert.deepEqual(ids(track("instrument", { plugins, resting: true })), ["duplicate", "bounce", "freeze", "wake", "delete"]);
  const now = await run(track("audio", { plugins }), "rest", { ok: true, playing: false });
  assert.deepEqual(now.sent, [{ type: "track.rest", id: "t1" }]);
  assert.match(now.notices[0], /about to rest/);
  assert.match((await run(track("audio", { plugins }), "rest", { ok: true, playing: true })).notices[0], /once you stop/);
  assert.deepEqual((await run(track("audio", { plugins }), "rest", { ok: false, error: "Save the song first" })).notices, ["Save the song first"]);
  assert.deepEqual((await run(track("audio", { plugins, resting: true }), "wake")).sent, [{ type: "track.wake", id: "t1" }]);
});

test("folders and buses can only be deleted, a folder with its tracks", () => {
  const folder = trackActions(track("folder", { clips: [] }), () => {});
  const bus = trackActions(track("bus", { clips: [] }), () => {});
  assert.deepEqual(folder.map((a) => [a.id, a.label]), [["delete", "Delete Folder and Its Tracks"]]);
  assert.deepEqual(bus.map((a) => [a.id, a.label]), [["delete", "Delete Track"]]);
});

test("each action has a label the user reads", () => {
  for (const a of trackActions(track("vocal"), () => {})) assert.ok(a.label.trim() && a.label !== a.id, a.id);
  assert.equal(trackActions(track("vocal"), () => {}).find((a) => a.id === "harmony")?.label, "Add Harmony…");
});

test("with clips, nothing is greyed out", () => {
  assert.deepEqual(disabled(track("vocal")), []);
  assert.deepEqual(disabled(track("audio", { frozen: true })), []);
});

test("with no clips, harmony, bounce and freeze are greyed out; duplicate and delete aren't", () => {
  assert.deepEqual(disabled(track("vocal", { clips: [] })), ["harmony", "bounce", "freeze"]);
});

test("while a freeze renders, freeze is greyed out", () => {
  assert.deepEqual(disabled(track("audio", { freezing: true })), ["freeze"]);
});

test("unfreeze stays open on a frozen track with no clips", () => {
  assert.ok(!disabled(track("audio", { frozen: true, clips: [] })).includes("unfreeze"));
});

test("duplicate sends track.duplicate and chooses the new track", async () => {
  const r = await run(track("audio"), "duplicate", { ok: true, id: "t2" });
  assert.deepEqual(r.sent, [{ type: "track.duplicate", id: "t1" }]);
  assert.deepEqual(r.chosen, ["t2"]);
  assert.deepEqual(r.notices, []);
});

test("a refused duplicate tells the user why and chooses nothing", async () => {
  const r = await run(track("audio"), "duplicate", { ok: false, error: "No room" });
  assert.deepEqual(r.chosen, []);
  assert.deepEqual(r.notices, ["No room"]);
});

test("delete sends track.delete for an empty track, quietly when it works", async () => {
  const r = await run(track("audio", { clips: [] }), "delete");
  assert.deepEqual(r.sent, [{ type: "track.delete", id: "t1" }]);
  assert.deepEqual(r.notices, []);
  assert.deepEqual((await run(track("audio", { clips: [] }), "delete", { ok: false, error: "Busy" })).notices, ["Busy"]);
});

test("a track with clips, a folder and a bus are asked about first", async () => {
  for (const t of [track("vocal"), track("folder", { clips: [] }), track("bus", { clips: [] })]) {
    assert.deepEqual((await run(t, "delete")).sent, [], t.kind);
    assert.equal(deleteAsked.current(), "t1", t.kind);
    askToDelete(null);
  }
});

test("bounce says it's bouncing, then where the sound went", async () => {
  const r = await run(track("instrument"), "bounce");
  assert.deepEqual(r.sent, [{ type: "track.bounce", id: "t1" }]);
  assert.deepEqual(r.notices, ["Bouncing Lead…", "Lead bounced to a new track (the original is muted)."]);
  assert.deepEqual((await run(track("instrument"), "bounce", { ok: false, error: "Too long" })).notices, ["Bouncing Lead…", "Too long"]);
});

test("freeze says it's freezing, then that the track is frozen", async () => {
  const r = await run(track("audio"), "freeze");
  assert.deepEqual(r.sent, [{ type: "track.freeze", id: "t1" }]);
  assert.equal(r.notices[0], "Freezing Lead…");
  assert.match(r.notices[1], /^Lead is frozen/);
  assert.deepEqual((await run(track("audio"), "freeze", { ok: false, error: "No disk" })).notices, ["Freezing Lead…", "No disk"]);
});

test("unfreeze sends track.unfreeze and says the track plays live", async () => {
  const r = await run(track("audio", { frozen: true }), "unfreeze");
  assert.deepEqual(r.sent, [{ type: "track.unfreeze", id: "t1" }]);
  assert.deepEqual(r.notices, ["Lead plays live again."]);
});

test("add harmony asks for the dialog for this track and sends nothing yet", async () => {
  const r = await run(track("vocal"), "harmony");
  assert.deepEqual(r.sent, []);
  assert.equal(harmonyAsked.current(), "t1");
  askForHarmony(null);
});

test("building the list sends nothing", async () => {
  sent.length = 0;
  trackActions(track("vocal"), () => {});
  await settle();
  assert.deepEqual(sent, []);
});
