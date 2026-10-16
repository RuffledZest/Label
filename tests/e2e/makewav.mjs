// Writes small 48 kHz 16-bit stereo test WAVs into the given folder.
import fs from "node:fs";
import path from "node:path";

function wav(file, seconds, fn) {
  const rate = 48000, n = Math.round(seconds * rate), ch = 2;
  const buf = Buffer.alloc(44 + n * ch * 2);
  buf.write("RIFF", 0); buf.writeUInt32LE(36 + n * ch * 2, 4); buf.write("WAVE", 8);
  buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(ch, 22);
  buf.writeUInt32LE(rate, 24); buf.writeUInt32LE(rate * ch * 2, 28); buf.writeUInt16LE(ch * 2, 32); buf.writeUInt16LE(16, 34);
  buf.write("data", 36); buf.writeUInt32LE(n * ch * 2, 40);
  for (let i = 0; i < n; i++) {
    const v = Math.max(-1, Math.min(1, fn(i / rate)));
    for (let c = 0; c < ch; c++) buf.writeInt16LE(Math.round(v * 32767), 44 + (i * ch + c) * 2);
  }
  fs.writeFileSync(file, buf);
}

const dir = process.argv[2];
fs.mkdirSync(dir, { recursive: true });
// "Drums": a decaying 60 Hz thump every half second (120 BPM).
wav(path.join(dir, "Drums.wav"), 4, (t) => { const p = t % 0.5; return 0.8 * Math.exp(-p * 18) * Math.sin(2 * Math.PI * 60 * p); });
// "Chord": A minor triad at -12 dBFS with a slow fade.
wav(path.join(dir, "Chord.wav"), 6, (t) => 0.25 * (1 - t / 6) * [220, 261.63, 329.63].reduce((s, f) => s + Math.sin(2 * Math.PI * f * t) / 3, 0));
console.log("wrote", fs.readdirSync(dir));
