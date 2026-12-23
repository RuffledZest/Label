// Panels can be resized by their edges: the mixer's top, the browser's side; a double-click and the
// arrow keys; and the song always keeps some room.
// Usage: node panels-test.mjs   (app running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const box = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const waitFor = async (js, ms = 5000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await app.evaluate(js)) return true; await sleep(100); }
  return false;
};
const key = async (k, code, vk) => {
  for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: k, code, windowsVirtualKeyCode: vk });
  await sleep(400);
};
const drag = async (panel, dx, dy) => {
  const b = await box(`.panel-edge[data-panel="${panel}"]`);
  const x = b.x + b.width / 2, y = b.y + b.height / 2;
  const mouse = (type, k) => app.call("Input.dispatchMouseEvent", { type, x: x + dx * k, y: y + dy * k, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount: 1 });
  await mouse("mousePressed", 0);
  for (const k of [0.25, 0.5, 0.75, 1]) await mouse("mouseMoved", k);
  await mouse("mouseReleased", 1);
  await sleep(300);
};
const twice = async (panel) => {
  const b = await box(`.panel-edge[data-panel="${panel}"]`);
  for (const clickCount of [1, 2])
    for (const type of ["mousePressed", "mouseReleased"])
      await app.call("Input.dispatchMouseEvent", { type, x: b.x + b.width / 2, y: b.y + b.height / 2, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount });
  await sleep(300);
};
const near = (a, b, by = 1.5) => Math.abs(a - b) <= by;

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "track.add", kind: "instrument", preset: "keys" });

// ---- The mixer's height ---------------------------------------------------------------------------
await key("x", "KeyX", 88);
check("the mixer has an edge to drag", await waitFor(`!!document.querySelector('.panel-edge[data-panel="mixer"]')`));
await sleep(400); // it slides in
const mixer = await box(".mixer");
await drag("mixer", 0, 60);
const smaller = await box(".mixer");
check("dragging it down makes the mixer smaller", near(smaller.height, mixer.height - 60), `${mixer.height} -> ${smaller.height}`);
check("...and the edge stays on it", near((await box('.panel-edge[data-panel="mixer"]')).y + 4.5, smaller.y));
await drag("mixer", 0, -2000);
const most = await box(".mixer"), song = await box(".arrange");
check("however far it goes, the song keeps some room", song.height >= 90 && most.y >= song.bottom - 1, `song ${song.height}, mixer ${most.height}`);
await shot(app, "mixer-tall");
await key("x", "KeyX", 88);
await key("x", "KeyX", 88);
check("closed and opened again, it has the same size", near((await box(".mixer")).height, most.height));
await twice("mixer");
check("a double-click gives its usual size", near((await box(".mixer")).height, mixer.height), `${(await box(".mixer")).height}`);
await app.evaluate(`document.querySelector('.panel-edge[data-panel="mixer"]').focus()`);
await key("ArrowUp", "ArrowUp", 38);
check("an arrow key moves it 16 px", near((await box(".mixer")).height, mixer.height + 16), `${(await box(".mixer")).height}`);
await twice("mixer");
await key("x", "KeyX", 88);

// ---- The browser's width --------------------------------------------------------------------------
const browserOpen = await app.evaluate(`!!document.querySelector(".browser")`);
if (!browserOpen) await key("b", "KeyB", 66);
const browser = await box(".browser");
await drag("browser", 70, 0);
const wider = await box(".browser");
check("dragging the browser's edge makes it wider", near(wider.width, browser.width + 70), `${browser.width} -> ${wider.width}`);
check("the song starts where it ends", near((await box(".arrange")).x, wider.right));
await twice("browser");
check("a double-click gives its usual width", near((await box(".browser")).width, browser.width));
if (!browserOpen) await key("b", "KeyB", 66);

if (app.logs.some((l) => l.startsWith("EXCEPTION") || l.startsWith("error"))) console.log("FAIL  console errors:\n" + app.logs.join("\n"));
await app.send({ type: "project.new", discardChanges: true });
app.close();
