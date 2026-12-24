import { fileURLToPath } from "node:url";
// Export: the dialog opens with Ctrl+E (the range choice only with a range set); a song exports to
// WAV in the background with progress and a loudness report; a range exports exactly; normalising
// hits -14 LUFS; stems give a file per track and bus that sounds, leave mutes and the saved state
// alone.
// Usage: node export-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);

await app.send({ type: "project.new", discardChanges: true });
const t = await app.send({ type: "track.add", kind: "instrument", preset: "pad" });
const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 4 });
await app.send({ type: "clip.setNotes", id: c.id, notes: [57, 60, 64].map((pitch) => ({ pitch, start: 0, length: 6, velocity: 100 })) });

// Ctrl+E opens the dialog.
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "e", code: "KeyE", windowsVirtualKeyCode: 69, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "e", code: "KeyE", windowsVirtualKeyCode: 69, modifiers: 2 });
await sleep(500);
check("Ctrl+E opens Export", (await app.evaluate("document.querySelector('dialog[open] h2')?.textContent")) === "Export");
const rangeOption = () => app.evaluate(`[...document.querySelectorAll("dialog[open] option")].find(o => o.value === "range")?.disabled`);
check("…exporting the range needs a range", (await rangeOption()) === true);
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await sleep(300);
await app.send({ type: "transport.setRange", start: 1, end: 3 });
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "e", code: "KeyE", windowsVirtualKeyCode: 69, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "e", code: "KeyE", windowsVirtualKeyCode: 69, modifiers: 2 });
await sleep(500);
check("…and offers it once one is set", (await rangeOption()) === false);
check("…with the loudness targets", (await app.evaluate(`[...document.querySelectorAll("dialog[open] option")].some(o => o.textContent.includes("−14 LUFS"))`)) === true);
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await sleep(300);

// Export with a path (the native save dialog is the one part a script can't drive).
await app.evaluate(`window.__progress = []; window.__JUCE__.backend.addEventListener("export.progress", (p) => window.__progress.push(p.progress)); true`);
const out = path.join(scratch, "Pad export.wav");
fs.rmSync(out, { force: true });
const reply = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
check("export finishes", reply.ok && reply.path === out, reply.error ?? "");
check("the WAV file is written", fs.existsSync(out) && fs.statSync(out).size > 48000 * 6 * 4, `${fs.existsSync(out) ? fs.statSync(out).size : 0} bytes`);
const progress = await app.evaluate("window.__progress");
check("progress events arrive", progress.length >= 1, `${progress.length} events`);
const measured = reply.files?.[0];
check("the reply reports the file's loudness", measured && typeof measured.lufs === "number" && measured.lufs < -5 && measured.lufs > -40 && typeof measured.truePeak === "number",
  JSON.stringify(measured));

// Measured only: the same loudness, and no file left behind.
const leftovers = () => fs.readdirSync(os.tmpdir()).filter((f) => f.startsWith("Label loudness ")).length;
const leftBefore = leftovers();
const dry = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, measure: true });
check("measuring gives the loudness without a file", dry.ok && !dry.path && Math.abs((dry.files?.[0]?.lufs ?? 99) - measured.lufs) < 1 && leftovers() === leftBefore,
  dry.error ?? JSON.stringify(dry.files));
await app.send({ type: "track.setVolume", id: t.id, db: 6 });
await app.send({ type: "master.setVolume", db: 6 });
const hot = await app.send({ type: "project.export", format: "wav", bitDepth: 16, sampleRate: 48000, measure: true, loudness: -23 });
check("...as mixed, peaks over 0 dB included", hot.ok && Math.abs(hot.files[0].lufs - dry.files[0].lufs - 12) < 1.5 && Math.abs(hot.files[0].truePeak - dry.files[0].truePeak - 12) < 2.5, JSON.stringify(hot.files));
await app.send({ type: "track.setVolume", id: t.id, db: 0 });
await app.send({ type: "master.setVolume", db: 0 });
check("...not for stems", !(await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, what: "stems", measure: true })).ok);
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "e", code: "KeyE", windowsVirtualKeyCode: 69, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "e", code: "KeyE", windowsVirtualKeyCode: 69, modifiers: 2 });
await sleep(500);
await app.evaluate(`document.querySelector("dialog[open] .export-measure").click(); true`);
let title = "";
for (let i = 0; i < 100 && title !== "Loudness of the song"; i++) {
  await sleep(150);
  title = await app.evaluate(`document.querySelector("dialog[open] h2")?.textContent ?? ""`);
}
check("the Export window measures too", title === "Loudness of the song" && (await app.evaluate(`document.querySelector("dialog[open] .loudness-table td").textContent`)).endsWith("LUFS"), title);
await shot(app, "measured");
await app.evaluate(`[...document.querySelectorAll("dialog[open] button")].find((b) => b.textContent === "Back to Export").click(); true`);
await sleep(300);
check("...and goes back to Export", (await app.evaluate(`document.querySelector("dialog[open] h2")?.textContent`)) === "Export");
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await sleep(300);

// FLAC: lossless, so as loud as the WAV (within the pad's own render-to-render variation: its
// oscillators start at random phases).
const flacOut = path.join(scratch, "Pad export.flac");
fs.rmSync(flacOut, { force: true });
const flac = await app.send({ type: "project.export", format: "flac", bitDepth: 24, sampleRate: 48000, path: flacOut });
const flacHead = fs.existsSync(flacOut) ? fs.readFileSync(flacOut).subarray(0, 4).toString("latin1") : "";
check("FLAC export writes a FLAC file as loud as the WAV", flac.ok && flacHead === "fLaC" && Math.abs((flac.files?.[0]?.lufs ?? 99) - measured.lufs) < 1,
  flac.error ?? `${flacHead} ${flac.files?.[0]?.lufs}`);

// MP3 (LAME next to Label.exe): an MP3 file, a fraction of the WAV's size, as loud.
const mp3Out = path.join(scratch, "Pad export.mp3");
fs.rmSync(mp3Out, { force: true });
const mp3 = await app.send({ type: "project.export", format: "mp3", bitDepth: 16, mp3Kbps: 320, sampleRate: 48000, path: mp3Out });
const mp3Head = fs.existsSync(mp3Out) ? fs.readFileSync(mp3Out).subarray(0, 3) : Buffer.alloc(0);
const isMp3 = mp3Head.toString("latin1") === "ID3" || (mp3Head[0] === 0xff && (mp3Head[1] & 0xe0) === 0xe0);
const mp3Ratio = fs.existsSync(mp3Out) ? fs.statSync(mp3Out).size / fs.statSync(out).size : 1;
check("MP3 export writes an MP3, much smaller than the WAV, as loud", mp3.ok && isMp3 && mp3Ratio < 0.3 && Math.abs((mp3.files?.[0]?.lufs ?? 99) - measured.lufs) < 1,
  mp3.error ?? `${mp3Head.toString("hex")} size ${(mp3Ratio * 100).toFixed(0)}% of the WAV, ${mp3.files?.[0]?.lufs} LUFS`);

// Exporting over an earlier file replaces it whole (a shorter song mustn't leave the old tail).
const firstSize = fs.statSync(out).size;
await app.send({ type: "clip.trim", id: c.id, start: 0, length: 2 });
const again = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
const againBytes = fs.readFileSync(out);
const riffSize = againBytes.readUInt32LE(4) + 8;
check("exporting again to the same file replaces it, whole and readable", again.ok && againBytes.subarray(0, 4).toString("latin1") === "RIFF"
  && riffSize === againBytes.length && againBytes.length < firstSize && typeof again.files?.[0]?.lufs === "number",
  `${firstSize} → ${againBytes.length} bytes, header says ${riffSize}`);
await app.send({ type: "edit.undo" });

// The range, exactly: 2 s of 24-bit stereo at 48 kHz.
const rangeOut = path.join(scratch, "Pad range.wav");
fs.rmSync(rangeOut, { force: true });
const ranged = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: rangeOut, what: "range" });
const dataBytes = ranged.ok ? fs.statSync(rangeOut).size - 44 : 0;
check("exporting the range writes exactly the range", ranged.ok && Math.abs(dataBytes / (48000 * 6) - 2) < 0.01, `${(dataBytes / (48000 * 6)).toFixed(3)} s`);

// Normalised for streaming.
const loudOut = path.join(scratch, "Pad streaming.wav");
fs.rmSync(loudOut, { force: true });
const normalised = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: loudOut, loudness: -14, truePeak: -1 });
const n = normalised.files?.[0];
check("normalising for streaming gives -14 LUFS (or the -1 dBTP ceiling)", normalised.ok && n && (Math.abs(n.lufs + 14) < 0.3 || Math.abs(n.truePeak + 1) < 0.3) && n.truePeak <= -0.9,
  JSON.stringify(n));

// Stems: a second track and a bus fed by the first; a muted and an empty track get no stem.
const t2 = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const c2 = await app.send({ type: "clip.addMidi", trackId: t2.id, start: 0, length: 2 });
await app.send({ type: "clip.setNotes", id: c2.id, notes: [{ pitch: 72, start: 0, length: 2, velocity: 100 }] });
const t3 = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const c3 = await app.send({ type: "clip.addMidi", trackId: t3.id, start: 0, length: 2 });
await app.send({ type: "clip.setNotes", id: c3.id, notes: [{ pitch: 48, start: 0, length: 2, velocity: 100 }] });
await app.send({ type: "track.setMute", id: t3.id, on: true });
await app.send({ type: "track.add", kind: "audio" });
await app.send({ type: "send.add", trackId: t.id, newBus: true, effect: "reverb" });
const song = path.join(scratch, "Stems song.label");
fs.rmSync(song, { recursive: true, force: true });
await app.send({ type: "project.saveAs", path: song });
const stemsDir = path.join(scratch, "Pad Stems");
fs.rmSync(stemsDir, { recursive: true, force: true });
const stems = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: stemsDir, what: "stems" });
const names = (stems.files ?? []).map((f) => f.name);
check("stems: a file per track and bus that sounds", stems.ok && names.length === 3 && fs.readdirSync(stemsDir).length === 3, JSON.stringify(names));
check("…each one measured", (stems.files ?? []).every((f) => typeof f.lufs === "number"));
let st = (await app.send({ type: "project.state" })).state;
check("…mutes are as they were afterwards", st.tracks.map((x) => x.mute).join() === "false,false,true,false,false", st.tracks.map((x) => x.mute).join());
check("…and the saved song is still saved", st.dirty === false);

// Stems of the chosen tracks, and a file per section.
const someDir = path.join(scratch, "Some Stems");
fs.rmSync(someDir, { recursive: true, force: true });
const some = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: someDir, what: "stems", trackIds: [t2.id] });
check("stems of chosen tracks only", some.ok && fs.readdirSync(someDir).length === 1 && some.files.length === 1, JSON.stringify(some.files?.map((f) => f.name) ?? some.error));
const noneChosen = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: someDir, what: "stems", trackIds: [t3.id] });
check("…a muted one alone is refused", !noneChosen.ok, noneChosen.error);
const noMarkers = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: someDir, what: "sections" });
check("sections need markers", !noMarkers.ok && /markers/.test(noMarkers.error), noMarkers.error);
await app.send({ type: "marker.add", beat: 0, name: "Verse" });
await app.send({ type: "marker.add", beat: 2, name: "Chorus" });
const sectionsDir = path.join(scratch, "Pad Sections");
fs.rmSync(sectionsDir, { recursive: true, force: true });
const cut = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: sectionsDir, what: "sections" });
check("sections: a numbered file per section, the first exactly its length",
  cut.ok && fs.readdirSync(sectionsDir).join() === "01 Verse.wav,02 Chorus.wav" && Math.abs((fs.statSync(path.join(sectionsDir, "01 Verse.wav")).size - 44) / (48000 * 6) - 1) < 0.01,
  cut.ok ? fs.readdirSync(sectionsDir).join() : cut.error);
// Tags, and the artist remembered.
const tagged = path.join(scratch, "tagged.flac");
const { artist: artistBefore, last: optionsBefore } = await app.send({ type: "project.exportTags" });
const withTags = await app.send({ type: "project.export", format: "flac", bitDepth: 16, sampleRate: 48000, path: tagged, tags: { title: "Dawn", artist: "The Band", album: "" } });
const bytes = withTags.ok ? fs.readFileSync(tagged).toString("latin1") : "";
check("a FLAC file has its title and artist", bytes.includes("TITLE=Dawn") && bytes.includes("ARTIST=The Band") && !bytes.includes("ALBUM="), withTags.error);
const next = await app.send({ type: "project.exportTags" });
const choices = { format: "wav", bitDepth: 16, mp3Kbps: 320, sampleRate: 44100, mono: true, tail: 1, target: "none" };
const channelsOf = (wav) => wav.readUInt16LE(wav.indexOf("fmt ") + 10); // other chunks may come before "fmt "
const monoFile = path.join(scratch, "mono.wav");
const inMono = await app.send({ type: "project.export", format: "wav", bitDepth: 16, sampleRate: 44100, path: monoFile, mono: true, tail: 1, remember: choices });
check("a mono export has one channel", inMono.ok && channelsOf(fs.readFileSync(monoFile)) === 1, inMono.error);
check("the last export's options are remembered", JSON.stringify((await app.send({ type: "project.exportTags" })).last) === JSON.stringify(choices));
check("the artist is remembered, and the title is the song's name", next.artist === "The Band" && next.title === "Stems song", JSON.stringify(next));
{
  const wait = (test) => app.evaluate(`new Promise((done) => { let n = 0; const t = setInterval(() => { if ((${test}) || ++n > 40) { clearInterval(t); done(!!(${test})); } }, 50); })`);
  await app.evaluate(`document.activeElement?.blur(); document.body.dispatchEvent(new KeyboardEvent("keydown", { key: "e", code: "KeyE", ctrlKey: true, bubbles: true })); true`);
  await wait(`document.querySelector("dialog[open] select")`);
  const pick = (value) => app.evaluate(`(() => { const s = document.querySelector("dialog[open] select"); Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, "value").set.call(s, ${JSON.stringify(value)}); s.dispatchEvent(new Event("change", { bubbles: true })); return true; })()`);
  const shown = () => app.evaluate(`[...document.querySelectorAll("dialog[open] select")].map((s) => s.value).join()`);
  check("the Export window starts with them", await wait(`[...document.querySelectorAll("dialog[open] select")].some((s) => s.value === "mono")`) && (await shown()) === "song,1,wav,16,44100,mono,none", await shown());
  await shot(app, "export-options");
  await pick("sections");
  await app.evaluate(`document.querySelector(".export-tags summary").click(); true`);
  await wait(`document.querySelector(".export-tags input")?.value === "Stems song"`);
  await shot(app, "export-sections");
  check("the Export window fills in the title and artist", await app.evaluate(`[...document.querySelectorAll(".export-tags input")].map((x) => x.value).join()`) === "Stems song,The Band,");
  await app.evaluate(`document.querySelector(".export-tags summary").click(); true`);
  await pick("stems");
  await wait(`document.querySelector(".export-tracks summary")`);
  await app.evaluate(`document.querySelector(".export-tracks summary").click(); true`);
  await wait(`document.querySelectorAll(".export-tracks input").length === 3`);
  await shot(app, "export-stems-tracks");
  await app.evaluate(`document.querySelectorAll(".export-tracks input").forEach((x) => x.click()); true`);
  const blocked = await wait(`[...document.querySelectorAll("dialog[open] .dialog-actions button")].pop().disabled`);
  check("the Export window lists the tracks, and needs one chosen", blocked);
  await app.evaluate(`[...document.querySelectorAll("dialog[open] .dialog-actions button")][0].click(); true`);
  await wait(`!document.querySelector("dialog[open]")`);
  // The remembered artist and options are the user's: put back.
  await app.send({ type: "project.export", format: "wav", bitDepth: 16, sampleRate: 48000, path: path.join(scratch, "tagged.wav"), tags: { title: "", artist: artistBefore, album: "" }, remember: optionsBefore ?? {} });
  check("the user's own artist is back", (await app.send({ type: "project.exportTags" })).artist === artistBefore);
}

// Playback still works after exporting (the render frees the live graph).
await app.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "transport.play" });
await sleep(1200);
await app.send({ type: "transport.stop" });
const ticks = await app.evaluate("window.__ticks");
const loud = Math.max(-100, ...ticks.map((t) => Math.max(...t.peakDb)));
check("playback and meters still work after an export", ticks.filter((t) => t.playing).length > 10 && loud > -40, `ticks=${ticks.length} peak=${loud.toFixed(1)}`);

// Stems by folder: a folder's two tracks make one file, named after it; a track outside gets its own.
await app.send({ type: "project.new", discardChanges: true });
const inFolder = [];
for (const pitch of [60, 64, 67]) {
  const tr = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
  const cl = await app.send({ type: "clip.addMidi", trackId: tr.id, start: 0, length: 2 });
  await app.send({ type: "clip.setNotes", id: cl.id, notes: [{ pitch, start: 0, length: 2, velocity: 100 }] });
  inFolder.push(tr.id);
}
const outside = inFolder.pop();
await app.send({ type: "track.rename", id: outside, name: "Lead" });
const folderTrack = await app.send({ type: "track.add", kind: "folder", tracks: inFolder });
await app.send({ type: "track.rename", id: folderTrack.id, name: "Chords" });
const folderDir = path.join(scratch, "Folder Stems");
fs.rmSync(folderDir, { recursive: true, force: true });
const byFolder = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: folderDir, what: "folderStems" });
const folderNames = (byFolder.files ?? []).map((f) => f.name).sort();
check("stems by folder: one file for the folder's tracks, one for the track outside", byFolder.ok && folderNames.join() === "Chords,Lead" && fs.readdirSync(folderDir).length === 2,
  JSON.stringify(byFolder.files?.map((f) => f.name) ?? byFolder));
const levels = Object.fromEntries((byFolder.files ?? []).map((f) => [f.name, f.lufs]));
check("…the folder's stem holds both its tracks (louder than one alone)", levels.Chords > levels.Lead + 1.5, JSON.stringify(levels));

// Bounce in place (mixing step 8): a track's sound on a new audio track below it, the track muted.
const chordId = inFolder[0];
await app.send({ type: "track.setVolume", id: chordId, db: -6 });
const bounced = await app.send({ type: "track.bounce", id: chordId });
st = (await app.send({ type: "project.state" })).state;
const newTrack = st.tracks.find((x) => x.id === bounced.id);
const order = st.tracks.map((x) => x.id);
check("bounce in place: a new audio track right below, in the same folder", bounced.ok && newTrack?.kind === "audio" && newTrack.parent === folderTrack.id
  && order.indexOf(bounced.id) === order.indexOf(chordId) + 1, JSON.stringify(bounced));
check("…playing the bounced file, which is in the song's audio folder", newTrack?.clips.length === 1 && fs.existsSync(bounced.path ?? "") && /audio/.test(bounced.path ?? ""), bounced.path);
check("…with the track's fader; the track muted", Math.abs((newTrack?.volumeDb ?? 0) + 6) < 0.05 && st.tracks.find((x) => x.id === chordId)?.mute === true);
check("…one undo step", st.undoName === "Bounce in Place", st.undoName);
await app.send({ type: "edit.undo" });
st = (await app.send({ type: "project.state" })).state;
check("undo takes the bounce back", !st.tracks.some((x) => x.id === bounced.id) && st.tracks.find((x) => x.id === chordId)?.mute === false);
const folderBounce = await app.send({ type: "track.bounce", id: folderTrack.id });
check("a folder isn't bounced", !folderBounce.ok, folderBounce.error);

// Freeze (mixing step 8): the track plays a file of its sound; its clips and effects are locked,
// its fader isn't; the header shows a snowflake, which unfreezes.
await app.send({ type: "plugin.add", target: chordId, effect: "reverb" });
const frozen = await app.send({ type: "track.freeze", id: chordId });
st = (await app.send({ type: "project.state" })).state;
let chord = st.tracks.find((x) => x.id === chordId);
check("freeze: the track is frozen, playing a file in the song's freeze folder", frozen.ok && chord?.frozen === true && fs.existsSync(frozen.path ?? "")
  && /[\\/]freeze[\\/]/.test(frozen.path ?? ""), JSON.stringify(frozen));
check("…one undo step", st.undoName.startsWith("Freeze"), st.undoName);
check("…shown by a snowflake on its header", await app.evaluate(`!!document.querySelector('.track-header[data-frozen="true"] .track-frozen')`));
const addRefused = await app.send({ type: "plugin.add", target: chordId, effect: "delay" });
check("…an effect can't be added to it", !addRefused.ok && /frozen/.test(addRefused.error), addRefused.error);
const clipId = chord?.clips[0]?.id;
const moveRefused = await app.send({ type: "clip.move", id: clipId, start: 0.5 });
check("…nor its clip moved", !moveRefused.ok && /frozen/.test(moveRefused.error), moveRefused.error);
const tempoRefused = await app.send({ type: "tempo.set", index: 0, bpm: 100 });
check("…nor the tempo changed (its frozen sound couldn't follow)", !tempoRefused.ok && /Unfreeze/.test(tempoRefused.error), tempoRefused.error);
const importRefused = await app.send({ type: "project.import", trackId: chordId, paths: [frozen.path], start: 0 });
check("…nor audio imported onto it", !importRefused.ok && /frozen/.test(importRefused.error), importRefused.error);
const fader = await app.send({ type: "track.setVolume", id: chordId, db: -3 });
check("…but its fader moves", fader.ok);
await app.send({ type: "transport.seek", time: 0 });
await app.evaluate(`window.__ticks = []; true`);
await app.send({ type: "transport.play" });
await sleep(1200);
await app.send({ type: "transport.stop" });
const frozenTicks = await app.evaluate("window.__ticks");
const frozenPeak = Math.max(-100, ...frozenTicks.map((t) => Math.max(...t.peakDb)));
check("…and it plays (that it plays its file is unit-tested: FreezeTests)", frozenPeak > -40, `peak=${frozenPeak.toFixed(1)}`);
await shot(app, "frozen-track");
await app.evaluate(`document.querySelector('.track-header[data-frozen="true"] .track-frozen').click(); true`);
for (let i = 0; i < 20 && (await app.send({ type: "project.state" })).state.tracks.find((x) => x.id === chordId)?.frozen; i++) await sleep(100);
st = (await app.send({ type: "project.state" })).state;
check("the snowflake unfreezes it, in one undo step", !st.tracks.find((x) => x.id === chordId)?.frozen && st.undoName.startsWith("Unfreeze"), st.undoName);
check("…and its clip can move again", (await app.send({ type: "clip.move", id: clipId, start: 0 })).ok);
const folderFreeze = await app.send({ type: "track.freeze", id: folderTrack.id });
check("a folder isn't frozen", !folderFreeze.ok, folderFreeze.error);

// Another song can't be opened over one that is still being rendered (it crashed Label).
await app.send({ type: "clip.addMidi", trackId: chordId, start: 0, length: 1200 }); // twenty minutes to render
const long = path.join(scratch, "long.wav");
fs.rmSync(long, { force: true });
let ended = null;
void app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: long }).then((r) => (ended = r));
await sleep(400);
check("a long export is running", ended === null, JSON.stringify(ended));
for (const command of [{ type: "project.new", discardChanges: true }, { type: "project.new", template: "instrumental", discardChanges: true }]) {
  const refused = await app.send(command);
  check(`…and ${command.template ? "a template" : "a new song"} waits for it`, !refused.ok && /still being exported/.test(refused.error), JSON.stringify(refused));
}
await app.send({ type: "project.cancelExport" });
for (let i = 0; i < 100 && ended === null; i++) await sleep(100);
check("…until it's cancelled", ended !== null && !ended.ok, JSON.stringify(ended));

// Nothing to export in an empty song.
await app.send({ type: "project.new", discardChanges: true });
const empty = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: path.join(scratch, "empty.wav") });
check("an empty song explains there's nothing to export", !empty.ok && /nothing to export/i.test(empty.error), empty.error);

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
