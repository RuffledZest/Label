// The timeline moving along with the playhead: it pages with it, stays where the user scrolls to while
// the song plays, offers to follow again (the button, F), and stands still while the End flag is dragged,
// also when the song loops meanwhile (the flag used to jump to the start with the view).
// Usage: node follow-test.mjs   (expects the app already running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const mouse = (type, x, y, buttons) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount: 1 });
const key = async (k, code, vk) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk });
};
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const scrolled = () => app.evaluate("Math.round(document.querySelector('.arrange').scrollLeft)");
const scrollTo = (x) => app.evaluate(`document.querySelector('.arrange').scrollLeft = ${x}; true`);
const button = () => app.evaluate("document.querySelector('.follow-button')?.dataset.side ?? null");
/** Where the playhead is, in px from the start of the lanes. */
const playhead = () => app.evaluate("Math.round(document.querySelector('.playhead').getBoundingClientRect().left - document.querySelector('.arrange-ruler').getBoundingClientRect().left)");
const waitFor = async (fn, ms = 5000) => {
  for (const until = Date.now() + ms; Date.now() < until; await sleep(50)) if (await fn()) return true;
  return false;
};
/** Clicks the ruler's lower half at `time`: the playhead goes there. */
const seek = async (time) => {
  const r = await rectOf(".arrange-ruler");
  await mouse("mousePressed", r.left + time * pps, r.top + r.height - 6, 1);
  await mouse("mouseReleased", r.left + time * pps, r.top + r.height - 6, 0);
};

await app.send({ type: "project.new", discardChanges: true });
const { id: track } = await app.send({ type: "track.add", kind: "instrument" });
const clip = await app.send({ type: "clip.addMidi", trackId: track, start: 0, length: 4 });
await app.send({ type: "song.setEnd", time: 120 });
await waitFor(() => rectOf(`[data-clip-id="${clip.id}"]`));
const pps = (await rectOf(`[data-clip-id="${clip.id}"]`)).width / 4;
const width = await app.evaluate("document.querySelector('.arrange').clientWidth") - (await rectOf(".arrange-ruler")).left;
const page = width / pps; // seconds of song in view

// ---- Follows, until the user looks elsewhere --------------------------------------------------------
await seek(page - 1.5);
await key(" ", "Space", 32);
check("the view pages along when the playhead reaches its edge", await waitFor(async () => (await scrolled()) > 100), `scrolled ${await scrolled()}`);

const far = Math.round(60 * pps);
await scrollTo(far);
await sleep(700);
check("scrolled ahead while playing, the view stays there", Math.abs((await scrolled()) - far) < 2, `scrolled ${await scrolled()}, want ${far}`);
check("a button on the playhead's side offers to follow it", (await button()) === "left", String(await button()));
await shot(app, "scrolled-ahead");

const follow = await rectOf(".follow-button");
if (follow) {
  await mouse("mousePressed", follow.left + follow.width / 2, follow.top + follow.height / 2, 1);
  await mouse("mouseReleased", follow.left + follow.width / 2, follow.top + follow.height / 2, 0);
}
const inView = async () => { const x = await playhead(), left = await scrolled(); return x >= left && x <= left + width; };
check("the button goes back to the playhead", (await waitFor(inView)) && (await waitFor(async () => (await button()) === null)));

await scrollTo(far);
await waitFor(async () => (await button()) === "left");
await key("f", "KeyF", 70);
check("so does F", await waitFor(inView));

// A marker chosen in the command finder: the view goes there, wherever it was scrolled to.
await app.send({ type: "marker.add", beat: 2, name: "Chorus" });
await scrollTo(far);
await waitFor(async () => (await button()) === "left");
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "P", code: "KeyP", windowsVirtualKeyCode: 80, modifiers: 10 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "P", code: "KeyP", windowsVirtualKeyCode: 80, modifiers: 10 });
await waitFor(() => app.evaluate(`!!document.querySelector(".command-finder[open]")`));
await app.call("Input.insertText", { text: "go to chorus" });
await sleep(200);
await key("Enter", "Enter", 13);
check("going to a marker from the command finder brings the view there", await waitFor(inView), `scrolled ${await scrolled()}`);

await scrollTo(far);
await waitFor(async () => (await button()) === "left");
await key(" ", "Space", 32);
check("the button goes when the song stops", await waitFor(async () => (await button()) === null));
await scrollTo(far);
await key("f", "KeyF", 70);
check("F shows the playhead while stopped, too", await waitFor(inView));

// ---- The End flag, dragged closer than the playhead: the song loops under the drag ----------------------
await app.send({ type: "song.setEnd", time: 40 });
await scrollTo(Math.max(0, Math.round(40 * pps - width * 0.8)));
await sleep(300);
await seek(37);
await key(" ", "Space", 32);
await sleep(400);
const before = await scrolled();
const flag = await rectOf(".end-marker-flag");
const x0 = flag.left + flag.width / 2, y = flag.top + flag.height / 2, x1 = x0 - 6 * pps; // to 34 s, behind the playhead
await mouse("mousePressed", x0, y, 1);
for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x0 + ((x1 - x0) * i) / 8, y, 1);
const looped = await waitFor(async () => (await playhead()) < 20 * pps, 8000);
for (let i = 1; i <= 4; i++) await mouse("mouseMoved", x1 + (i % 2), y, 1); // the hand is never quite still
check("the song loops while the flag is held", looped);
check("the view stands still under the drag", Math.abs((await scrolled()) - before) < 2, `from ${before} to ${await scrolled()}`);
await shot(app, "end-dragged");
await mouse("mouseReleased", x1, y, 0);
await sleep(400);
const { end } = await state();
check("the End flag is where it was dropped", Math.abs(end - 34) <= 2.01, `end ${end}, want about 34`);
await key(" ", "Space", 32);

await app.send({ type: "project.new", discardChanges: true });
if (app.logs.some((l) => l.startsWith("EXCEPTION"))) check("no errors in the page", false, app.logs.join(" | "));
app.close();
