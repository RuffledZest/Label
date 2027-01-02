// One command that checks a change before it goes up for review: builds Label, runs the unit
// tests, the UI logic tests and the type check, then the end-to-end suites that cover the files
// the change touches, and saves their screenshots for the reviewer.
//
//   node tools/verify.mjs [options]
//
//   --base <ref>     what the change is measured against (default origin/main)
//   --e2e <which>    auto (default: the suites for the changed files), all, none, or suite,suite
//   --all            every step, whatever changed (the full unit and e2e runs)
//   --no-build       skip the build (the app and tests are already up to date)
//   --mic            also run the suites that open a microphone (skipped by default)
//   --dry-run        print the plan and stop
//
// It refuses to start while Label is running: the build can't replace a running app, and the
// end-to-end suites close Label and clear its recovery file.
// Screenshots go to tests/e2e/.shots/<time>/ (tests call shot() from tests/e2e/cdp.mjs). Not under
// .work, which run-all.mjs clears at the start of every run; the newest 20 runs are kept.
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const args = process.argv.slice(2);
const option = (name, fallback) => {
  const at = args.indexOf(name);
  if (at < 0) return fallback;
  const value = args[at + 1];
  if (!value || value.startsWith("--")) {
    console.error(`${name} needs a value.`);
    process.exit(2);
  }
  return value;
};
const flag = (name) => args.includes(name);
const known = ["--base", "--e2e", "--all", "--no-build", "--mic", "--dry-run"];
const unknown = args.filter((a, i) => a.startsWith("--") ? !known.includes(a) : !["--base", "--e2e"].includes(args[i - 1]));
if (unknown.length) {
  console.error(`Unknown option ${unknown.join(" ")}. See the top of tools/verify.mjs.`);
  process.exit(2);
}
const everything = flag("--all");
const windows = process.platform === "win32";

// ---- What changed ------------------------------------------------------------------------------

const git = (...a) => {
  // quotePath off: non-ASCII file names come back as they are, not quoted and escaped.
  const r = spawnSync("git", ["-c", "core.quotePath=off", ...a], { cwd: repo, encoding: "utf8" });
  return r.status === 0 ? r.stdout.split("\n").map((l) => l.trim()).filter(Boolean) : null;
};
let base = option("--base", "origin/main");
if (!git("rev-parse", "--verify", "--quiet", base)) {
  console.error(`No ref ${base}. Fetch it, or pass --base <ref>.`);
  process.exit(2);
}
const changed = [...new Set([
  ...(git("diff", "--name-only", `${base}...HEAD`) ?? []),
  ...(git("diff", "--name-only", "HEAD") ?? []),
  ...(git("ls-files", "--others", "--exclude-standard") ?? []),
])].map((f) => f.replace(/\\/g, "/")).sort();

const isDoc = (f) => /\.(md|txt)$/i.test(f) || f.startsWith("docs/") || f === "LICENSE";
const native = changed.some((f) => /^(engine|tests\/unit|tests\/golden|tests\/fixtures|patches|cmake|external)\//.test(f)
  || /(^|\/)CMakeLists\.txt$|^CMakePresets\.json$|^product\.json$|^Directory\.Build\./.test(f) || /^external\/[^/]+$/.test(f));
const ui = changed.some((f) => f.startsWith("ui/"));
const uiTests = changed.some((f) => f.startsWith("tests/ui/"));
const e2eFiles = changed.filter((f) => f.startsWith("tests/e2e/"));

// ---- Which end-to-end suites cover which files -------------------------------------------------
// Keep this next to the code: a new feature's suite gets a line here in the same PR.

const aiSuites = ["ai-tools-test", "ai-plugins-test", "ai-panel-test", "ai-assistant-test", "ai-chat-test"];
const map = [
  [/engine\/daw\/RecentSongs|ui\/src\/state\/(tapTempo|recentSongs)|ui\/src\/transport\/TransportBar/, ["tap-recent-test"]],
  [/engine\/daw\/(Markers|Sections)|ui\/src\/arrange\/(MarkerLane|markers)/, ["markers-test", "sections-test", "arrange-done-test"]],
  [/engine\/daw\/Tempo|ui\/src\/arrange\/(TempoLane|MeterLane|Ruler)/, ["tempo-test", "meters-test", "markers-test"]],
  [/ui\/src\/arrange\/(trackHeight|layout|ink|TrackHeader|arrange\.css)/, ["track-height-test", "clip-join-test", "ux-test"]],
  [/engine\/daw\/SongEnd|ui\/src\/arrange\/SongEnd/, ["song-end-test"]],
  [/engine\/daw\/(SongPackage|StoredZip)/, ["song-zip-test"]],
  [/engine\/daw\/(VoiceZip|Unzip)/, ["voice-zip-test", "song-zip-test"]],
  [/VoicePicture/, ["voice-zip-test", "clip-voice-test"]],
  [/unusedAudio|UnusedAudio/, ["unused-audio-test", "song-zip-test"]],
  [/engine\/daw\/ClipLoop|ui\/src\/arrange\/(repeats|Clip|notes)/, ["repeat-test", "pianoroll-test"]],
  [/engine\/daw\/ClipEdits|ui\/src\/arrange\/(Clip|ClipAudioTools|fades|peaks)/, ["edit-test", "fades-test", "selection-test", "arrange-done-test", "follow-tempo-test", "stretch-test", "warp-test"]],
  [/engine\/daw\/ClipMove/, ["tempo-test", "ripple-test", "edit-test", "repeat-test"]],
  [/engine\/daw\/ClipTempo/, ["follow-tempo-test", "stretch-test", "fades-test", "tempo-test"]],
  [/engine\/daw\/ClipStretch/, ["stretch-test", "follow-tempo-test", "fades-test"]],
  [/engine\/daw\/(WarpMarkers|Transients)|ui\/src\/arrange\/(WarpMarkers|warp)|patches\/tracktion_engine\/000[67]/, ["warp-test", "stretch-test", "follow-tempo-test", "fades-test"]],
  [/engine\/daw\/AudioQuantize|ui\/src\/arrange\/(quantizeAudio|QuantizeAudioDialog)/, ["audio-quantize-test", "warp-test"]],
  [/engine\/daw\/TempoDetection|ui\/src\/arrange\/TempoOffer|ui\/src\/settings\/EditingSettings/, ["tempo-detect-test", "follow-tempo-test"]],
  [/engine\/daw\/(AudioPitch|PitchEdits|PitchRender)|ui\/src\/pitch\//, ["audio-pitch-test"]],
  [/ui\/src\/arrange\/(Range|Arrange|TrackHeader|layout|zoom|time)/, ["range-test", "selection-test", "ux-test"]],
  [/engine\/daw\/(TrackOrder|Folders)|ui\/src\/arrange\/(TrackHeader|trackOrder|Arrange)|ui\/src\/components\/Menu/, ["tracks-test", "folders-test"]],
  [/engine\/daw\/ClipJoin/, ["clip-join-test", "edit-test"]],
  [/engine\/daw\/(Project|Session)\./, ["paste-songs-test"]],
  [/engine\/daw\/(Vocals|YourVoices)|ui\/src\/vocal\/(TrackVoiceButton|ClipVoiceMenu|voices)/, ["moved-voices-test", "diffsinger-voice-test"]],
  [/engine\/daw\/TrackCopy|ui\/src\/components\/(Menu|ContextMenu)|ui\/src\/arrange\/(RenameField|TrackHeader|Clip|ClipAudioTools|Arrange)\./, ["menus-test"]],
  [/ui\/src\/mixer/, ["folders-test"]],
  [/engine\/daw\/(Browser|FilePreview)|ui\/src\/browser/, ["browser-test"]],
  [/engine\/daw\/(SystemAudio|DrumFiles|Project)\./, ["phone-audio-test"]],
  [/engine\/daw\/UiSize|ui\/src\/styles\.css|ui\/src\/settings\/(uiSize|SizeSettings)/, ["ui-size-test", "settings-test"]],
  [/engine\/daw\/UiLanguage|ui\/src\/(i18n|main\.tsx)|ui\/src\/settings\/LanguageSettings/, ["i18n-test", "ux-test"]],
  [/engine\/daw\/Ripple|ui\/src\/arrange\/(Clip|nudge|Arrange)|ui\/src\/transport\/TransportBar/, ["ripple-test"]],
  [/ui\/src\/arrange\/EmptySong/, ["empty-track-test"]],
  [/engine\/daw\/SoundDelay|ui\/src\/transport\/(Delay|soundDelay|delayPanel)|ui\/src\/state\/(heard|transport|playheadMotion)/, ["sound-delay-test", "follow-test"]],
  [/ui\/src\/arrange\/(TempoSteps|tempoMultiples)/, ["tempo-detect-test"]],
  [/engine\/daw\/Takes|ui\/src\/takes|ui\/src\/state\/takes/, ["takes-test", "take-copy-test"]],
  [/engine\/daw\/Recording|ui\/src\/arrange\/LiveTake/, ["record-test", "takes-test"]],
  [/engine\/daw\/Automation|ui\/src\/automation/, ["automation-test", "folders-test"]],
  [/ui\/src\/effects\/panels|engine\/dsp\/(Compressor|Delay|Filter|GainReduction)/, ["effects-panel-test", "mixer-test"]],
  [/engine\/dsp\/(Arpeggiator|Chords)|ui\/src\/(arp|chords)/, ["effects-panel-test"]],
  [/engine\/daw\/SynthSound|ui\/src\/synth/, ["effects-panel-test", "sounds-test"]],
  [/engine\/daw\/(Sends|Effects|Sidechain)|engine\/dsp\/(Dynamics|Modulation)|ui\/src\/(mixer|effects)/, ["mixer-test", "sends-test", "effects-panel-test"]],
  [/JapaneseInstruments|PluckedStrings|Flutes|ModelParts|engine\/daw\/Instruments|effects\/panels\/knobs/, ["japanese-instruments-test"]],
  [/engine\/daw\/Instruments|engine\/dsp/, ["sounds-test", "m2-beat-test"]],
  [/engine\/daw\/Instruments|engine\/daw\/DrumFiles|engine\/dsp\/Drum|ui\/src\/drums/, ["drums-test", "pads-test", "steps-test"]],
  [/engine\/daw\/(Melody|DrumHits|ClipContent|AudioPitch)/, ["melody-test", "slice-test"]],
  [/engine\/daw\/(Slices|Transients)|engine\/dsp\/DrumPads|ui\/src\/arrange\/ClipAudioTools/, ["slice-test", "pads-test"]],
  [/ui\/src\/(components\/(useFit|MoreMenu)|styles\.css|mixer\/mixer\.css|pianoroll\/pianoroll\.css)/, ["layout-test", "ux-test"]],
  [/ui\/src\/drums\/PadPart/, ["slice-test", "pads-test", "sampler-test"]],
  [/engine\/daw\/DrumFiles|engine\/dsp\/(Sample|Handover)|ui\/src\/(sampler|mixer\/(EffectControls|skew))/, ["sampler-test", "pads-test"]],
  [/engine\/daw\/(PluginLibrary|PluginWindows)|engine\/(isolation|clap)|ui\/src\/settings\/(PluginsDialog|pluginName)/, ["vst3-test", "plugin-editor-test"]],
  [/engine\/plugin|ui\/src\/plugin/, ["plugin-editor-test"]],
  [/engine\/daw\/(KeptSound|Freeze)/, ["kept-sound-test", "resting-test"]],
  [/engine\/dsp\/Causes|ui\/src\/mixer\/(causes|CausesDialog)/, ["causes-test"]],
  [/engine\/daw\/(Exporter|MidiExport|Bounce|Freeze)|ui\/src\/settings\/(ExportDialog|loudness)/, ["export-test", "export-vocals-test"]],
  [/engine\/daw\/(MidiInput|MidiCapture)|ui\/src\/transport\/(MusicalTyping|MidiActivity|typingKeys)|ui\/src\/settings\/MidiSettings/,
    ["midi-input-test", "midi-capture-test", "midi-record-modes-test", "midi-takes-test", "midi-devices-test", "midi-activity-test", "midi-sustain-test"]],
  [/engine\/daw\/LatencyProbe/, ["midi-latency-test"]],
  [/ui\/src\/(state\/panelSizes|components\/PanelEdge)/, ["panels-test"]],
  [/ui\/src\/history/, ["history-test"]],
  [/ui\/src\/history\/[Vv]ersions|engine\/daw\/(SongVersions|VersionSound)/, ["tap-recent-test"]],
  [/engine\/daw\/Midi(Control|Capture)|ui\/src\/mixer\/midiControl/, ["midi-control-test"]],
  [/ui\/src\/keys|ui\/src\/help\/shortcuts/, ["keys-test", "ux-test"]],
  [/ui\/src\/help\/(topics|HelpButton|helpButton|openGuide)|docs\/guide/, ["help-test"]],
  [/engine\/daw\/Templates|ui\/src\/templates|ui\/src\/arrange\/EmptySong/, ["templates-test"]],
  [/engine\/daw\/MidiTakes|ui\/src\/arrange\/(ClipTakes|midiTakes)/, ["midi-takes-test"]],
  [/ui\/src\/pianoroll|ui\/src\/arrange\/notes/, ["pianoroll-test", "note-tools-test", "steps-test", "midi-quantise-test", "notes-test", "controllers-test", "meters-test"]],
  [/ui\/src\/songnotes|engine\/daw\/SongNotes/, ["history-test"]],
  [/engine\/daw\/(Controllers|MidiExport)/, ["controllers-test", "export-test"]],
  [/ui\/src\/components\/(Range|Knob|rangeFill|controls)/, ["mixer-test", "pads-test", "sends-test", "midi-control-test", "effects-panel-test"]],
  [/engine\/daw\/Vocals|engine\/vocal\/(?!diffsinger)|engine\/voicehost|ui\/src\/vocal/, ["vocal-test", "m4-editor-test", "vocal-pro-test", "lyrics-sheet-test", "clip-voice-test", "english-test", "voice-terms-test"]],
  [/engine\/daw\/(Harmony|TrackCopy)|ui\/src\/vocal\/[hH]armony/, ["harmony-test"]],
  [/diffsinger|SungPhrases|SungStore|engine\/voicehost|engine\/vocal\/onnx/i, ["diffsinger-voice-test"]],
  [/engine\/ai|ui\/src\/assistant/, aiSuites],
  [/engine\/mcp/, ["mcp-test"]],
  [/engine\/app\/(Main|MainComponent|DarkWebView|NativeWindow)\./, ["close-flash-test", "ui-test", "focus-test"]],
  [/engine\/daw\/(Project|ProjectFormat|Recovery|PeakCache)/, ["m3-song-test", "song-import-test", "crash-test", "keep-work-test", "dirty-test"]],
  [/engine\/(vocal\/core\/ScoreImport|daw\/(MidiExport|DawProject|StoredZip))/, ["song-import-test"]],
  // The session leans on everything: the smoke suites (below), and "Edited" in a big song.
  [/engine\/daw\/Session/, ["engine-test", "ui-test", "edit-test", "ux-test", "markers-test", "dirty-test"]],
  [/engine\/daw\/AudioDevices|ui\/src\/settings\/(AudioSettings|EditingSettings|keptSize|system)/, ["settings-test"]],
  [/ui\/src\/components|ui\/src\/help/, ["dialog-test", "ux-test"]],
  [/ui\/src\/transport\/(TransportBar|MasterMeter)|ui\/src\/state\/transport/, ["engine-test", "ui-test", "ux-test"]],
  [/ui\/src\/(state\/(playheadMotion|follow)|arrange\/(Playhead|SongEnd)|pianoroll\/EditorPlayhead)/i, ["follow-test", "repeat-test", "takes-test", "tempo-test"]],
  [/engine\/daw\/DawEngine|tools\/perf/, ["engine-test"]],
  [/engine\/(daw\/DawEngine|dsp\/(OutputGuard|Loudness))|ui\/src\/(components\/SoundOff|state\/loudest)/, ["sound-off-test"]],
];
// The suites run-all.mjs knows (a *-test.mjs it doesn't list, like reaper-test, can't be run by it).
const runAll = fs.readFileSync(path.join(repo, "tests", "e2e", "run-all.mjs"), "utf8");
const knownSuites = new Set([...runAll.matchAll(/"([\w-]+-test)\.mjs"/g)].map((m) => m[1]));

// Changes every feature leans on (the session, the bridge, the app shell) get a broad smoke run
// rather than every suite.
const smoke = ["engine-test", "ui-test", "edit-test", "ux-test", "markers-test"];

function suitesFor(files) {
  const out = new Set();
  for (const f of files) {
    if (isDoc(f)) continue;
    if (f.startsWith("tests/e2e/")) {
      const name = path.basename(f).replace(/\.[^.]+$/, "");
      if (f.startsWith("tests/e2e/.work/")) continue;
      // A deleted or renamed suite has nothing left to run.
      if (name.endsWith("-test")) { if (fs.existsSync(path.join(repo, f))) out.add(name); }
      else if (name === "mock-ai") aiSuites.forEach((s) => out.add(s));
      else if (/^(reaper|reaper-driver)$/.test(name)) continue; // reaper-test runs on its own, not in run-all
      else smoke.forEach((s) => out.add(s)); // cdp, run-all, platform, hook, the window and audio helpers
      continue;
    }
    if (!/^(engine|ui)\//.test(f)) continue;
    const hits = map.filter(([re]) => re.test(f));
    if (hits.length) hits.forEach(([, s]) => s.forEach((n) => out.add(n)));
    else smoke.forEach((s) => out.add(s));
  }
  return [...out];
}

if (everything && args.includes("--e2e")) {
  console.error("--all runs every suite: leave out --e2e, or drop --all.");
  process.exit(2);
}
const e2eChoice = everything ? "all" : option("--e2e", "auto");
let suites = e2eChoice === "auto" ? suitesFor(changed)
  : e2eChoice === "all" ? "all"
  : e2eChoice === "none" ? []
  : e2eChoice.split(",").map((s) => s.trim().replace(/\.mjs$/, "")).filter(Boolean);
if (Array.isArray(suites)) {
  const unknownSuites = suites.filter((s) => !knownSuites.has(s));
  if (unknownSuites.length && e2eChoice !== "auto") {
    console.error(`--e2e: run-all.mjs has no suite named ${unknownSuites.join(", ")}.`);
    process.exit(2);
  }
  if (unknownSuites.length) console.log(`(not in run-all.mjs, so not run: ${unknownSuites.join(", ")})`);
  suites = suites.filter((s) => knownSuites.has(s));
}

// ---- The plan ----------------------------------------------------------------------------------

const buildPreset = windows ? "windows-debug" : "ci-unix";
const testPreset = windows ? "windows" : "ci-unix";
const steps = [];
const runE2e = suites === "all" || suites.length > 0;
if (!flag("--no-build") && (everything || native || ui || runE2e)) {
  steps.push({
    name: "build",
    // Never plain -m: ~22 compilers at once used ~12.8 GB of a 16 GB laptop (CLAUDE.md).
    cmd: windows ? ["cmake", "--build", "--preset", buildPreset, "--", "-m:1", "-p:CL_MPCount=3"]
      : ["cmake", "--build", "--preset", buildPreset, "--parallel", "2"],
  });
}
if (everything || ui) steps.push({ name: "type check", cmd: [windows ? "npm.cmd" : "npm", "run", "--silent", "typecheck"], cwd: path.join(repo, "ui"), shell: windows });
if (everything || ui || uiTests) steps.push({ name: "UI logic tests", cmd: [process.execPath, "--experimental-strip-types", "--test", "tests/ui/*.test.ts"] });
if (everything || native) steps.push({ name: "unit tests", cmd: ["ctest", "--preset", testPreset] });
const stamp = new Date().toISOString().replace(/[:.]/g, "-").slice(0, 19);
const shotsRoot = path.join(repo, "tests", "e2e", ".shots");
const shots = path.join(shotsRoot, stamp);
if (fs.existsSync(shotsRoot) && !flag("--dry-run"))
  for (const old of fs.readdirSync(shotsRoot).sort().slice(0, -19)) fs.rmSync(path.join(shotsRoot, old), { recursive: true, force: true });
if (runE2e) {
  const e2eArgs = [path.join(repo, "tests", "e2e", "run-all.mjs")];
  if (suites !== "all") e2eArgs.push("--only", suites.join(","));
  if (!flag("--mic")) e2eArgs.push("--no-mic");
  steps.push({ name: `e2e (${suites === "all" ? "all suites" : suites.join(", ")})`, cmd: [process.execPath, ...e2eArgs], env: { LABEL_E2E_SHOTS: shots } });
}

console.log(`Changed since ${base}: ${changed.length ? changed.length + " file(s)" : "nothing"}`);
for (const f of changed.slice(0, 40)) console.log(`  ${f}`);
if (changed.length > 40) console.log(`  ... and ${changed.length - 40} more`);
if (!steps.length) {
  console.log("\nNothing to verify: only docs changed (or nothing). Pass --all to run everything anyway.");
  process.exit(0);
}
console.log(`\nPlan:\n${steps.map((s, i) => `  ${i + 1}. ${s.name}`).join("\n")}`);
const unmapped = changed.filter((f) => /^(engine|ui)\//.test(f) && !isDoc(f) && !map.some(([re]) => re.test(f)));
if (e2eChoice === "auto" && unmapped.length)
  console.log(`  (no suite is mapped to ${unmapped.length} file(s), so the smoke suites run for them: ${unmapped.slice(0, 5).join(", ")}${unmapped.length > 5 ? ", ..." : ""})`);
if (flag("--dry-run")) process.exit(0);

// ---- Run ---------------------------------------------------------------------------------------

const { isRunning } = await import("../tests/e2e/platform.mjs");
if ((steps.some((s) => s.name === "build") || runE2e) && isRunning()) {
  console.error("\nLabel is running. Close it first: the build can't replace it, and the e2e suites would close it and discard its unsaved work.");
  process.exit(2);
}

const results = [];
for (const step of steps) {
  console.log(`\n==== ${step.name}`);
  const started = Date.now();
  // A command that needs a shell (npm.cmd on Windows) goes as one string: Node warns about
  // shell: true with an argument list.
  const r = spawnSync(step.shell ? step.cmd.join(" ") : step.cmd[0], step.shell ? [] : step.cmd.slice(1), {
    cwd: step.cwd ?? repo,
    stdio: "inherit",
    shell: step.shell ?? false,
    env: { ...process.env, ...(step.env ?? {}) },
  });
  const seconds = Math.round((Date.now() - started) / 1000);
  const ok = r.status === 0;
  results.push({ name: step.name, ok, seconds, note: r.error ? r.error.message : "" });
  // A failed build makes every later step meaningless (stale binaries).
  if (!ok && step.name === "build") break;
}

console.log("\n==== Verify summary");
for (const r of results) console.log(`  ${r.ok ? "PASS" : "FAIL"}  ${r.name}  (${r.seconds}s)${r.note ? "  " + r.note : ""}`);
const skipped = steps.slice(results.length);
for (const s of skipped) console.log(`  SKIP  ${s.name}  (the build failed)`);
const pngs = fs.existsSync(shots) ? fs.readdirSync(shots).filter((f) => f.endsWith(".png")) : [];
if (pngs.length) console.log(`\nScreenshots (${pngs.length}): ${shots}`);
process.exit(results.every((r) => r.ok) && !skipped.length ? 0 : 1);
