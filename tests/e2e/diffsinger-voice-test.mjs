// M6 step 3: a DiffSinger voice on a vocal track. The voice and vocoder are tiny folders written
// here (settings files are real, the models are placeholders: nothing sings until step 5). Checks
// the track header shows the voice, its kind and what it still needs, and that pointing Label at
// a vocoders folder clears "Needs vocoder". Puts the user's vocoders folder back afterwards.
// Usage: node diffsinger-voice-test.mjs   (app running with the DevTools port)
import { fileURLToPath } from "node:url";
import fs from "node:fs";
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const work = path.join(here, ".work", "diffsinger");
const voice = path.join(work, "Voices", "Test DiffSinger");
const vocoders = path.join(work, "Vocoders");
const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const state = async () => (await app.send({ type: "project.state" })).state;
const text = (sel) => app.evaluate(`document.querySelector(${JSON.stringify(sel)})?.textContent ?? null`);
const waitFor = async (what, test, ms = 5000) => {
  const end = Date.now() + ms;
  for (;;) {
    const value = await what();
    if (test(value) || Date.now() > end) return value;
    await sleep(100);
  }
};

// ---- A voice and a vocoder, written as their authors would ship them ------------------------------
fs.rmSync(work, { recursive: true, force: true });
const write = (file, body) => { fs.mkdirSync(path.dirname(file), { recursive: true }); fs.writeFileSync(file, body); };
const placeholder = (file) => write(file, Buffer.alloc(16));
write(path.join(voice, "character.yaml"), "name: Test DiffSinger\nsinger_type: diffsinger\n");
write(path.join(voice, "dsconfig.yaml"), "phonemes: phonemes.txt\nacoustic: acoustic.onnx\nvocoder: test_vocoder\nsample_rate: 44100\nhop_size: 512\n");
write(path.join(voice, "phonemes.txt"), "SP\nAP\na\nk\n");
write(path.join(voice, "dsdict.yaml"), "symbols:\n  - {symbol: a, type: vowel}\n  - {symbol: k, type: stop}\nentries:\n  - {grapheme: ka, phonemes: [k, a]}\n");
placeholder(path.join(voice, "acoustic.onnx"));
write(path.join(vocoders, "test_vocoder", "vocoder.yaml"), "name: test_vocoder\nmodel: model.onnx\nsample_rate: 44100\nhop_size: 512\n");
placeholder(path.join(vocoders, "test_vocoder", "model.onnx"));

// The user's vocoders folder, put back at the end.
const usersFolder = (await app.send({ type: "vocal.vocodersFolder" })).folder ?? "";
await app.send({ type: "vocal.setVocodersFolder", path: "" });

try {
  await app.send({ type: "project.new", discardChanges: true });
  const added = await app.send({ type: "track.add", kind: "vocal" });
  check("a vocal track is added", added.ok, added.error ?? "");
  const trackId = added.id;

  const picked = await app.send({ type: "vocal.setVoice", trackId, path: voice });
  check("a DiffSinger voice folder is accepted", picked.ok && picked.kind === "diffsinger", JSON.stringify(picked));
  check("its name comes from character.yaml", picked.name === "Test DiffSinger", picked.name);

  const row = async () => (await state()).tracks.find((t) => t.id === trackId)?.vocal?.voice ?? null;

  let v = await waitFor(row, (x) => x?.kind === "diffsinger" && x?.vocoder);
  check("the track's state says DiffSinger", v?.kind === "diffsinger", JSON.stringify(v));
  check("the voice reacts to the pitch and volume lanes only (its model takes no other curve)", JSON.stringify(v?.lanes) === JSON.stringify(["pitch", "volume"]), JSON.stringify(v?.lanes));
  check("no vocoders folder: the vocoder is reported missing", (v?.vocoder?.error ?? "").includes("\"test_vocoder\", which isn't installed"), v?.vocoder?.error ?? "");
  const name = await waitFor(() => text(".track-voice-name"), (t) => t === "Test DiffSinger");
  check("the header shows the voice's name", name === "Test DiffSinger", String(name));
  const needs = await waitFor(() => text(".track-voice .track-voice-choose"), (t) => t === "Needs vocoder…");
  check("the header says it needs a vocoder, as a button to choose the vocoders folder", needs === "Needs vocoder…", String(needs));
  // The row fits the header: the voice's name isn't squeezed to a couple of letters.
  const fits = await app.evaluate(`(() => { const n = document.querySelector(".track-voice-name"); return n.scrollWidth <= n.clientWidth || n.clientWidth >= 60; })()`);
  check("the voice's name keeps room beside the warning", fits === true);

  const set = await app.send({ type: "vocal.setVocodersFolder", path: vocoders });
  check("the vocoders folder is set", set.ok, JSON.stringify(set));
  v = await waitFor(row, (x) => x?.vocoder && x.vocoder.error === null);
  check("the vocoder is found there", v?.vocoder?.error === null && v?.vocoder?.name === "test_vocoder", JSON.stringify(v?.vocoder));
  const kind = await waitFor(() => text(".track-voice-kind"), (t) => t === "DiffSinger");
  check("the header then shows the kind, ready to sing", kind === "DiffSinger", String(kind));
  check("with nothing to report (no notes yet)", (await text(".track-voice-status")) === null);
  check("and the vocoders button is gone", (await app.evaluate(`document.querySelectorAll(${JSON.stringify(".track-voice .track-voice-choose")}).length`)) === 0);

  // ---- A voice with several colours -----------------------------------------------------------------
  check("a voice with one colour offers none", JSON.stringify(v?.colours) === "[]" && v?.colour === null, JSON.stringify([v?.colours, v?.colour]));
  const two = path.join(work, "Voices", "Two Colours");
  fs.cpSync(voice, two, { recursive: true });
  write(path.join(two, "character.yaml"), "name: Two Colours\nsinger_type: diffsinger\nsubbanks:\n  - {color: Soft, suffix: soft}\n  - {color: Power, suffix: power}\n");
  fs.appendFileSync(path.join(two, "dsconfig.yaml"), "speakers: [soft, power]\n");
  for (const name of ["soft", "power"]) write(path.join(two, `${name}.emb`), Buffer.alloc(1024));
  await app.send({ type: "vocal.setVoice", trackId, path: two });
  v = await waitFor(row, (x) => x?.name === "Two Colours");
  check("a voice with two sings in its first", v?.colour === "soft" && v.colours.map((c) => c.name).join() === "Soft,Power", JSON.stringify(v?.colours));

  const press = async (sel, words) => {
    const box = await app.evaluate(`JSON.stringify([...document.querySelectorAll(${JSON.stringify(sel)})].find((b) => b.textContent.includes(${JSON.stringify(words)}))?.getBoundingClientRect() ?? null)`).then(JSON.parse);
    if (!box) return false;
    for (const type of ["mousePressed", "mouseReleased"]) await app.call("Input.dispatchMouseEvent", { type, x: box.x + box.width / 2, y: box.y + box.height / 2, button: "left", clickCount: 1 });
    return true;
  };
  await waitFor(() => text(".track-voice-name"), (t) => t === "Two Colours (Soft)");
  await press(".track-voice-name", "Two Colours");
  await waitFor(() => text(".menu-list"), (t) => (t ?? "").includes("Colour: Power"));
  await shot(app, "voice-colours");
  check("the voice's menu lists its colours", await press(".menu-list .menu-item", "Colour: Power"));
  v = await waitFor(row, (x) => x?.colour === "power");
  check("picking one changes the track's", v?.colour === "power", String(v?.colour));
  const shown = await waitFor(() => text(".track-voice-name"), (t) => t === "Two Colours (Power)");
  check("and the header says which", shown === "Two Colours (Power)", String(shown));

  const { id: clipId } = await app.send({ type: "clip.addMidi", trackId, start: 0, length: 2 });
  const clip = async () => (await state()).tracks.find((t) => t.id === trackId)?.clips.find((k) => k.id === clipId);
  const perClip = await app.send({ type: "clip.setSpeaker", id: clipId, speaker: "soft" });
  check("a clip can sing in another", perClip.ok && (await clip())?.voice?.colour === "soft" && (await row())?.colour === "power", JSON.stringify([perClip, (await clip())?.voice?.colour]));
  await app.send({ type: "edit.undo" });
  check("and undo gives it the track's again", (await clip())?.voice === undefined);
  const unknown = await app.send({ type: "vocal.setSpeaker", trackId, speaker: "loud" });
  check("a colour it doesn't have is refused", !unknown.ok && (await row())?.colour === "power", unknown.error ?? "");
  await app.send({ type: "vocal.setVoice", trackId, path: voice });
  await waitFor(row, (x) => x?.name === "Test DiffSinger");

  // A folder of the wrong kind is refused with a reason, and the track keeps its voice.
  const wrong = await app.send({ type: "vocal.setVoice", trackId, path: vocoders });
  check("a folder that is no voice is refused", !wrong.ok && (wrong.error ?? "").length > 0, wrong.error ?? "");
  check("the track keeps its DiffSinger voice", (await row())?.name === "Test DiffSinger");

  // Saved songs remember the voice by its folder, as for UTAU voices (no project.json change).
  const song = (await state()).tracks.find((t) => t.id === trackId);
  check("the voice is kept by its folder", song?.vocal?.voice?.path === voice, song?.vocal?.voice?.path);
} finally {
  await app.send({ type: "vocal.setVocodersFolder", path: usersFolder });
  const back = (await app.send({ type: "vocal.vocodersFolder" })).folder ?? "";
  check("the user's vocoders folder is put back", back === usersFolder, `${JSON.stringify(back)} vs ${JSON.stringify(usersFolder)}`);
  await app.send({ type: "project.new", discardChanges: true });
}

app.close?.();
process.exit(failed ? 1 : 0);
