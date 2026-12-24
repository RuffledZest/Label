// Keys the window keeps from the browser engine (ui/src/state/useDesktopBehaviour.ts): reload,
// print, find, page zoom and view source are switched off, and onlyKeptFromBrowser tells App.tsx's
// key handler that such a press was only kept from the browser, so a command on one of those keys
// (Ctrl+= by default, or any the user sets) still runs.
// Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { registerHooks } from "node:module";
import { test } from "node:test";
import assert from "node:assert/strict";
import { assign, chordOf, resolve } from "../../ui/src/keys/keymap.ts";

// useDesktopBehaviour imports React only for useEffect. In this test process, React for that file
// is a stand-in whose useEffect runs the effect at once and keeps its cleanup.
const cleanups: (() => void)[] = [];
(globalThis as { __effectCleanups?: unknown }).__effectCleanups = cleanups;
registerHooks({
  resolve(specifier, context, nextResolve) {
    if (specifier === "react" && context.parentURL?.endsWith("/ui/src/state/useDesktopBehaviour.ts"))
      return { url: "data:text/javascript,export const useEffect = (f) => { const c = f(); if (c) globalThis.__effectCleanups.push(c); };", shortCircuit: true };
    return nextResolve(specifier, context);
  },
});

// A stand-in window: its listeners by event type.
type Listener = (e: unknown) => void;
const listeners = new Map<string, Listener[]>();
(globalThis as { window?: unknown }).window = {
  addEventListener: (type: string, fn: Listener) => listeners.set(type, [...(listeners.get(type) ?? []), fn]),
  removeEventListener: (type: string, fn: Listener) => listeners.set(type, (listeners.get(type) ?? []).filter((f) => f !== fn)),
};

const { onlyKeptFromBrowser, useDesktopBehaviour } = await import("../../ui/src/state/useDesktopBehaviour.ts");
useDesktopBehaviour();

type Mods = { ctrl?: boolean; meta?: boolean; shift?: boolean; alt?: boolean };
const press = (key: string, mods: Mods = {}, alreadyPrevented = false) => {
  const e = {
    key, ctrlKey: !!mods.ctrl, metaKey: !!mods.meta, shiftKey: !!mods.shift, altKey: !!mods.alt,
    defaultPrevented: alreadyPrevented,
    preventDefault() { this.defaultPrevented = true; },
  };
  (listeners.get("keydown") ?? []).forEach((fn) => fn(e));
  return e;
};
const kept = (e: ReturnType<typeof press>) => onlyKeptFromBrowser(e as unknown as KeyboardEvent);
const name = (key: string, m: Mods) =>
  [m.ctrl && "Ctrl", m.meta && "Meta", m.alt && "Alt", m.shift && "Shift", key].filter(Boolean).join("+");

// Every key the window keeps, with each mix of Shift and Alt on top.
const withCtrl = ["r", "R", "p", "P", "f", "F", "g", "G", "=", "+", "-", "0", "u", "U"];
const extras: Mods[] = [{}, { shift: true }, { alt: true }, { shift: true, alt: true }];
const keptPresses: [string, Mods][] = [
  ...["F5", "F3"].flatMap((k) => extras.map((m): [string, Mods] => [k, m])),
  ...withCtrl.flatMap((k) => extras.flatMap((m): [string, Mods][] => [[k, { ...m, ctrl: true }], [k, { ...m, meta: true }]])),
];

test("the browser's own keys are kept from it, with or without Shift and Alt", () => {
  for (const [key, mods] of keptPresses) {
    const e = press(key, mods);
    assert.equal(e.defaultPrevented, true, `${name(key, mods)} reaches the browser`);
    assert.equal(kept(e), true, `${name(key, mods)} isn't marked as only kept from the browser`);
  }
});

test("other keys pass through untouched", () => {
  const others: [string, Mods][] = [
    ["r", {}], ["R", { shift: true }], ["=", {}], ["0", {}], ["-", { alt: true }], ["F4", {}], ["F6", {}],
    ["s", { ctrl: true }], ["z", { ctrl: true }], ["o", { meta: true }], ["9", { ctrl: true }], ["F5x", {}],
  ];
  for (const [key, mods] of others) {
    const e = press(key, mods);
    assert.equal(e.defaultPrevented, false, `${name(key, mods)} was kept`);
    assert.equal(kept(e), false, `${name(key, mods)} is marked`);
  }
});

test("a press something else already handled isn't marked", () => {
  // App.tsx then leaves it alone: whatever handled it (a text field, a dialog) had the key.
  const e = press("=", { ctrl: true }, true);
  assert.equal(kept(e), false);
  assert.equal(kept(press("=", { ctrl: true })), true);
});

test("Label's default keys among them still run their commands", () => {
  const run = (key: string, mods: Mods) => {
    const e = press(key, mods);
    // App.tsx's handler goes on only for a press nobody handled, or one only kept from the browser.
    assert.ok(!e.defaultPrevented || kept(e));
    const chord = chordOf(e);
    return chord && resolve(chord, {});
  };
  assert.equal(run("=", { ctrl: true }), "uiLarger");
  assert.equal(run("+", { ctrl: true, shift: true }), "uiLarger");
  assert.equal(run("-", { ctrl: true }), "uiSmaller");
  assert.equal(run("0", { meta: true }), "uiNormal");
});

test("a command the user puts on any of these keys gets it", () => {
  for (const [key, mods] of keptPresses) {
    const e = press(key, mods);
    const chord = chordOf(e);
    assert.ok(chord, `${name(key, mods)} can't be a shortcut`);
    const keys = assign(chord, "save", {});
    assert.equal(resolve(chord, keys), "save", `${name(key, mods)} (${chord}) doesn't run Save`);
  }
});

// The rest of what the window switches off: page zoom by Ctrl+wheel, the browser's context menu
// outside text fields, and a file dropped outside a drop zone opening in place of the app.
const fire = (type: string, extra: Record<string, unknown> = {}, alreadyPrevented = false) => {
  const e = { defaultPrevented: alreadyPrevented, preventDefault() { this.defaultPrevented = true; }, ...extra };
  (listeners.get(type) ?? []).forEach((fn) => fn(e));
  return e;
};
const target = (inTextField: boolean) => ({ closest: (sel: string) => (inTextField && sel === "input, textarea" ? {} : null) });

test("Ctrl+wheel doesn't zoom the page; a plain wheel scrolls", () => {
  assert.equal(fire("wheel", { ctrlKey: true }).defaultPrevented, true);
  assert.equal(fire("wheel", { ctrlKey: false }).defaultPrevented, false);
});

test("the browser's context menu shows only in text fields", () => {
  assert.equal(fire("contextmenu", { target: target(false) }).defaultPrevented, true);
  assert.equal(fire("contextmenu", { target: target(true) }).defaultPrevented, false);
});

test("a file dragged or dropped outside a drop zone is refused", () => {
  for (const type of ["dragover", "drop"]) {
    const dataTransfer = { dropEffect: "copy" };
    const e = fire(type, { dataTransfer });
    assert.equal(e.defaultPrevented, true, type);
    assert.equal(dataTransfer.dropEffect, "none", type);
    assert.equal(fire(type).defaultPrevented, true, `${type} with no dataTransfer`);
  }
});

test("a drop zone that handled the drag keeps its drop effect", () => {
  for (const type of ["dragover", "drop"]) {
    const dataTransfer = { dropEffect: "copy" };
    fire(type, { dataTransfer }, true);
    assert.equal(dataTransfer.dropEffect, "copy", type);
  }
});

test("its cleanup removes every listener it added", () => {
  // Mount a second time (React runs the cleanup when the app unmounts), then unmount that one.
  const types = ["keydown", "wheel", "contextmenu", "dragover", "drop"];
  const count = () => types.map((t) => listeners.get(t)?.length ?? 0);
  const before = count();
  useDesktopBehaviour();
  assert.deepEqual(count(), before.map((n) => n + 1));
  cleanups.pop()!();
  assert.deepEqual(count(), before);
});
