// Switching back to Label from another program gives the page the keyboard: Space plays at once, with no
// click in the window first. Really switches windows and presses the key (switch-to-label.ps1).
// Usage: node focus-test.mjs   (app running with the DevTools port; run-all.mjs does it). Windows only.
import { spawnSync } from "node:child_process";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";
import { windows } from "./platform.mjs";

const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
if (!windows) {
  console.log("SKIP  switches windows through Windows itself");
  process.exit(0);
}

const app = await connect();
await app.send({ type: "project.new", discardChanges: true });
await app.evaluate(`window.__spaces = 0; addEventListener("keydown", (e) => { if (e.code === "Space") window.__spaces++; }, true)`);

const script = path.join(path.dirname(fileURLToPath(import.meta.url)), "switch-to-label.ps1");
// The run opens Label behind another program. The first switch to a Label opened that way still needs a
// click (WebView2 has the keyboard, its page isn't told): printed, not checked. One opened in front is fine.
let before = 0;
for (let i = 0; i <= 3; i++) {
  const run = spawnSync("powershell", ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script], { encoding: "utf8", timeout: 30000 });
  const said = (run.stdout?.trim() || run.stderr?.trim() || "no answer").slice(0, 300); // why, if it went wrong
  await sleep(300);
  const spaces = await app.evaluate("window.__spaces");
  const reached = said === "pressed" && spaces === before + 1;
  before = spaces;
  if (i === 0) console.log(`NOTE  opened behind another program, the first switch ${reached ? "reaches the page" : "needs a click"}  ${said}`);
  else check(`Space reaches the page right after switching to Label (${i})`, reached, said);
}
await app.send({ type: "transport.stop" });
process.exit(0);
