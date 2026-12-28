// The suites run on this user's real settings (Label has one set of them), and some change what the
// user would notice: the export options, the assistant's address, the last voice. A run keeps the
// files as they were and puts them back when it ends, however it ends.
import fs from "node:fs";
import path from "node:path";

/** Label's own preferences, and Tracktion's (the audio device and its settings). */
export const SETTINGS_FILES = ["Preferences.xml", "Settings.xml"];
const KEPT = "Kept by the tests";

/** Copies the settings in `folder` aside. Returns a function that puts them back (a file that wasn't
 *  there goes again); calling it twice does no harm.
 *
 *  A copy still there is from a run ended by force. The user may have changed settings since, so it
 *  isn't put back over them: it moves to a folder of its own, told to `say`. */
export function keepSettings(folder, say = console.log) {
  const kept = path.join(folder, KEPT);
  if (fs.existsSync(kept)) {
    const from = fs.statSync(kept).mtime.toISOString().slice(0, 19).replace(/:/g, "-");
    let aside = `${kept} ${from}`;
    for (let n = 2; fs.existsSync(aside); n++) aside = `${kept} ${from} (${n})`;
    fs.renameSync(kept, aside);
    say(`An earlier run was ended before it put the settings back. How they were before it: ${aside}`);
  }

  const there = SETTINGS_FILES.filter((f) => fs.existsSync(path.join(folder, f)));
  fs.mkdirSync(kept, { recursive: true });
  for (const f of there) fs.copyFileSync(path.join(folder, f), path.join(kept, f));

  let done = false;
  return () => {
    if (done) return;
    for (const f of SETTINGS_FILES) {
      if (there.includes(f)) fs.copyFileSync(path.join(kept, f), path.join(folder, f));
      else fs.rmSync(path.join(folder, f), { force: true });
    }
    fs.rmSync(kept, { recursive: true, force: true });
    done = true;
  };
}
