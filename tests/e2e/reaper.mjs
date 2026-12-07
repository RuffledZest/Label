// Drives REAPER for the plugin tests (Windows): starts it with its own settings file (Dummy Audio,
// plugin folders pointing only at Label Vocal's build), runs Lua commands in it through
// reaper-driver.lua, and renders projects from the command line, as a user's REAPER would.
//
// REAPER is found at LABEL_REAPER, then %LOCALAPPDATA%\Label-dev\reaper (a portable copy), then
// Program Files. Its own dialogs (first-run questions) are answered so nothing waits on a person.
import fs from "node:fs";
import path from "node:path";
import { spawn, spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));

export function findReaper() {
  const candidates = [
    process.env.LABEL_REAPER,
    process.env.LOCALAPPDATA && path.join(process.env.LOCALAPPDATA, "Label-dev", "reaper", "reaper.exe"),
    process.env.ProgramFiles && path.join(process.env.ProgramFiles, "REAPER (x64)", "reaper.exe"),
    process.env.ProgramFiles && path.join(process.env.ProgramFiles, "REAPER", "reaper.exe"),
  ];
  return candidates.find((p) => p && fs.existsSync(p)) ?? null;
}

/** REAPER's settings for a test run: no sound device, only the given plugin folders. */
function settings({ vst3 = "", clap = "", sampleRate = 48000 }) {
  return [
    "[REAPER]",
    `vstpath64=${vst3}`,
    `clap_path_win64=${clap}`,
    "lastproject=",
    "[audioconfig]",
    "mode=4", // Dummy Audio: REAPER plays in real time without opening a device
    `dummy_srate=${sampleRate}`,
    "dummy_blocksize=512",
    "[verchk]",
    `lastt=${Math.floor(Date.now() / 1000)}`, // no update check during the test
    "",
  ].join("\r\n");
}

// The first-run questions REAPER can ask, and the answer a test gives.
const answers = [
  { title: "Portable installation", button: "No" }, // "scan system plugin folders?": only ours
  { text: "not yet selected an audio device", button: "No" },
];

/** Lists REAPER's dialogs (title, text, buttons) and clicks the known answers. Windows only. */
export function answerDialogs(pid) {
  const r = spawnSync("powershell.exe", ["-NoProfile", "-NonInteractive", "-Command", dialogsScript(pid)], { encoding: "utf8", timeout: 30000 });
  try {
    const list = JSON.parse(r.stdout.trim() || "[]");
    return Array.isArray(list) ? list : [list];
  } catch {
    return [{ error: `couldn't list REAPER's dialogs: ${(r.stderr || r.stdout || String(r.error)).trim().slice(0, 400)}` }];
  }
}

export function dialogsScript(pid) {
  return `
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
Add-Type 'using System; using System.Runtime.InteropServices; public static class LabelTestWin { [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l); }'
$T = [System.Windows.Automation.Condition]::TrueCondition
$answers = '${JSON.stringify(answers).replace(/'/g, "''")}' | ConvertFrom-Json
$found = @()
foreach ($w in [System.Windows.Automation.AutomationElement]::RootElement.FindAll([System.Windows.Automation.TreeScope]::Children, $T)) {
  if ($w.Current.ProcessId -ne ${Number(pid)}) { continue }
  # A dialog is a top-level window or a child window of REAPER's main window (an owned dialog).
  # (Built one by one: @($w) + @(collection) doesn't flatten a UI Automation collection.)
  $windows = New-Object System.Collections.ArrayList
  [void]$windows.Add($w)
  foreach ($c in $w.FindAll([System.Windows.Automation.TreeScope]::Children, $T)) {
    if ($c.Current.ControlType.ProgrammaticName -eq "ControlType.Window") { [void]$windows.Add($c) }
  }
  foreach ($d in $windows) {
    if ($d.Current.ClassName -ne "#32770") { continue } # dialogs only, not REAPER's main window
    if ($d.Current.Name -like "About REAPER*") { continue } # the evaluation reminder: not a question
    # REAPER's dialogs show their buttons and text as panes (one window each), so go by name.
    $parts = New-Object System.Collections.ArrayList
    foreach ($e in $d.FindAll([System.Windows.Automation.TreeScope]::Descendants, $T)) {
      if ($e.Current.Name) { [void]$parts.Add($e) }
    }
    $names = @($parts | ForEach-Object { $_.Current.Name })
    $info = @{ title = $d.Current.Name; text = ($names -join " | "); clicked = $null }
    foreach ($a in $answers) {
      if (($a.title -and $info.title -eq $a.title) -or ($a.text -and $info.text -like "*$($a.text)*")) {
        $b = $parts | Where-Object { $_.Current.Name -eq $a.button } | Select-Object -First 1
        if ($b) {
          $invoke = $null
          if ($b.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$invoke)) { $invoke.Invoke() }
          else { [void][LabelTestWin]::PostMessage([IntPtr]$b.Current.NativeWindowHandle, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) } # BM_CLICK
          $info.clicked = $a.button
        }
        break
      }
    }
    $found += $info
  }
}
ConvertTo-Json -Compress -Depth 4 @($found)`;
}

/** Waits for a child process to end (true) or for `ms` to pass (false). */
function exited(child, ms) {
  if (child.exitCode !== null) return Promise.resolve(true);
  return Promise.race([new Promise((r) => child.once("exit", () => r(true))), sleep(ms).then(() => false)]);
}

function end(child) {
  if (child.exitCode === null) spawnSync("taskkill", ["/PID", String(child.pid), "/T", "/F"], { stdio: "ignore" });
}

/**
 * Starts REAPER for a test, with its settings and commands in `folder` (emptied first unless
 * `keep`: REAPER started again on the same folder finds its plugin list and settings). `env` is
 * added to REAPER's environment (LABEL_PLUGIN_CDP_PORT opens the plugin page's DevTools port).
 */
export async function startReaper({ exe, folder, env = {}, vst3, clap, sampleRate, keep = false }) {
  if (!keep) fs.rmSync(folder, { recursive: true, force: true });
  fs.mkdirSync(folder, { recursive: true });
  for (const f of fs.readdirSync(folder)) if (/^(cmd|res)-\d+\.|^ready\.json/.test(f)) fs.rmSync(path.join(folder, f));
  const ini = path.join(folder, "reaper.ini");
  if (!keep || !fs.existsSync(ini)) fs.writeFileSync(ini, settings({ vst3, clap, sampleRate }));
  const driver = path.join(folder, "driver.lua");
  fs.copyFileSync(path.join(here, "reaper-driver.lua"), driver);

  const child = spawn(exe, ["-newinst", "-nosplash", "-cfgfile", ini, driver], { env: { ...process.env, ...env }, stdio: "ignore" });
  const dialogs = [];
  const ready = path.join(folder, "ready.json");
  for (let t = 0; !fs.existsSync(ready); t += 1000) {
    if (child.exitCode !== null) throw new Error(`REAPER ended while starting (exit ${child.exitCode})`);
    if (t >= 60000) {
      end(child);
      throw new Error(`REAPER didn't start its test script; dialogs: ${JSON.stringify(dialogs)}`);
    }
    if (t % 3000 === 2000) dialogs.push(...answerDialogs(child.pid));
    await sleep(1000);
  }
  const info = JSON.parse(fs.readFileSync(ready, "utf8"));

  let next = 1;
  /** Runs Lua in REAPER and returns what it returns (a table arrives as an object). */
  async function run(code, ms = 30000) {
    const n = next++;
    const result = path.join(folder, `res-${n}.json`);
    fs.writeFileSync(path.join(folder, `cmd-${n}.lua.part`), code);
    fs.renameSync(path.join(folder, `cmd-${n}.lua.part`), path.join(folder, `cmd-${n}.lua`));
    for (let t = 0; !fs.existsSync(result); t += 100) {
      if (child.exitCode !== null) throw new Error(`REAPER ended during a command (exit ${child.exitCode})`);
      if (t >= ms) throw new Error(`REAPER didn't answer in ${ms / 1000} s: ${code.slice(0, 80)}`);
      await sleep(100);
    }
    const reply = JSON.parse(fs.readFileSync(result, "utf8"));
    if (!reply.ok) throw new Error(`REAPER: ${reply.error}`);
    return reply.result;
  }

  /** Quits REAPER (the project must be saved: REAPER would ask) and waits for it to end. */
  async function quit() {
    if (child.exitCode !== null) return;
    try {
      await run("return { __after = function() reaper.Main_OnCommand(40004, 0) end }", 5000);
    } catch {}
    if (!(await exited(child, 20000))) {
      dialogs.push(...answerDialogs(child.pid));
      end(child);
      throw new Error(`REAPER didn't quit; dialogs: ${JSON.stringify(dialogs)}`);
    }
  }

  return { run, quit, kill: () => end(child), child, info, dialogs, ini, folder };
}

/** Renders a saved project with REAPER's command line (-renderproject), as a batch render would. */
export async function renderProject({ exe, ini, project, ms = 600000 }) {
  const child = spawn(exe, ["-newinst", "-nosplash", "-cfgfile", ini, "-renderproject", project], { stdio: "ignore" });
  const dialogs = [];
  for (let t = 0; ; t += 2000) {
    if (await exited(child, 2000)) return { ok: child.exitCode === 0, exitCode: child.exitCode, dialogs };
    if (t >= ms) {
      end(child);
      return { ok: false, error: "timed out", dialogs };
    }
    if (t % 10000 === 4000) dialogs.push(...answerDialogs(child.pid));
  }
}
