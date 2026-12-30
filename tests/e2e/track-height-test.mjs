// Track height: Small, Medium and Large from the button by the zoom, and Ctrl+Shift+scroll. Every size shows
// a song with each kind of track, and nothing may be cut off or lie over something else.
// Usage: node track-height-test.mjs   (expects the app already running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const height = () => app.evaluate(`document.querySelector(".track-header").getBoundingClientRect().height`);
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 50) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};
const at = async (selector) => JSON.parse(await app.evaluate(`JSON.stringify((({x,y,width,height}) => ({x:x+width/2,y:y+height/2}))(document.querySelector(${JSON.stringify(selector)}).getBoundingClientRect()))`));
const choose = async (label) => {
  const p = await at(".track-height-button");
  for (const type of ["mousePressed", "mouseReleased"]) await app.call("Input.dispatchMouseEvent", { type, ...p, button: "left", clickCount: 1 });
  await sleep(200);
  await app.evaluate(`[...document.querySelectorAll("[role^=menuitem]")].find((b) => b.textContent.includes(${JSON.stringify(label)}))?.click()`);
  await sleep(250);
};
/** Controls of a header that lie outside it, are cut off, or over one another. */
const problems = () => app.evaluate(`(() => {
  const bad = [];
  for (const h of document.querySelectorAll(".track-header")) {
    const box = h.getBoundingClientRect(), name = h.querySelector(".track-name")?.textContent;
    const parts = [...h.querySelectorAll(".track-name, .toggle, .track-volume, .track-voice > *, .track-input select")].filter((e) => e.offsetParent).map((e) => [e.className || e.tagName, e.getBoundingClientRect()]);
    for (const [what, r] of parts) if (r.top < box.top - 0.5 || r.bottom > box.bottom + 0.5 || r.right > box.right + 0.5) bad.push(name + ": " + what + " outside");
    for (let i = 0; i < parts.length; i++) for (let j = i + 1; j < parts.length; j++) {
      const a = parts[i][1], b = parts[j][1];
      if (Math.min(a.right, b.right) - Math.max(a.left, b.left) > 1 && Math.min(a.bottom, b.bottom) - Math.max(a.top, b.top) > 1) bad.push(name + ": " + parts[i][0] + " over " + parts[j][0]);
    }
    if (h.querySelector(".track-name").getBoundingClientRect().width < 50) bad.push(name + ": no room for the name");
  }
  return bad.join("; ");
})()`);

try {
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "tempo.set", bpm: 120 });
  const part = async (preset, name, notes, start = 0, length = 8) => {
    const track = await app.send({ type: "track.add", kind: preset ? "instrument" : "vocal", ...(preset ? { preset } : {}) });
    await app.send({ type: "track.rename", id: track.id, name });
    const clip = await app.send({ type: "clip.addMidi", trackId: track.id, start, length });
    await app.send({ type: "clip.setNotes", id: clip.id, notes });
    return track.id;
  };
  const run = (pitches, step, length) => Array.from({ length: Math.round(16 / step) }, (_, i) => ({ pitch: pitches[i % pitches.length], start: i * step, length, velocity: 100 }));
  await part("drums", "Drums", run([36, 42, 38, 42], 0.5, 0.25));
  await part("bass", "Bass", run([36, 36, 43, 41], 1, 0.9));
  await part("keys", "Electric Piano Chords", run([60, 64, 67, 71], 0.5, 1.5), 4);
  await part("pad", "Pad", run([55, 59, 62], 4, 3.8), 0, 12);
  const vocal = await part(null, "Lead Vocal", run([67, 69, 71, 69], 1, 0.9).map((n) => ({ ...n, lyric: "la" })), 4);
  await part("lead", "Lead", run([72, 74, 76, 79], 1, 0.6), 8);
  const audio = await app.send({ type: "track.add", kind: "audio" });
  await app.send({ type: "track.rename", id: audio.id, name: "Guitar Recording" });
  await app.send({ type: "track.add", kind: "bus" });
  await sleep(400);

  check("Medium is the size to start with", (await height()) === 56, String(await height()));
  for (const [size, px] of [["Small", 34], ["Medium", 56], ["Large", 76]]) {
    await choose(`${size} Tracks`);
    check(`${size} tracks are ${px} px`, (await height()) === px, String(await height()));
    const bad = await problems();
    check(`${size}: nothing cut off or over something else`, bad === "", bad);
    const drawn = await app.evaluate(`[...document.querySelectorAll(".clip canvas")].every((c) => Math.abs(c.height - c.clientHeight * devicePixelRatio) < 2)`);
    check(`${size}: the clips' pictures are drawn to it`, drawn);
    if (size === "Medium") {
      const cut = await app.evaluate(`[...document.querySelectorAll(".track-name, .track-voice-choose")].filter((e) => e.offsetParent && e.scrollWidth > e.clientWidth + 1).map((e) => e.textContent).join("; ")`);
      check("Medium: names and the voice beside one read in full", cut === "", cut);
    }
    await shot(app, `tracks-${size.toLowerCase()}`);
  }

  // Ctrl+Shift+scroll: one size a notch, and the ends stay.
  const p = { ...(await at(".lane")), x: 700 };
  const wheel = (deltaY) => app.call("Input.dispatchMouseEvent", { type: "mouseWheel", ...p, deltaX: 0, deltaY, modifiers: 2 | 8 });
  const beat = () => app.evaluate(`getComputedStyle(document.querySelector(".arrange-grid")).getPropertyValue("--beat-px")`);
  const zoomWas = await beat();
  await wheel(100);
  check("Ctrl+Shift+scroll down makes them lower", await waitFor(async () => (await height()) === 56), String(await height()));
  await wheel(100);
  await wheel(100);
  check("and stops at Small", await waitFor(async () => (await height()) === 34), String(await height()));
  await wheel(-100);
  check("up makes them taller, and the zoom stays", (await waitFor(async () => (await height()) === 56)) && (await beat()) === zoomWas, `${zoomWas} ${await beat()}`);

  // Dragging a clip onto another track still goes by the rows.
  await choose("Small Tracks");
  const clips = async () => (await app.send({ type: "project.state" })).state.tracks.map((t) => t.clips.length).join("");
  const box = await at(".clip");
  const mouse = (type, y) => app.call("Input.dispatchMouseEvent", { type, x: box.x, y, button: "left", clickCount: 1 });
  await mouse("mousePressed", box.y);
  for (let i = 1; i <= 4; i++) await mouse("mouseMoved", box.y + (34 * i) / 4);
  await mouse("mouseReleased", box.y + 34);
  check("a clip dragged one small row down lands on the next track", await waitFor(async () => (await clips()).startsWith("02")), await clips());
  void vocal;
} finally {
  await app.send({ type: "project.new", discardChanges: true });
  app.close();
}
