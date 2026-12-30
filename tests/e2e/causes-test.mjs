// "What's Causing This?…": Edit menu and ruler menu, on a song whose culprits are known. The unit tests
// (CausesTests) check the figures on made sounds; here the real tracks, faders and window.
// Usage: node causes-test.mjs   (expects the app already running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 30000) => {
  for (let t = 0; t < ms; t += 100) {
    if (await fn()) return true;
    await sleep(100);
  }
  return false;
};
const press = (selector, text) => app.evaluate(`(() => { const b = [...document.querySelectorAll(${JSON.stringify(selector)})].find((b) => b.textContent.trim() === ${JSON.stringify(text)}); b?.click(); return !!b; })()`);
/** The Edit menu opens on a real press, not a scripted click. */
const chooseFromEdit = async (label) => {
  const at = JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll(".menu-button")].find((b) => b.textContent === "Edit").getBoundingClientRect())`));
  for (const type of ["mousePressed", "mouseReleased"]) await app.call("Input.dispatchMouseEvent", { type, x: at.left + 10, y: at.top + 10, button: "left", clickCount: 1 });
  await sleep(250);
  return press("[role^=menuitem]", label);
};
const text = (selector) => app.evaluate(`document.querySelector(${JSON.stringify(selector)})?.textContent ?? ""`);
const rows = () => app.evaluate(`JSON.stringify([...document.querySelectorAll(".causes-tracks li")].map((r) => [r.querySelector(".causes-name").textContent, r.querySelector(".causes-db").textContent]))`).then(JSON.parse);

const addPart = async (preset, name, pitch, volumeDb, start = 0) => {
  const track = await app.send({ type: "track.add", kind: "instrument", preset });
  await app.send({ type: "track.rename", id: track.id, name });
  const clip = await app.send({ type: "clip.addMidi", trackId: track.id, start, length: 4 });
  await app.send({ type: "clip.setNotes", id: clip.id, notes: [0, 2, 4, 6].map((at) => ({ pitch, start: at, length: 1.5, velocity: 100 })) });
  await app.send({ type: "track.setVolume", id: track.id, db: volumeDb });
  return track.id;
};

try {
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "tempo.set", bpm: 120 });
  const kick = await addPart("drums", "Kick", 36, 0);
  const koto = await addPart("koto", "Koto", 84, -6);
  await addPart("drums", "Later", 36, 6, 8); // louder, but only after the range
  await app.send({ type: "transport.setRange", start: 0, end: 4 });
  await sleep(300);
  const undoBefore = (await state()).undoName;

  const direct = await app.send({ type: "project.measure", what: "causes", from: 0, to: 4 });
  const boom = direct.causes?.find((f) => f.id === "boom"), harsh = direct.causes?.find((f) => f.id === "harsh");
  check("the kick makes the lows, the koto the highs", boom?.tracks[0].trackId === kick && boom.tracks[0].without > 20 && harsh?.tracks[0].trackId === koto && harsh.tracks[0].without > 3,
    JSON.stringify([boom?.tracks, harsh?.tracks]));
  const peak = direct.causes?.find((f) => f.id === "peak");
  check("the peak is inside the range, and a track outside it has nothing to do with it", peak?.at >= 0 && peak.at < 4 && peak.tracks.every((t) => t.name !== "Later" || t.without === 0), JSON.stringify(peak));

  // Twice as loud: 6 dB up in what it causes, whatever the others do.
  await app.send({ type: "track.setVolume", id: kick, db: 6 });
  const louder = await app.send({ type: "project.measure", what: "causes", from: 0, to: 4 });
  check("the figures go by the faders", Math.abs(louder.causes.find((f) => f.id === "boom").db - boom.db - 6) < 0.3, `${boom.db} -> ${louder.causes.find((f) => f.id === "boom").db}`);
  await app.send({ type: "edit.undo" });

  // The window, from the Edit menu.
  check("the Edit menu has it", await chooseFromEdit("What's Causing This?…"));
  check("the window finds the tracks", await waitFor(async () => (await rows()).length > 0), await text("dialog[open]"));
  await press(".causes-kinds button", "Boomy");
  await sleep(250);
  check("Boomy names the kick", (await text(".causes-verdict")).includes("Kick") && (await rows())[0][0] === "Kick", JSON.stringify([await text(".causes-verdict"), await rows()]));
  check("it says which bars", (await text("dialog[open] .dialog-body p")).startsWith("Bars 1 to 2"), await text("dialog[open] .dialog-body p"));
  await shot(app, "causes-boomy");
  const fits = await app.evaluate(`(() => { const d = document.querySelector("dialog[open]"); return d.scrollWidth <= d.clientWidth && [...d.querySelectorAll(".causes-kinds button, .causes-name, .causes-db")].every((b) => b.scrollWidth <= b.clientWidth + 1); })()`);
  check("nothing in it is cut off", fits);

  await app.evaluate(`document.querySelector(".causes-tracks li button").click()`);
  await waitFor(async () => (await state()).tracks.find((t) => t.id === kick).mute, 3000);
  check("Mute there mutes the track", (await state()).tracks.find((t) => t.id === kick).mute);
  await press("dialog[open] button", "Measure Again");
  check("and measured again, it's no longer in it", await waitFor(async () => { const r = await rows(); return r.length === 2 && r.every(([name]) => name !== "Kick"); }), JSON.stringify(await rows()));
  await press("dialog[open] button", "Done");
  check("Done closes it", await waitFor(async () => !(await app.evaluate(`!!document.querySelector("dialog[open]")`)), 3000));
  await app.send({ type: "track.setMute", id: kick, on: false }); // (a mute isn't an undo step)
  const after = await state();
  check("measuring itself left nothing behind", after.tracks.every((t) => !t.mute) && after.undoName === undoBefore, JSON.stringify([after.undoName, undoBefore]));

  // Cancelled half way, the song can be measured again.
  const long = await app.send({ type: "clip.addMidi", trackId: koto, start: 20, length: 3000 });
  await app.send({ type: "clip.setNotes", id: long.id, notes: [{ pitch: 60, start: 0, length: 5900, velocity: 90 }] });
  await app.send({ type: "transport.setRange" });
  await chooseFromEdit("What's Causing This?…");
  await sleep(600);
  await shot(app, "causes-working");
  check("Cancel closes it while it works", await press("dialog[open] button", "Cancel"));
  let again = null;
  await waitFor(async () => (again = await app.send({ type: "project.measure", what: "causes", from: 0, to: 2 })).ok, 10000);
  check("and the render has stopped", again?.ok, again?.error ?? "");
} finally {
  await app.send({ type: "project.new", discardChanges: true });
  app.close();
}
