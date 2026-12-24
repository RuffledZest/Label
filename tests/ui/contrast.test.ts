// The text colours stand out enough from the surfaces they're on (WCAG AA: 4.5 to 1 for small text).
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";

const css = readFileSync(new URL("../../ui/src/styles.css", import.meta.url), "utf8");
const root = css.slice(css.indexOf(":root {"), css.indexOf("}", css.indexOf(":root {")));

const colour = (name: string) => {
  const hex = new RegExp(`--${name}: #([0-9a-f]{6});`).exec(root)?.[1];
  assert.ok(hex, `--${name} is a plain colour in styles.css`);
  return [0, 2, 4].map((i) => parseInt(hex.slice(i, i + 2), 16) / 255);
};

const luminance = (rgb: number[]) => {
  const [r, g, b] = rgb.map((c) => (c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4));
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
};

const contrast = (a: string, b: string) => {
  const [light, dark] = [luminance(colour(a)), luminance(colour(b))].sort((x, y) => y - x);
  return (light + 0.05) / (dark + 0.05);
};

for (const text of ["text", "text-muted", "text-faint"])
  for (const surface of ["surface-0", "surface-1", "surface-2"])
    test(`--${text} reads on --${surface}`, () => {
      const ratio = contrast(text, surface);
      assert.ok(ratio >= 4.5, `${ratio.toFixed(2)} to 1`);
    });
