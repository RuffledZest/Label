// The knobs of Label's own effects (ui/src/effects/panels/knobs.ts) against the parameters the
// engine gives those effects (engine/dsp/*.cpp, read as text): each knob turns a parameter that
// exists, starts inside its range, and a double-click takes it where a newly added effect starts
// (the engine's default, or what engine/daw/Effects.cpp sets on a new one). Every parameter has a
// knob, apart from the few the panels show another way.
// Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { KNOBS } from "../../ui/src/effects/panels/knobs.ts";

const repo = join(import.meta.dirname, "../..");
const dsp = join(repo, "engine/dsp");

type Param = { id: string; name: string; min: number | null; max: number | null; value: number };

/** A number written in C++ (`-0.95f`, `350.0f`, `20`), or one of the file's own constants; null for anything else. */
function number(text: string, source: string): number | null {
  const s = text.trim();
  const literal = /^(-?\d+(?:\.\d+)?)f?$/.exec(s);
  if (literal) return Number(literal[1]);
  const constant = new RegExp(`\\b${s}\\s*=\\s*(-?\\d+(?:\\.\\d+)?)f?\\b`).exec(source);
  return /^\w+$/.test(s) && constant ? Number(constant[1]) : null;
}

/** Label's own effects whose parameters are listed for ModulationPlugin: type -> class and parameters. */
function engineEffects() {
  const found = new Map<string, { cls: string; params: Param[] }>();
  for (const file of readdirSync(dsp).filter((f) => f.endsWith(".cpp"))) {
    const source = readFileSync(join(dsp, file), "utf8");
    for (const [, cls, type] of source.matchAll(/(\w+)::xmlTypeName = "(\w+)";/g)) {
      const ctor = source.indexOf(`${cls}::${cls} (te::PluginCreationInfo info)`);
      const list = source.indexOf("ModulationPlugin (info, {", ctor);
      if (ctor < 0 || list < 0 || list - ctor > 200) continue;
      const end = source.indexOf("})", list);
      const params: Param[] = [];
      for (const m of source.slice(list, end).matchAll(/\{ "(\w+)", "([^"]+)", \{ ([^{}]*) \}, ([^,]+), \w+ \}/g)) {
        const [min, max] = m[3].split(",").map((x) => number(x, source));
        const value = number(m[4], source);
        assert.ok(value !== null, `${type}.${m[1]}: default "${m[4]}" can't be read`);
        params.push({ id: m[1], name: m[2], min, max, value });
      }
      found.set(type, { cls, params });
    }
  }
  return found;
}

/** What engine/daw/Effects.cpp sets on a newly added effect, by class: parameter id -> value. */
function newEffectSettings() {
  const source = readFileSync(join(repo, "engine/daw/Effects.cpp"), "utf8");
  const out = new Map<string, Map<string, number>>();
  for (const m of source.matchAll(/(\w+)::xmlTypeName, \{ ((?:\{ "\w+", [-\d.]+f? \}(?:, )?)*) \} \}/g)) {
    out.set(m[1], new Map([...m[2].matchAll(/\{ "(\w+)", ([-\d.]+)f? \}/g)].map(([, id, v]) => [id, Number(v)])));
  }
  return out;
}

const effects = engineEffects();
const settings = newEffectSettings();
const own = Object.keys(KNOBS).filter((type) => effects.has(type));

// Parameters a panel shows without a knob, with where. A name here that gets a knob fails the
// last test, so the list only shrinks.
const shownOtherwise: Record<string, string> = {
  "labelDelay.sync": "the Delay panel's Note and Time buttons",
  "labelDelay.note": "the Delay panel's list of note lengths (DELAY_NOTES)",
  "labelDelay.pingPong": "the Delay panel's Ping-pong switch",
  "labelFilter.kind": "the Filter panel's kind buttons (FILTER_KINDS)",
  "labelFilter.slope": "the Filter panel's Slope list (12 or 24 dB)",
};

test("the engine's own effects are found, with their parameters", () => {
  for (const type of ["labelCompressor", "labelGate", "labelDeEsser", "labelSaturation", "labelChorus", "labelPhaser", "labelDelay", "labelFilter"]) {
    assert.ok(own.includes(type), `${type} has knobs and parameters`);
    assert.ok(effects.get(type)!.params.length >= 2, `${type}: ${JSON.stringify(effects.get(type))}`);
  }
  assert.ok(settings.get("ChorusEffect")?.get("width") !== undefined, "a new Chorus's width is read from Effects.cpp");
});

test("every knob turns one of its effect's parameters, once", () => {
  for (const type of own) {
    const ids = effects.get(type)!.params.map((p) => p.id);
    const knobs = KNOBS[type].map((k) => k.id);
    for (const id of knobs) assert.ok(ids.includes(id), `${type}: the knob "${id}" has no parameter (${ids.join(", ")})`);
    assert.equal(new Set(knobs).size, knobs.length, `${type}: a parameter has two knobs`);
  }
});

test("a knob is called what its parameter is called in automation lanes and by the assistant", () => {
  for (const type of own)
    for (const k of KNOBS[type]) {
      const p = effects.get(type)!.params.find((x) => x.id === k.id);
      if (p) assert.equal(k.name, p.name, `${type}.${k.id}`);
    }
});

test("a knob's double-click value is inside its parameter's range", () => {
  for (const type of own)
    for (const k of KNOBS[type]) {
      const p = effects.get(type)!.params.find((x) => x.id === k.id);
      if (!p) continue; // the knob-to-parameter test says so
      if (p.min !== null) assert.ok(k.normal >= p.min - 1e-6, `${type}.${k.id}: ${k.normal} is under ${p.min}`);
      if (p.max !== null) assert.ok(k.normal <= p.max + 1e-6, `${type}.${k.id}: ${k.normal} is over ${p.max}`);
    }
});

test("a double-click takes a knob where a newly added effect starts", () => {
  for (const type of own) {
    const { cls, params } = effects.get(type)!;
    for (const k of KNOBS[type]) {
      const p = params.find((x) => x.id === k.id);
      if (!p) continue;
      const start = settings.get(cls)?.get(p.id) ?? p.value;
      assert.ok(Math.abs(k.normal - start) < 1e-6, `${type}.${k.id}: the knob goes to ${k.normal}, a new one starts at ${start}`);
    }
  }
});

test("every parameter has a knob, or is shown another way", () => {
  for (const type of own)
    for (const p of effects.get(type)!.params) {
      const key = `${type}.${p.id}`;
      assert.ok(KNOBS[type].some((k) => k.id === p.id) || key in shownOtherwise, `${key} (${p.name}) has no knob`);
    }
  for (const key of Object.keys(shownOtherwise)) {
    const [type, id] = key.split(".");
    assert.ok(effects.get(type)?.params.some((p) => p.id === id), `${key} is no longer a parameter: take it off the list`);
    assert.ok(!KNOBS[type]?.some((k) => k.id === id), `${key} has a knob now: take it off the list`);
  }
});
