import { test } from "node:test";
import assert from "node:assert/strict";
import { type Band, bandDb, compressedDb, EQ, eqFreq, eqGain, eqPath, eqX, eqY, filterDb, levelPath, ownCompressedDb, settle, spectrumPath } from "../../ui/src/effects/panels/curves.ts";
import { KNOBS } from "../../ui/src/effects/panels/knobs.ts";
import { db, gainDb, hz, ms, plain, ratio, ratios, reversed, signedShare } from "../../ui/src/effects/panels/scales.ts";

const near = (a: number, b: number, by = 0.05) => assert.ok(Math.abs(a - b) <= by, `${a} is not ${b}`);
const band = (kind: Band["kind"], freq: number, gain: number, q = 0.7): Band => ({ kind, freq, gain, q });

test("an EQ band does to each frequency what its filter does", () => {
  near(bandDb(band("peak", 1000, 6), 1000, 48000), 6);
  near(bandDb(band("peak", 1000, -12, 4), 1000, 48000), -12);
  near(bandDb(band("peak", 1000, 6, 4), 60, 48000), 0, 0.1);
  // A shelf: all of its gain on its side, half at its frequency, none on the other side.
  near(bandDb(band("low", 200, 8), 20, 48000), 8, 0.1);
  near(bandDb(band("low", 200, 8), 200, 48000), 4, 0.1);
  near(bandDb(band("low", 200, 8), 10000, 48000), 0, 0.1);
  near(bandDb(band("high", 5000, -10), 20000, 48000), -10, 0.3);
  near(bandDb(band("high", 5000, -10), 5000, 48000), -5, 0.1);
  near(bandDb(band("high", 5000, -10), 50, 48000), 0, 0.1);
  assert.equal(bandDb(band("peak", 1000, 0), 1000, 48000), 0);
});

test("the EQ's drawing: places and values are each other's inverse, and every curve can be drawn", () => {
  for (const f of [20, 440, 20000]) near(eqFreq(eqX(f)), f, 0.01);
  for (const g of [-20, 0, 7.5, 20]) near(eqGain(eqY(g)), g, 1e-9);
  near(eqX(20000), EQ.width, 1e-9);
  const path = eqPath([band("low", 20, 20, 0.1), band("high", 20000, 20, 4), band("peak", 20000, -20, 4)], 44100);
  assert.ok(!/NaN|Infinity/.test(path));
});

test("the compressor leaves levels under its threshold alone and turns those above down", () => {
  const threshold = 10 ** (-12 / 20);
  near(compressedDb(-30, threshold, 0.5, 0), -30, 1e-9);
  near(compressedDb(-30, threshold, 0.5, 6), -24, 1e-9);
  assert.ok(compressedDb(0, threshold, 0.5, 0) < -3);
  near(compressedDb(0, threshold, 0, 0), -12, 1e-9); // infinity to one
  assert.ok(!levelPath((level) => compressedDb(level, 1, 0, 24)).includes("NaN"));
});

test("Label's compressor works in decibels, with a knee and a mix", () => {
  const c = { threshold: -20, ratio: 4, knee: 0, output: 0, mix: 1 };
  near(ownCompressedDb(-30, c), -30, 1e-9);
  near(ownCompressedDb(0, c), -15, 1e-9); // 20 over becomes 5
  near(ownCompressedDb(-20, { ...c, knee: 12 }), -21.125, 1e-9); // a quarter of the knee's width off at the threshold
  near(ownCompressedDb(-26, { ...c, knee: 12 }), -26, 1e-9);
  near(ownCompressedDb(-10, { ...c, output: 6 }), -11.5, 1e-9);
  near(ownCompressedDb(-10, { ...c, mix: 0, output: 12 }), -10, 1e-9);
});

test("the filter's drawing is what its kinds and slopes do", () => {
  const at = (f: number, kind: number, steep: boolean, resonance = 0) => filterDb(f, { kind, cutoff: 1000, resonance, steep }, 48000);
  near(at(1000, 0, false), -3.01);
  near(at(1000, 0, true), -3.01);
  near(at(4000, 0, false), -24.6, 0.6); // two octaves: 24 dB, a little more near the top
  near(at(250, 1, true), -48.2, 0.4);
  near(at(1000, 2, true, 1), 0);
  assert.ok(at(1000, 3, false) < -80);
  near(at(1000, 0, false, 1), 21, 0.2); // resonance adds up to 24 dB at the cutoff
  near(at(30, 0, true, 1), 0, 0.1);
});

test("a knob's place and its value are each other's inverse, and the ends are the limits", () => {
  const range = (min: number, max: number, skew?: number) => ({ id: "", name: "", text: "", value: min, min, max, skew });
  for (const [scale, p] of [[plain, range(-10, 24)], [plain, range(0.1, 50, 0.5)], [ratios, range(20, 20000)], [reversed, range(0, 0.95)]] as const) {
    for (const at of [0, 0.3, 1]) near(scale.at(p, scale.value(p, at)), at, 1e-9);
    for (const v of [scale.value(p, 0), scale.value(p, 1)]) assert.ok(v >= p.min && v <= p.max);
  }
  near(ratios.value(range(20, 20000), 1 / 3), 200, 1e-6); // a decade for each third of the turn
  assert.ok(reversed.value(range(0, 0.95), 1) < reversed.value(range(0, 0.95), 0)); // up is more compression
});

test("values read in their units", () => {
  assert.deepEqual([0, -6, 3.25].map(db), ["0.0 dB", "−6.0 dB", "+3.3 dB"]);
  assert.deepEqual([db(-0.02), gainDb(1), gainDb(0)], ["0.0 dB", "0.0 dB", "−∞"]);
  assert.deepEqual([80, 1500, 17000].map(hz), ["80 Hz", "1.50 kHz", "17.0 kHz"]);
  assert.deepEqual([0.5, 120, 1000].map(ms), ["0.5 ms", "120 ms", "1.00 s"]);
  assert.deepEqual([0.5, 0.05, 0].map(ratio), ["2.0 : 1", "20 : 1", "∞ : 1"]);
  assert.deepEqual([0, 0.4, -0.95].map(signedShare), ["0%", "+40%", "−95%".replace("−", "-")]);
  for (const knobs of Object.values(KNOBS)) for (const k of knobs) assert.ok(k.format(k.normal).length <= 9, `${k.id}: ${k.format(k.normal)}`);
});

test("the spectrum stands on the bottom edge, and a loud band reaches up where its frequency is", () => {
  assert.equal(spectrumPath([]), "");
  const quiet = Array(96).fill(-120);
  const points = (path: string) => path.slice(1, -1).split("L").map((p) => p.split(" ").map(Number));
  assert.ok(points(spectrumPath(quiet)).every(([, y]) => y === EQ.height));
  const at = Math.floor((eqX(1000) / EQ.width) * 96);
  const drawn = points(spectrumPath(quiet.map((q, i) => (i === at ? -6 : q))));
  const [x, y] = drawn.reduce((top, p) => (p[1] < top[1] ? p : top));
  near(x, eqX(1000), 5);
  near(y, (EQ.height * 6) / 84, 1);
});

test("the spectrum rises at once and falls steadily, also when nothing comes any more", () => {
  assert.deepEqual(settle([], [-10, -20], 0.1), [-10, -20]);
  assert.deepEqual(settle([-10, -50], [-60, -20], 0.5), [-30, -20]);
  assert.deepEqual(settle([-10], [], 1), [-50]);
});
