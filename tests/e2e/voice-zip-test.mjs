// A voice installed from its ZIP, made as Japanese Windows makes them (names in Shift-JIS), and it sings.
// Uses the test voice that vocal-test makes.
import { fileURLToPath } from "node:url";
import fs from "node:fs";
import path from "node:path";
import zlib from "node:zlib";
import { connect, shot, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const voice = path.join(here, ".work", "voice", "Label Test Voice");
const folder = path.join(here, ".work", "voice-zip");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 20000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await fn()) return true;
  return false;
};

// Shift-JIS bytes for a name: Node only decodes it, so look every two-byte character up.
const table = new Map();
for (let a = 0x81; a <= 0xef; a++) for (let b = 0x40; b <= 0xfc; b++) {
  const c = new TextDecoder("shift_jis").decode(Uint8Array.of(a, b));
  if (c.length === 1 && c !== "\ufffd" && !table.has(c)) table.set(c, [a, b]);
}
const sjis = (s) => Buffer.from([...s].flatMap((c) => (c.charCodeAt(0) < 128 ? [c.charCodeAt(0)] : table.get(c))));

const zipOf = (files) => {
  const parts = [], list = [];
  let at = 0;
  for (const [name, data] of files) {
    const n = sjis(name), packed = zlib.deflateRawSync(data), common = Buffer.alloc(26);
    common.writeUInt16LE(20, 0); common.writeUInt16LE(8, 4); common.writeUInt32LE(zlib.crc32(data), 10);
    common.writeUInt32LE(packed.length, 14); common.writeUInt32LE(data.length, 18); common.writeUInt16LE(n.length, 22);
    const end = Buffer.alloc(14); end.writeUInt32LE(at, 10);
    const local = Buffer.concat([Buffer.from("PK\x03\x04"), common, n, packed]);
    list.push(Buffer.concat([Buffer.from("PK\x01\x02"), Buffer.from([20, 0]), common, end, n]));
    parts.push(local); at += local.length;
  }
  const names = Buffer.concat(list), tail = Buffer.alloc(18);
  tail.writeUInt16LE(files.length, 4); tail.writeUInt16LE(files.length, 6); tail.writeUInt32LE(names.length, 8); tail.writeUInt32LE(at, 12);
  return Buffer.concat([...parts, names, Buffer.from("PK\x05\x06"), tail]);
};

fs.rmSync(folder, { recursive: true, force: true });
fs.mkdirSync(folder, { recursive: true });
const files = fs.readdirSync(voice, { recursive: true, withFileTypes: true }).filter((f) => f.isFile())
  .map((f) => path.join(f.parentPath, f.name)).map((f) => ["歌声/" + path.relative(voice, f).replaceAll("\\", "/"), fs.readFileSync(f)]);
// Its picture: a 32 x 32 PNG, two colours, named in character.txt.
const chunk = (type, data) => {
  const body = Buffer.concat([Buffer.from(type), data]), size = Buffer.alloc(4), crc = Buffer.alloc(4);
  size.writeUInt32BE(data.length); crc.writeUInt32BE(zlib.crc32(body));
  return Buffer.concat([size, body, crc]);
};
const rows = Buffer.concat(Array.from({ length: 32 }, (_, y) => Buffer.from([0, ...Array.from({ length: 32 }, (_, x) => ((x - 16) ** 2 + (y - 14) ** 2 < 90 ? [255, 224, 200] : [214, 84, 120])).flat()])));
const icon = Buffer.concat([Buffer.from("\x89PNG\r\n\x1a\n", "latin1"), chunk("IHDR", Buffer.from([0, 0, 0, 32, 0, 0, 0, 32, 8, 2, 0, 0, 0])), chunk("IDAT", zlib.deflateSync(rows)), chunk("IEND", Buffer.alloc(0))]);
const about = files.find(([name]) => name.endsWith("/character.txt"));
if (about) about[1] = Buffer.concat([about[1], Buffer.from("\r\nimage=icon.png\r\n")]);
else files.push(["歌声/character.txt", Buffer.from("name=Label Test Voice\r\nimage=icon.png\r\n")]);
files.push(["歌声/icon.png", icon]);
const zip = path.join(folder, "Voice.zip"), voices = path.join(folder, "Voices");
fs.writeFileSync(zip, zipOf(files));

await app.send({ type: "project.new", discardChanges: true });
const { id } = await app.send({ type: "track.add", kind: "vocal" });
const r = await app.send({ type: "vocal.setVoice", trackId: id, path: zip, folder: voices });
check("the voice is installed and chosen", r.ok && r.name === "Label Test Voice" && r.installed === path.join(voices, "歌声"), JSON.stringify(r));
const there = fs.existsSync(path.join(voices, "歌声")) ? fs.readdirSync(path.join(voices, "歌声"), { recursive: true }).length : 0;
check("with every file under its own name", files.every(([name]) => fs.existsSync(path.join(voices, name))), `${there} files`);

const shown = (where) => app.evaluate(`document.querySelector('${where} img.voice-picture')?.naturalWidth ?? 0`);
check("its picture is beside its name on the track", await waitFor(async () => (await shown(".track-voice-name")) === 32, 5000), `${await shown(".track-voice-name")}`);

const clip = await app.send({ type: "clip.addMidi", trackId: id, start: 0, length: 2 });
await app.send({ type: "clip.setNotes", id: clip.id, action: "Notes", notes: [{ pitch: 60, start: 0, length: 2, velocity: 100, lyric: "か" }] });
const track = async () => (await state()).tracks.find((x) => x.id === id);
const sung = await waitFor(async () => ((await track()).vocal?.voice?.error ?? null) === null && !(await track()).vocal?.rendering);
const wav = path.join(folder, "Sung.wav");
const out = await app.send({ type: "project.export", format: "wav", bitDepth: 16, sampleRate: 48000, path: wav });
let peak = 0;
if (out.ok) {
  const b = fs.readFileSync(wav); // 16-bit
  for (let i = b.indexOf("data") + 8; i + 2 <= b.length; i += 2) peak = Math.max(peak, Math.abs(b.readInt16LE(i)) / 32768);
}
check("and it sings", sung && out.ok && peak > 0.02, `${out.error ?? ""} ${peak.toFixed(3)}`);

// A voice's folder dropped below the tracks: a new vocal track that sings with it.
const before = (await state()).tracks.length;
const drop = { x: 700, y: 420, data: { items: [], files: [path.join(voices, "歌声")], dragOperationsMask: 1 } };
for (const type of ["dragEnter", "dragOver", "drop"]) await app.call("Input.dispatchDragEvent", { type, ...drop });
const dropped = await waitFor(async () => (await state()).tracks.length === before + 1 && (await state()).tracks.at(-1).vocal?.voice?.name === "Label Test Voice", 5000);
check("a voice's folder dropped on the window gets a new vocal track", dropped, JSON.stringify((await state()).tracks.map((x) => [x.name, x.vocal?.voice?.path])));

const other = path.join(folder, "Photos.zip");
fs.writeFileSync(other, zipOf([["a.jpg", Buffer.from("a")]]));
const refused = await app.send({ type: "vocal.setVoice", trackId: id, path: other, folder: voices });
check("another ZIP is refused with a reason", !refused.ok && /no voice in it/.test(refused.error), refused.error);

const at = await app.evaluate(`JSON.stringify(document.querySelector('.track-voice-name, .track-voice-choose')?.closest('button').getBoundingClientRect() ?? null)`).then(JSON.parse);
for (const type of ["mousePressed", "mouseReleased"]) await app.call("Input.dispatchMouseEvent", { type, x: at.left + 6, y: at.top + at.height / 2, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount: 1 });
const items = () => app.evaluate(`[...document.querySelectorAll('.menu-list .menu-label')].map((x) => x.textContent).join('|')`);
await waitFor(async () => (await items()).length > 0, 5000);
check("the track's voice list offers it", /Choose voice folder…\|Install voice from ZIP…/.test(await items()), await items());
const pictures = JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll('.menu-list [role=menuitemradio]')].map((x) => x.querySelector('.voice-picture')?.tagName ?? null))`));
check("and in the list, where a voice without one has its first letter", pictures.length > 0 && pictures.includes("IMG") && !pictures.includes(null), pictures.join(","));
await shot(app, "voice-list");
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await app.send({ type: "project.new", discardChanges: true });
app.close();
