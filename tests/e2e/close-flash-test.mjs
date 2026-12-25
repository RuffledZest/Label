// Closing Label never shows a white window: films it closing, over black. Ending it by force (a crash,
// Task Manager) can still flash: Label is gone by then and can't paint. That is printed, not checked.
// Usage: node close-flash-test.mjs <Label.exe>   (starts its own Label; Windows only, needs a screen)
import { spawnSync } from "node:child_process";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { kill, windows } from "./platform.mjs";

const exe = path.resolve(process.argv[2]);
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
if (!windows) {
  console.log("SKIP  films the window through Windows' own screen capture");
  process.exit(0);
}
kill();
for (const [how, label] of [["close", "closing the window"], ["kill", "ending Label by force"]])
  for (let i = 0; i < 3; i++) { // one film catches ~20 frames a second and can miss a short flash
    const script = path.join(path.dirname(fileURLToPath(import.meta.url)), "close.ps1");
    const said = spawnSync("powershell", ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, "-Exe", exe, "-How", how], { encoding: "utf8" }).stdout.trim();
    const m = said.match(/before=(\d+) worst=(\d+) frames=(\d+) shown=(\w+) gone=(\w+)/);
    // The page's own text and buttons are bright too: only much more than before is a flash.
    const filmed = !!m && m[4] === "True" && m[5] === "True";
    const dark = filmed && Number(m[2]) <= Number(m[1]) + 10;
    if (how === "close") check(`${label} shows no white (${i + 1})`, dark, said);
    else console.log(`NOTE  ${label}: ${!filmed ? "not filmed" : dark ? "no white" : "flashed white"} (${i + 1})  ${said}`);
  }
process.exit(0);
