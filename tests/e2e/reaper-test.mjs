// M7 plugin done-when (step 5): Label Vocal sings a song in another DAW. REAPER loads the plugin
// (VST3 and CLAP) from the build, the test drives the plugin's own window (Label's Vocal Editor) to
// pick a voice and import a song with lyrics, REAPER plays it live, saves, quits, opens the song
// again, and renders it from its command line (an offline bounce). The bounce is checked for each
// note's pitch, not only for sound.
//
// Usage: node tests/e2e/reaper-test.mjs        (Windows; skips when REAPER or the plugin is missing)
//   LABEL_REAPER=<reaper.exe>                  REAPER to use (default: see reaper.mjs findReaper)
//   LABEL_REAPER_VOICES="<voice>|<voice>"      voices to sing with (default: the generated test voice)
//   LABEL_REAPER_FORMATS="VST3|CLAP"           plugin formats (default: both)
//   LABEL_REAPER_OUT=<folder>                  also copy each bounce and project there, to listen to
import fs from "node:fs";
import path from "node:path";
import { spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";
import { labelVocalDir, defaultApp, unitTestsFor, windows } from "./platform.mjs";
import { findReaper, startReaper, renderProject } from "./reaper.mjs";
import { readWav, peak, notePitches } from "./audio-check.mjs";
import { midiFile } from "../../tools/demos/midi.mjs";
import { sakuraMelody } from "../../tools/demos/songs.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const work = path.join(here, ".work", "reaper");
let failures = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failures++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};

const exe = windows ? findReaper() : null;
const clapDir = path.join(labelVocalDir, "..", "CLAP");
if (!exe) {
  console.log("SKIP  REAPER isn't installed (set LABEL_REAPER to its reaper.exe)");
  process.exit(0);
}
if (!fs.existsSync(path.join(labelVocalDir, "Label Vocal.vst3"))) {
  console.log("SKIP  Label Vocal isn't built (configure with -DLABEL_BUILD_PLUGIN=ON)");
  process.exit(0);
}

// The song: Sakura, a bar of count-in, 72 BPM (the MIDI file carries lyrics and tempo).
const bpm = 72, countIn = 4;
fs.mkdirSync(work, { recursive: true });
const midi = path.join(work, "Sakura (72 bpm).mid");
fs.writeFileSync(midi, midiFile(sakuraMelody, bpm, 4, countIn));
const notes = [];
let beat = countIn;
for (const [pitch, beats, lyric] of sakuraMelody) {
  if (pitch !== null) notes.push({ start: (beat * 60) / bpm, end: ((beat + beats) * 60) / bpm, pitch, lyric });
  beat += beats;
}
const songEnd = (beat * 60) / bpm + 2;

// Voices: the generated test voice unless others are given.
const testVoice = path.join(here, ".work", "voice", "Label Test Voice");
const voices = (process.env.LABEL_REAPER_VOICES ?? "").split("|").filter(Boolean);
if (!voices.length) {
  if (!fs.existsSync(testVoice)) spawnSync(unitTestsFor(defaultApp), ["--make-test-voice", testVoice], { stdio: "ignore" });
  voices.push(testVoice);
}
const formats = (process.env.LABEL_REAPER_FORMATS ?? "VST3|CLAP").split("|").filter(Boolean)
  .filter((f) => f !== "CLAP" || fs.existsSync(path.join(clapDir, "Label Vocal.clap")));
const pluginPort = Number(process.env.LABEL_PLUGIN_CDP_PORT ?? 9351);
const out = process.env.LABEL_REAPER_OUT;

/** Opens the plugin's window on track 1 and connects to its page. */
async function openWindow(reaper) {
  await reaper.run(`reaper.TrackFX_Show(reaper.GetTrack(0, 0), 0, 3) return true`);
  const page = await connect(pluginPort, { loaded: true });
  for (let i = 0; i < 50 && !(await page.evaluate("!!document.querySelector('.lv-app .piano-roll')")); i++) await sleep(200);
  return page;
}

async function closeWindow(reaper, page) {
  page?.close();
  await reaper.run(`reaper.TrackFX_Show(reaper.GetTrack(0, 0), 0, 2) return true`);
}

const state = async (page) => {
  const reply = await Promise.race([page.send({ type: "plugin.state" }), sleep(5000).then(() => null)]);
  if (!reply) throw new Error("the plugin's window stopped answering");
  return reply.state;
};

for (const voice of voices) {
  for (const format of formats) {
    const name = `${format} ${path.basename(voice)}`;
    const folder = path.join(work, `${format}-${voices.indexOf(voice) + 1}`);
    const project = path.join(folder, "Sakura.rpp");
    const vst3 = labelVocalDir, clap = clapDir;
    const env = { LABEL_PLUGIN_CDP_PORT: String(pluginPort) };
    console.log(`--- ${name}`);
    let reaper, page;
    try {
      // A new song: the tempo, a track with Label Vocal on it, render settings for the bounce.
      reaper = await startReaper({ exe, folder, env, vst3, clap });
      const added = await reaper.run(`
        reaper.SetCurrentBPM(0, ${bpm}, false)
        reaper.InsertTrackAtIndex(0, true)
        local track = reaper.GetTrack(0, 0)
        local fx = reaper.TrackFX_AddByName(track, "${format}i:Label Vocal", false, -1)
        local _, name = reaper.TrackFX_GetFXName(track, fx, "")
        reaper.GetSetProjectInfo_String(0, "RENDER_FILE", [[${folder}]], true)
        reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", "bounce", true)
        reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "evaw", true)
        reaper.GetSetProjectInfo(0, "RENDER_SETTINGS", 0, true)
        reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 0, true)
        reaper.GetSetProjectInfo(0, "RENDER_STARTPOS", 0, true)
        reaper.GetSetProjectInfo(0, "RENDER_ENDPOS", ${songEnd.toFixed(3)}, true)
        reaper.GetSetProjectInfo(0, "RENDER_SRATE", 48000, true)
        reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)
        reaper.Main_SaveProjectEx(0, [[${project}]], 0)
        reaper.Main_openProject([[noprompt:${project}]])
        return { fx = fx, name = name }`, 60000);
      check(`${name}: REAPER loads Label Vocal`, added.fx === 0, added.name);

      page = await openWindow(reaper);
      check(`${name}: its window is Label's Vocal Editor`, await page.evaluate("!!document.querySelector('.lv-app .piano-roll')"));
      const chosen = await page.send({ type: "vocal.setVoice", trackId: "part", path: voice });
      const imported = await page.send({ type: "vocal.importMidi", path: midi });
      let s = await state(page);
      check(`${name}: a voice and a song with lyrics go in`, chosen.ok && imported.ok && s.notes.length === notes.length && s.notes[0].lyric === "さ",
        `${s.voice?.name}, ${s.notes.length} notes${chosen.ok ? "" : " " + chosen.error}${imported.ok ? "" : " " + imported.error}`);
      const t0 = Date.now();
      while (Date.now() - t0 < 600000 && !(s.phrases > 0 && s.rendered >= s.phrases)) { await sleep(500); s = await state(page); }
      check(`${name}: the part renders`, s.phrases > 0 && s.rendered >= s.phrases, `${s.rendered}/${s.phrases} in ${((Date.now() - t0) / 1000).toFixed(1)} s`);

      // Live: REAPER plays from just before the first note; the track's meter and the window's playhead move.
      await page.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
      await reaper.run(`reaper.SetEditCurPos(${(notes[0].start - 0.5).toFixed(3)}, false, false) reaper.OnPlayButton() return true`);
      let livePeak = 0;
      for (let t = 0; t < 4000; t += 100) {
        livePeak = Math.max(livePeak, await reaper.run(`local t = reaper.GetTrack(0, 0) return math.max(reaper.Track_GetPeakInfo(t, 0), reaper.Track_GetPeakInfo(t, 1))`));
        await sleep(100);
      }
      await reaper.run(`reaper.OnStopButton() return true`);
      check(`${name}: it sings live in REAPER`, livePeak > 0.05, `track peak ${livePeak.toFixed(3)}`);
      const ticks = (await page.evaluate("window.__ticks")).filter((t) => t.playing);
      check(`${name}: REAPER's playhead reaches the plugin's window`, ticks.length > 10 && ticks[ticks.length - 1].position > ticks[0].position + 1,
        `${ticks.length} ticks`);
      s = await state(page);
      check(`${name}: it learns REAPER's tempo`, s.tempo?.[1] === bpm, JSON.stringify(s.tempo));

      // Saved by REAPER (File: Save), then REAPER quits without asking anything.
      await closeWindow(reaper, page);
      page = null;
      const saved = await reaper.run(`reaper.Main_OnCommand(40026, 0) return reaper.IsProjectDirty(0)`);
      check(`${name}: REAPER saves the song`, saved === 0 && fs.existsSync(project));
      await reaper.quit();
      check(`${name}: REAPER quits cleanly`, reaper.child.exitCode === 0, `exit ${reaper.child.exitCode}`);

      // Opened again: the plugin's part comes back from REAPER's project.
      reaper = await startReaper({ exe, folder, env, vst3, clap, keep: true });
      await reaper.run(`reaper.Main_openProject([[noprompt:${project}]]) return true`, 60000);
      page = await openWindow(reaper);
      s = await state(page);
      for (let i = 0; i < 20 && s.notes.length === 0; i++) { await sleep(250); s = await state(page); }
      check(`${name}: reopened, the plugin has its song, lyrics and voice`,
        s.notes.length === notes.length && s.notes[0].lyric === "さ" && s.voice?.path === voice && s.tempo?.[1] === bpm,
        `${s.notes.length} notes, voice ${s.voice?.name}, tempo ${JSON.stringify(s.tempo)}`);
      await closeWindow(reaper, page);
      page = null;
      const dirty = await reaper.run(`return reaper.IsProjectDirty(0)`);
      if (dirty) await reaper.run(`reaper.Main_OnCommand(40026, 0) return true`);
      await reaper.quit();

      // Bounced by REAPER's command line: a fresh REAPER renders while the plugin still has to sing.
      const wav = path.join(folder, "bounce.wav");
      fs.rmSync(wav, { force: true });
      const t1 = Date.now();
      const rendered = await renderProject({ exe, ini: reaper.ini, project });
      check(`${name}: REAPER renders the song`, rendered.ok && fs.existsSync(wav),
        `${((Date.now() - t1) / 1000).toFixed(1)} s${rendered.ok ? "" : " " + JSON.stringify(rendered)}`);
      if (fs.existsSync(wav)) {
        const audio = readWav(wav);
        const loud = peak(audio.samples);
        const before = peak(audio.samples, 0, Math.round((notes[0].start - 0.6) * audio.rate));
        check(`${name}: the bounce has the song in it, silence before it`, loud > 0.05 && before < 0.01,
          `peak ${loud.toFixed(3)}, before the song ${before.toFixed(4)}`);
        const sung = notePitches(audio, notes);
        const onPitch = sung.filter((n) => n.cents !== null && Math.abs(n.cents) < 60);
        const misses = sung.filter((n) => !onPitch.includes(n)).map((n) => `${n.lyric}@${n.start.toFixed(1)}s ${n.cents === null ? "unvoiced" : n.cents.toFixed(0) + "c"}`);
        check(`${name}: the bounce sings the notes at their pitch`, onPitch.length >= Math.ceil(notes.length * 0.85),
          `${onPitch.length}/${notes.length} within 60 cents${misses.length ? "; off: " + misses.slice(0, 8).join(", ") : ""}`);
        if (out) {
          fs.mkdirSync(out, { recursive: true });
          const label = `${path.basename(voice)} (${format})`;
          fs.copyFileSync(wav, path.join(out, `Sakura in REAPER - ${label}.wav`));
          fs.copyFileSync(project, path.join(out, `Sakura in REAPER - ${label}.rpp`));
        }
      }
    } catch (e) {
      check(`${name}: the run finished`, false, String(e.message ?? e));
      try { page?.close(); } catch {}
      reaper?.kill();
    }
  }
}

console.log(failures ? `${failures} failed` : "all passed");
process.exit(failures ? 1 : 0);
