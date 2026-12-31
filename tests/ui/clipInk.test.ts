// A clip's name on its track's full colour (ui/src/arrange/ink.ts, used by arrange/Clip.tsx): it reads on
// every colour a track can take, and well enough on any other colour a song brings (WCAG contrast).
// The tests in trackHeight.test.ts check a few colours by name; this one checks the contrast itself, and
// imports nothing that needs React. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { inkOn } from "../../ui/src/arrange/ink.ts";
import { TRACK_COLOURS } from "../../ui/src/arrange/trackOrder.ts";

const DARK = "#0c0c0e";
const LIGHT = "#ffffff";

/** WCAG relative luminance of #rrggbb. */
const luminance = (hex: string) => {
  const channel = (at: number) => {
    const c = parseInt(hex.slice(at, at + 2), 16) / 255;
    return c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4;
  };
  return 0.2126 * channel(1) + 0.7152 * channel(3) + 0.0722 * channel(5);
};

const contrast = (a: string, b: string) => {
  const [light, dark] = [luminance(a), luminance(b)].sort((x, y) => y - x);
  return (light + 0.05) / (dark + 0.05);
};

const hex = (r: number, g: number, b: number) => "#" + [r, g, b].map((v) => v.toString(16).padStart(2, "0")).join("");

/** Colours across the whole cube: every channel from 0 to 255 in steps of 15 (5832 colours). */
const sweep = (): string[] => {
  const colours: string[] = [];
  for (let r = 0; r <= 255; r += 15) for (let g = 0; g <= 255; g += 15) for (let b = 0; b <= 255; b += 15) colours.push(hex(r, g, b));
  return colours;
};

test("the ink is near-black or white, nothing else", () => {
  for (const colour of [...TRACK_COLOURS.map((c) => c.colour), ...sweep()]) assert.ok([DARK, LIGHT].includes(inkOn(colour)), colour);
});

test("a clip's name reads on every track colour (4.5 to 1, for small text)", () => {
  assert.ok(TRACK_COLOURS.length >= 8, `only ${TRACK_COLOURS.length} colours found`);
  for (const { colour, name } of TRACK_COLOURS) {
    const ratio = contrast(colour, inkOn(colour));
    assert.ok(ratio >= 4.5, `${name} (${colour}): ${ratio.toFixed(2)} to 1`);
  }
});

test("on a track colour, the ink chosen is the one that reads better", () => {
  for (const { colour, name } of TRACK_COLOURS) {
    const ink = inkOn(colour);
    const other = ink === DARK ? LIGHT : DARK;
    assert.ok(contrast(colour, ink) > contrast(colour, other), `${name} (${colour})`);
  }
});

test("on any colour, the name keeps at least 4.2 to 1", () => {
  // Where the two inks read about the same (a colour of luminance near 0.19), neither reaches 4.5: the best
  // either can do there is about 4.4. Far from it, the better one is chosen by a wide margin.
  for (const colour of sweep()) {
    const ratio = contrast(colour, inkOn(colour));
    assert.ok(ratio >= 4.2, `${colour}: ${ratio.toFixed(2)} to 1`);
  }
});

test("black, white and the extremes of each channel", () => {
  assert.equal(inkOn("#000000"), LIGHT);
  assert.equal(inkOn("#ffffff"), DARK);
  assert.equal(inkOn("#ffff00"), DARK); // yellow is light
  assert.equal(inkOn("#0000ff"), LIGHT); // blue is dark
  assert.equal(inkOn("#FFFF00"), inkOn("#ffff00"), "capital letters read the same");
});

test("a colour it can't read gets the dark ink", () => {
  for (const odd of ["", "#abc", "blue", "#zzzzzz"]) assert.equal(inkOn(odd), DARK, JSON.stringify(odd));
});
