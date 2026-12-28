// What differs between Windows and Linux for the end-to-end tests: where the app, its helper and
// its data live, and how to find, close or kill them. The page is driven through cdp.mjs.
// Linux needs xdotool (sudo apt install xdotool), python3 and an X display.
import { execSync, spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, "..", "..");

export const windows = process.platform === "win32";
/** The product's name lives in product.json only. */
export const product = JSON.parse(fs.readFileSync(path.join(repo, "product.json"), "utf8")).name;
const executable = (name) => (windows ? `${name}.exe` : name);

export const appName = executable(product);
export const helperName = executable(`${product}PluginHost`);
export const buildDir = path.join(repo, "build", windows ? "windows" : "ci");
export const defaultApp = path.join(buildDir, "engine", "LabelApp_artefacts", "Debug", appName);
export const fixturesDir = path.join(buildDir, "tests", "fixtures");
/** The Label Vocal plugin's VST3 folder (built with -DLABEL_BUILD_PLUGIN=ON). */
export const labelVocalDir = path.join(buildDir, "engine", "LabelVocal_artefacts", "Debug", "VST3");
/** The unit-test program built next to the app (it also writes the synthetic test voice). An
 *  installed Label has none next to it: then the build's own, Debug or Release, whichever exists. */
export const unitTestsFor = (app) => {
  const beside = path.join(path.dirname(app), "..", "..", "..", "tests", "LabelTests_artefacts", path.basename(path.dirname(app)), executable("LabelTests"));
  const built = ["Debug", "Release", ""].map((c) => path.join(buildDir, "tests", "LabelTests_artefacts", c, executable("LabelTests")));
  // The newest: the one beside a Release app can be weeks older than the Debug one just built, and
  // not know what the tests ask of it.
  const time = (p) => fs.statSync(p, { throwIfNoEntry: false })?.mtimeMs ?? 0;
  return [beside, ...built].sort((a, b) => time(b) - time(a)).find((p) => time(p) > 0) ?? beside;
};

/** Label's data folder (engine/daw/AppFolders.h). */
export const dataFolder = windows
  ? path.join(process.env.LOCALAPPDATA, product)
  : path.join(process.env.XDG_CONFIG_HOME || path.join(os.homedir(), ".config"), product);
/** Where Label's settings files are: beside its data, except on Windows (roaming app data). */
export const settingsFolder = windows ? path.join(process.env.APPDATA, product) : dataFolder;
export const recoveryFolder = path.join(dataFolder, "Recovery");
export const untitledFolder = path.join(dataFolder, "Untitled");

/** How many processes of this program are running. */
export function countRunning(name = appName) {
  if (windows)
    return execSync(`tasklist /FI "IMAGENAME eq ${name}" /NH`).toString().split("\n").filter((l) => l.includes(name)).length;
  const r = spawnSync("pgrep", ["-c", "-x", name.slice(0, 15)], { encoding: "utf8" }); // Linux names: 15 characters
  return Number(r.stdout.trim()) || 0;
}

export const isRunning = (name = appName) => countRunning(name) > 0;

/** Ends the program at once, as a crash would (no chance to save). */
export function kill(name = appName) {
  if (windows) spawnSync("taskkill", ["/F", "/IM", name], { stdio: "ignore" });
  else spawnSync("pkill", ["-KILL", "-x", name.slice(0, 15)], { stdio: "ignore" });
}

/**
 * Linux: the app's own top-level window, with its screen geometry. Not the web view's: that runs in
 * a GTK child process (also named after the app) with a window of the same title and size.
 */
export function mainWindow() {
  const pid = spawnSync("pgrep", ["-o", "-x", appName.slice(0, 15)], { encoding: "utf8" }).stdout.trim();
  if (!pid) throw new Error(`${product} isn't running.`);
  const xdo = (...args) => spawnSync("xdotool", args.map(String), { encoding: "utf8" }).stdout.trim();
  let best = null;
  for (const id of xdo("search", "--onlyvisible", "--pid", pid, "--name", `^${product}$`).split("\n").filter(Boolean)) {
    const g = Object.fromEntries(xdo("getwindowgeometry", "--shell", id).split("\n").map((l) => l.split("=")));
    const area = Number(g.WIDTH) * Number(g.HEIGHT);
    if (!best || area > best.area) best = { id, area, x: Number(g.X), y: Number(g.Y), w: Number(g.WIDTH), h: Number(g.HEIGHT) };
  }
  if (!best) throw new Error(`No ${product} window on the X display (is DISPLAY set?).`);
  return best;
}

/** Asks the app's main window to close, as clicking its close button does. */
export function closeMainWindow() {
  if (windows) execSync(`powershell -NoProfile -Command "(Get-Process ${product}).CloseMainWindow() | Out-Null"`);
  else execSync(`python3 "${path.join(here, "x11-close.py")}" ${mainWindow().id}`);
}

/** Whether a top-level window with exactly this title is on screen. */
export function hasWindow(title) {
  if (windows)
    return execSync(`powershell -NoProfile -File "${path.join(here, "has-window.ps1")}" "${title}"`).toString().trim() === "True";
  const escaped = title.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
  return spawnSync("xdotool", ["search", "--onlyvisible", "--name", `^${escaped}$`], { encoding: "utf8" }).stdout.trim().length > 0;
}
