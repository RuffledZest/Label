// The README's pictures (docs/images): starts Label, builds a small song through the commands the window
// sends, and takes them, so they can be made again whenever the window changes.
//
// Usage: node tools/readme-pictures.mjs [voicebank folder] [output folder]     (Label closed)
// Without a voicebank it's the tests' own (a made-up voice: tests/e2e/run-all.mjs writes it). It uses the
// Release build if there is one. Look at the pictures before committing them.
import fs from "node:fs";
import path from "node:path";
import { sleep } from "../tests/e2e/cdp.mjs";
import { root, startLabel } from "./pictures/label.mjs";
import { buildHarbour } from "./pictures/song.mjs";

const [voice, out = path.join(root, "docs", "images")] = process.argv.slice(2);
fs.mkdirSync(out, { recursive: true });
const label = await startLabel({ voice: voice || undefined });
const { app, must, state, waitFor, key, press } = label;
const picture = (name) => app.screenshot(path.join(out, `${name}.png`));
/** The song playing (its meters moving), at a time. */
const playing = async (from, name) => {
  await must({ type: "transport.seek", time: from });
  await must({ type: "transport.play" });
  await sleep(1500);
  await picture(name);
  await must({ type: "transport.stop" });
};

try {
  const { bar, vocal, verse } = await buildHarbour(label);
  await label.size(1440, 900);
  await waitFor(async () => (await state()).tracks.find((t) => t.id === vocal).vocal.silent.length === 0, 120000); // the singing is made in the background
  await key("z", "KeyZ", 90); // the whole song
  await playing(5 * bar, "arrange");
  await key("x", "KeyX", 88);
  await playing(9 * bar, "mixer");
  await key("x", "KeyX", 88);
  await press(`document.querySelector('[data-clip-id="${verse}"]')`, 2);
  await sleep(1500);
  await picture("vocal-editor");
} finally {
  await label.close();
}
for (const name of fs.readdirSync(out)) console.log(name, `${Math.round(fs.statSync(path.join(out, name)).size / 1024)} KB`);
