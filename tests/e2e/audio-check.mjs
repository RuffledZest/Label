// Reads WAV files and measures what was sung, for tests that check a bounce from outside Label
// (reaper-test.mjs): is there sound, and is each note sung at its pitch.
import fs from "node:fs";

/** A WAV file as mono float samples (channels averaged). PCM 16/24/32 and float 32. */
export function readWav(file) {
  const b = fs.readFileSync(file);
  if (b.toString("ascii", 0, 4) !== "RIFF" || b.toString("ascii", 8, 12) !== "WAVE") throw new Error(`${file} isn't a WAV file`);
  let fmt = null, data = null;
  for (let at = 12; at + 8 <= b.length; ) {
    const id = b.toString("ascii", at, at + 4), size = b.readUInt32LE(at + 4);
    if (id === "fmt ") fmt = { format: b.readUInt16LE(at + 8), channels: b.readUInt16LE(at + 10), rate: b.readUInt32LE(at + 12), bits: b.readUInt16LE(at + 22),
                              sub: size >= 26 ? b.readUInt16LE(at + 32) : 0 };
    if (id === "data") data = { at: at + 8, size: Math.min(size, b.length - at - 8) };
    at += 8 + size + (size & 1);
  }
  if (!fmt || !data) throw new Error(`${file} has no fmt or data chunk`);
  const format = fmt.format === 0xfffe ? fmt.sub : fmt.format;
  const bytes = fmt.bits / 8, frame = bytes * fmt.channels, frames = Math.floor(data.size / frame);
  const read = format === 3 && fmt.bits === 32 ? (o) => b.readFloatLE(o)
    : fmt.bits === 16 ? (o) => b.readInt16LE(o) / 32768
    : fmt.bits === 24 ? (o) => b.readIntLE(o, 3) / 8388608
    : fmt.bits === 32 ? (o) => b.readInt32LE(o) / 2147483648
    : null;
  if (!read) throw new Error(`${file}: unsupported WAV (${format}, ${fmt.bits} bits)`);
  const samples = new Float32Array(frames);
  for (let i = 0; i < frames; i++) {
    let sum = 0;
    for (let c = 0; c < fmt.channels; c++) sum += read(data.at + i * frame + c * bytes);
    samples[i] = sum / fmt.channels;
  }
  return { samples, rate: fmt.rate, channels: fmt.channels, bits: fmt.bits };
}

export function peak(samples, from = 0, to = samples.length) {
  let p = 0;
  for (let i = Math.max(0, from); i < Math.min(to, samples.length); i++) p = Math.max(p, Math.abs(samples[i]));
  return p;
}

/** In-place radix-2 FFT (re, im: Float64Array of a power-of-two length). */
function fft(re, im) {
  const n = re.length;
  for (let i = 1, j = 0; i < n; i++) {
    let bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { [re[i], re[j]] = [re[j], re[i]]; [im[i], im[j]] = [im[j], im[i]]; }
  }
  for (let len = 2; len <= n; len <<= 1) {
    const angle = (-2 * Math.PI) / len, wr = Math.cos(angle), wi = Math.sin(angle);
    for (let i = 0; i < n; i += len) {
      let cr = 1, ci = 0;
      for (let k = 0; k < len / 2; k++) {
        const a = i + k, b = a + len / 2;
        const tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
        re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
        [cr, ci] = [cr * wr - ci * wi, cr * wi + ci * wr];
      }
    }
  }
}

/**
 * The pitch (Hz) of the sound starting at `start`, by harmonic sum: of the candidate fundamentals
 * from `lowHz` to `highHz`, the one whose first 7 harmonics carry the most energy. Unlike YIN (tried
 * first), it isn't fooled by a strong second harmonic (octave errors) or by an "i" vowel's formants
 * on a real voice (Teto, checked against the spectrum by hand). 0 when the window is silent.
 */
export function harmonicPitch(samples, start, rate, lowHz, highHz, size = 8192, padded = 32768) {
  if (start < 0 || start + size > samples.length) return 0;
  const re = new Float64Array(padded), im = new Float64Array(padded);
  let energy = 0;
  for (let i = 0; i < size; i++) {
    const w = 0.5 - 0.5 * Math.cos((2 * Math.PI * i) / (size - 1));
    re[i] = samples[start + i] * w;
    energy += re[i] * re[i];
  }
  if (energy < 1e-6) return 0;
  fft(re, im);
  const mag = new Float64Array(padded / 2);
  for (let k = 0; k < mag.length; k++) mag[k] = Math.hypot(re[k], im[k]);
  const binHz = rate / padded;
  const at = (hz) => {
    const x = hz / binHz, k = Math.floor(x);
    return k + 1 < mag.length ? mag[k] + (mag[k + 1] - mag[k]) * (x - k) : 0;
  };
  let best = 0, bestScore = -1;
  for (let c = 0, steps = 2000; c <= steps; c++) {
    const hz = lowHz * (highHz / lowHz) ** (c / steps);
    let score = 0;
    for (let h = 1; h <= 7; h++) score += at(hz * h);
    if (score > bestScore) { bestScore = score; best = hz; }
  }
  return best;
}

const median = (xs) => {
  const s = [...xs].sort((x, y) => x - y);
  return s.length ? s[Math.floor(s.length / 2)] : 0;
};

/**
 * The sung pitch of each note: the median of a few harmonic-sum measurements over the middle of the
 * note, compared with the note's own pitch. Candidates span half to a bit over twice the note's
 * pitch, so an octave either way would be found, not hidden. `notes`: [{ start, end (s), pitch }].
 */
export function notePitches({ samples, rate }, notes) {
  const size = 8192;
  return notes.map((n) => {
    const want = 440 * 2 ** ((n.pitch - 69) / 12);
    const mid = (n.start + n.end) / 2, length = n.end - n.start;
    const span = Math.max(0, length * 0.5 - size / rate);
    const found = [-0.5, 0, 0.5]
      .map((f) => harmonicPitch(samples, Math.round((mid + f * span) * rate - size / 2), rate, want * 0.45, want * 2.3, size))
      .filter((hz) => hz > 0);
    const hz = median(found);
    return { ...n, hz, cents: hz > 0 ? 1200 * Math.log2(hz / want) : null };
  });
}
