// Real mouse and keyboard for the end-to-end tests on Linux (X11, through xdotool): Label's
// window gets the same events a user's hand would give it, as DevTools' Input.* calls give
// WebView2 on Windows. The tests keep calling Input.dispatchMouseEvent etc.; this translates.
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import { mainWindow } from "./platform.mjs";

const xdo = (...args) => {
  // A time limit: with no window manager (Xvfb), "windowactivate --sync" has nothing to wait for.
  const r = spawnSync("xdotool", args.map(String), { encoding: "utf8", timeout: 10000 });
  if (r.error) throw new Error(`xdotool isn't installed (sudo apt install xdotool): ${r.error.message}`);
  return (r.stdout ?? "").trim();
};
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// DevTools modifier bits.
const MODIFIERS = [[1, "alt"], [2, "ctrl"], [4, "super"], [8, "shift"]];
const BUTTONS = { left: 1, middle: 2, right: 3 };
const KEYS = {
  Enter: "Return", Escape: "Escape", Backspace: "BackSpace", Delete: "Delete", Tab: "Tab", " ": "space",
  ArrowLeft: "Left", ArrowRight: "Right", ArrowUp: "Up", ArrowDown: "Down", Home: "Home", End: "End",
  PageUp: "Prior", PageDown: "Next", Insert: "Insert",
  Control: "Control_L", Shift: "Shift_L", Alt: "Alt_L", Meta: "Super_L",
  ",": "comma", ".": "period", "/": "slash", "\\": "backslash", "-": "minus", "=": "equal", "+": "plus",
  "[": "bracketleft", "]": "bracketright", ";": "semicolon", "'": "apostrophe", "`": "grave", "?": "question",
};

/** The X11 key name for a DevTools key event. */
export function keysym(key = "", code = "") {
  if (KEYS[key]) return KEYS[key];
  if (/^F\d{1,2}$/.test(key)) return key;
  if (/^[a-z0-9]$/i.test(key)) return key.toLowerCase(); // Shift comes from the modifiers
  const m = /^(?:Key([A-Z])|Digit(\d))$/.exec(code);
  if (m) return (m[1] ?? m[2]).toLowerCase();
  if (KEYS[code]) return KEYS[code];
  throw new Error(`No X11 key for key "${key}" (code "${code}"): add it to linux-input.mjs.`);
}

// Clicks closer together than this, at the same spot, are a double-click (GTK's default).
const DOUBLE_CLICK_MS = 400;

// The page's last pointer event, recorded before any element can stop it.
const TRACK_POINTER = `(() => {
  if (!window.__labelPointer) {
    window.__labelPointer = { n: 0 };
    for (const t of ["pointermove", "pointerdown", "pointerup"])
      addEventListener(t, (e) => { window.__labelPointer = { n: window.__labelPointer.n + 1, t, x: e.clientX, y: e.clientY }; }, { capture: true });
  }
  return window.__labelPointer;
})()`;

// The page's last key event (modifiers left out: they're pressed around the key being waited for).
const TRACK_KEYS = `(() => {
  if (!window.__labelKeys) {
    window.__labelKeys = { n: 0 };
    for (const t of ["keydown", "keyup"])
      addEventListener(t, (e) => {
        if (["Control", "Shift", "Alt", "Meta"].includes(e.key)) return;
        window.__labelKeys = { n: window.__labelKeys.n + 1, t, key: e.key };
      }, { capture: true });
  }
  return window.__labelKeys;
})()`;
const MODIFIER_KEYS = new Set(["Control_L", "Shift_L", "Alt_L", "Super_L"]);

export function linuxInput() {
  let origin = null; // where the page's (0, 0) is on screen, and its pixel ratio
  let innerSize = "";
  const held = new Set(); // modifiers
  const keysDown = new Set(), repeating = new Set();
  // The last real click: DevTools says how many clicks a press is (clickCount); X counts real
  // clicks, so a double-click is sent as two, and two separate clicks mustn't become one.
  let lastClick = { x: NaN, y: NaN, at: 0, count: 0 };
  const near = (sx, sy) => Math.abs(sx - lastClick.x) <= 3 && Math.abs(sy - lastClick.y) <= 3;

  // Move the real pointer onto the window and ask the page where it landed.
  async function calibrate(evaluate) {
    const win = mainWindow();
    xdo("windowactivate", "--sync", win.id);
    // Without a window manager (Xvfb) activating does nothing, and a Label launched after another
    // one was killed got no keys until something was clicked: give it the keyboard directly.
    xdo("windowfocus", win.id);
    const ratio = Number(await evaluate("window.devicePixelRatio")) || 1;
    innerSize = await evaluate("innerWidth + 'x' + innerHeight");
    const landed = evaluate(`new Promise((resolve) => addEventListener("mousemove", (e) => resolve([e.clientX, e.clientY]), { once: true, capture: true }))`);
    await sleep(150);
    const sx = win.x + Math.floor(win.w / 2), sy = win.y + Math.floor(win.h / 2);
    for (let i = 0; i < 20 && !origin; i++) {
      xdo("mousemove", sx + (i % 2), sy);
      const hit = await Promise.race([landed, sleep(150).then(() => null)]);
      if (hit) origin = { x: sx + (i % 2) - hit[0] * ratio, y: sy - hit[1] * ratio, ratio };
    }
    if (!origin) throw new Error("Couldn't find where Label's page is on screen (no mousemove reached it).");

    // The page runs in a GTK process embedded in JUCE's window (XEmbed). It takes keys only once
    // the window has handed it the focus, which JUCE does on a click: a Label whose first input
    // was a key (settings-test's Ctrl+,) never got any. Click once on an inert spot, as a user's
    // first click would. The status bar's spacer does nothing when clicked.
    const spot = await evaluate(`(() => { const r = document.querySelector(".status-spacer")?.getBoundingClientRect();
      return r && r.width > 4 ? [r.left + r.width / 2, r.top + r.height / 2] : null; })()`);
    if (spot) {
      const [cx, cy] = toScreen(spot[0], spot[1]);
      xdo("mousemove", cx, cy);
      xdo("click", 1);
      pointer = [cx, cy];
      lastClick = { x: cx, y: cy, at: Date.now(), count: 1 };
      await sleep(100);
    }
  }

  const toScreen = (x, y) => [Math.round(origin.x + x * origin.ratio), Math.round(origin.y + y * origin.ratio)];
  const press = (mask = 0) => {
    for (const [bit, name] of MODIFIERS)
      if ((mask & bit) !== 0 && !held.has(name)) { xdo("keydown", name); held.add(name); }
  };
  const releaseAll = () => {
    for (const name of held) xdo("keyup", name);
    held.clear();
  };

  // DevTools' Input calls return once the page has handled the event. X input doesn't wait, and
  // WebKitGTK merges moves that arrive within a frame, so a fast drag's last moves were lost (the
  // release overtook them). So each pointer event waits until the page has seen it.
  let pointer = [NaN, NaN]; // where the real pointer is (screen)
  const count = async (evaluate) => (await evaluate(TRACK_POINTER)).n;
  const seen = async (evaluate, after, type, x, y) => {
    for (const end = Date.now() + 500; Date.now() < end; await sleep(4)) {
      const last = await evaluate(TRACK_POINTER);
      if (last.n > after && last.t === type && Math.abs(last.x - x) <= 1.5 && Math.abs(last.y - y) <= 1.5) return;
    }
    const last = await evaluate(TRACK_POINTER);
    console.error(`linux-input: the page didn't see ${type} at (${x.toFixed(1)}, ${y.toFixed(1)}); last was ${last.t} at (${last.x}, ${last.y}) [${innerSize}]`);
  };
  const moveTo = async (evaluate, sx, sy, x, y) => {
    if (sx === pointer[0] && sy === pointer[1]) return; // no move, no event to wait for
    const before = await count(evaluate);
    xdo("mousemove", sx, sy);
    pointer = [sx, sy];
    await seen(evaluate, before, "pointermove", x, y);
  };

  // Keys too: X doesn't wait for the page, so a test could check a shortcut's effect (L, K, X…)
  // before WebKit had handled the key. Each key press and release waits until the page has seen it.
  const keyCount = async (evaluate) => (await evaluate(TRACK_KEYS)).n;
  const seenKey = async (evaluate, after, type, sym) => {
    for (const end = Date.now() + 1000; Date.now() < end; await sleep(4)) {
      const last = await evaluate(TRACK_KEYS);
      if (last.n > after && last.t === type) return;
    }
    console.error(`linux-input: the page didn't see ${type} of ${sym}`);
  };

  async function call(method, p, evaluate) {
    if (method === "Input.dispatchMouseEvent") {
      if (!origin) await calibrate(evaluate);
      await evaluate(TRACK_POINTER); // (again after a reload)
      const [sx, sy] = toScreen(p.x, p.y);
      const button = BUTTONS[p.button] ?? 1;
      if (p.type === "mouseMoved") await moveTo(evaluate, sx, sy, p.x, p.y);
      else if (p.type === "mousePressed") {
        const clicks = p.clickCount ?? 1;
        const since = Date.now() - lastClick.at;
        const already = near(sx, sy) && since < DOUBLE_CLICK_MS ? lastClick.count : 0;
        if (clicks === 1 && already > 0) await sleep(DOUBLE_CLICK_MS + 50 - since); // a new click, not a double one
        press(p.modifiers);
        await moveTo(evaluate, sx, sy, p.x, p.y);
        const before = await count(evaluate);
        for (let i = clicks === 1 ? 1 : already + 1; i < clicks; i++) xdo("click", button);
        xdo("mousedown", button);
        await seen(evaluate, before, "pointerdown", p.x, p.y);
      } else if (p.type === "mouseReleased") {
        await moveTo(evaluate, sx, sy, p.x, p.y);
        const before = await count(evaluate);
        xdo("mouseup", button);
        await seen(evaluate, before, "pointerup", p.x, p.y);
        releaseAll();
        lastClick = { x: sx, y: sy, at: Date.now(), count: p.clickCount ?? 1 };
      }
      else if (p.type === "mouseWheel") {
        xdo("mousemove", sx, sy);
        const steps = Math.max(1, Math.round(Math.abs(p.deltaY || p.deltaX || 0) / 100));
        const wheel = p.deltaY ? (p.deltaY > 0 ? 5 : 4) : (p.deltaX > 0 ? 7 : 6);
        press(p.modifiers);
        xdo("click", "--repeat", steps, wheel);
        releaseAll();
      }
      return { result: {} };
    }
    if (method === "Input.dispatchKeyEvent") {
      if (!origin) await calibrate(evaluate);
      if (p.type === "char") return { result: {} }; // X makes the text from the key itself
      const sym = keysym(p.key, p.code);
      if (p.type === "keyDown" || p.type === "rawKeyDown") {
        // X can't send a lone repeat (another press of a held key is ignored), but a held key
        // repeats by itself: the first repeat asked for holds it past X's repeat delay.
        if (p.autoRepeat && keysDown.has(sym)) {
          if (!repeating.has(sym)) { repeating.add(sym); await sleep(900); }
          return { result: {} };
        }
        press(p.modifiers);
        const before = await keyCount(evaluate);
        xdo("keydown", sym);
        keysDown.add(sym);
        if (!MODIFIER_KEYS.has(sym)) await seenKey(evaluate, before, "keydown", sym);
      } else if (p.type === "keyUp") {
        const before = await keyCount(evaluate);
        xdo("keyup", sym);
        if (!MODIFIER_KEYS.has(sym)) await seenKey(evaluate, before, "keyup", sym);
        keysDown.delete(sym);
        repeating.delete(sym);
        releaseAll();
      }
      return { result: {} };
    }
    if (method === "Input.insertText") {
      // DevTools' insertText is text that doesn't come from key presses (an IME or emoji panel):
      // the page gets beforeinput/input, no keys. The page's own insertText command does the same.
      // Typing it with xdotool instead lost characters: xdotool lends a spare key to each character
      // missing from the keyboard (kana), and WebKit read some after the key had changed again.
      if (!origin) await calibrate(evaluate);
      const inserted = await evaluate(`document.execCommand("insertText", false, ${JSON.stringify(p.text)})`);
      if (inserted !== true) {
        // Nothing editable has focus: type it, one character at a time, each seen before the next.
        for (const ch of p.text) {
          const before = await keyCount(evaluate);
          xdo("type", ch);
          await seenKey(evaluate, before, "keyup", ch);
        }
      }
      return { result: {} };
    }
    // Dropping files from another app has no xdotool equivalent: those checks skip on Linux.
    throw new Error(`${method} isn't available on Linux.`);
  }

  // Best effort: X servers that allow screen grabs (not WSLg) get a picture of the window.
  async function screenshot(path) {
    const win = mainWindow();
    const r = spawnSync("import", ["-window", win.id, path]);
    if (r.status !== 0 && fs.existsSync(path)) fs.rmSync(path);
  }

  return { call, screenshot, close: releaseAll };
}
