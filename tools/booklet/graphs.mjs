// The booklet's drawn graphs, as SVG: what an effect does to a sound, how a note's loudness moves. Drawn
// from the maths where there is some (a compressor's curve, a filter's), so they show what really happens.

const INK = "#1c1b19", SOFT = "#77736b", LINE = "#d9d4c9", AMBER = "#c77700", FILL = "#f6e2bd", BLUE = "#2b62b8", PALE = "#cfdcf1";
const W = 640;

const svg = (height, body, label) => `<svg class="graph" viewBox="0 0 ${W} ${height}" role="img" aria-label="${label}">${body}</svg>`;
const text = (x, y, words, { size = 12, colour = SOFT, anchor = "middle", weight = 400 } = {}) =>
  `<text x="${x}" y="${y}" font-size="${size}" fill="${colour}" text-anchor="${anchor}" font-weight="${weight}">${words}</text>`;
const path = (d, { stroke = INK, width = 2, fill = "none", dash } = {}) =>
  `<path d="${d}" stroke="${stroke}" stroke-width="${width}" fill="${fill}" stroke-linejoin="round" stroke-linecap="round"${dash ? ` stroke-dasharray="${dash}"` : ""}/>`;
const line = (x1, y1, x2, y2, o = {}) => path(`M${x1} ${y1}L${x2} ${y2}`, { stroke: LINE, width: 1, ...o });
const box = (x, y, w, h, { fill = "#fff", stroke = LINE, r = 5 } = {}) => `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${r}" fill="${fill}" stroke="${stroke}"/>`;
const curve = (from, to, at, step = 2) => {
  let d = "";
  for (let x = from; x <= to; x += step) d += `${d ? "L" : "M"}${x.toFixed(1)} ${at(x).toFixed(1)}`;
  return d;
};
const arrow = (x1, y, x2, colour = SOFT) => path(`M${x1} ${y}H${x2 - 2}M${x2 - 7} ${y - 4}L${x2 - 1} ${y}L${x2 - 7} ${y + 4}`, { stroke: colour, width: 1.5 });

/** A sound's loudness over time drawn as bars round a middle line: `level(0..1)` is how loud. */
const wave = (x, y, w, h, level, { fill = INK, bars = 90 } = {}) =>
  Array.from({ length: bars }, (_, i) => {
    const t = (i + 0.5) / bars, l = Math.max(0.015, level(t) * (0.72 + 0.28 * Math.sin(i * 2.4) * Math.sin(i * 0.9)));
    return `<rect x="${(x + (i * w) / bars).toFixed(1)}" y="${(y - (l * h) / 2).toFixed(1)}" width="${((w / bars) * 0.62).toFixed(1)}" height="${(l * h).toFixed(1)}" rx="1" fill="${fill}"/>`;
  }).join("");
/** Four hits, each louder or quieter, that die away. */
const hits = (peaks) => (t) => {
  const i = Math.min(peaks.length - 1, Math.floor(t * peaks.length));
  return peaks[i] * Math.exp(-4.2 * (t * peaks.length - i));
};

export const graphs = {
  /** Where sounds sit from low to high, and what turning each part up or down does. */
  frequencies() {
    const x = (hz) => 30 + ((W - 60) * Math.log10(hz / 20)) / 3;
    const parts = [
      [20, 60, "Rumble", "feel, or cut it"], [60, 250, "Lows", "kick, bass, warmth"], [250, 1000, "Low mids", "body; too much is muddy"],
      [1000, 4000, "High mids", "words, attack"], [4000, 20000, "Highs", "air, cymbals, “s”"],
    ];
    const bars = parts.map(([a, b, name, what], i) => box(x(a) + 1, 14, x(b) - x(a) - 2, 50, { fill: i % 2 ? "#faf3e4" : FILL, stroke: "none", r: 3 })
      + text((x(a) + x(b)) / 2, 35, name, { colour: INK, weight: 650, size: 12.5 }) + text((x(a) + x(b)) / 2, 52, what, { size: 9.2 })).join("");
    const things = [["Kick", 50, 120], ["Bass", 45, 400], ["Voice", 120, 4000, true], ["Guitar, piano", 85, 5000], ["Hi-hat", 3500, 16000, true]];
    const rows = things.map(([name, a, b, left], i) => `<rect x="${x(a)}" y="${82 + i * 17}" width="${x(b) - x(a)}" height="9" rx="4.5" fill="${AMBER}" opacity="${0.55 + i * 0.09}"/>`
      + text(left ? x(a) - 6 : x(b) + 8, 90 + i * 17, name, { anchor: left ? "end" : "start", size: 11, colour: INK })).join("");
    const axis = [20, 60, 250, 1000, 4000, 20000].map((hz) => line(x(hz), 70, x(hz), 170) + text(x(hz), 185, hz < 1000 ? `${hz} Hz` : `${hz / 1000} kHz`, { size: 10.5 })).join("");
    return svg(192, bars + axis + rows, "Low to high: where instruments sit");
  },

  /** Three EQ moves that come up all the time, on one picture each. */
  eqMoves() {
    const one = (i, title, what, gain) => {
      const x0 = 10 + i * 212, w = 196, mid = 66;
      const d = curve(x0, x0 + w, (x) => mid - gain((x - x0) / w) * 34);
      return box(x0, 14, w, 104) + line(x0, mid, x0 + w, mid) + path(`${d}L${x0 + w} ${mid}L${x0} ${mid}Z`, { fill: FILL, stroke: "none" }) + path(d, { stroke: AMBER, width: 2.5 })
        + text(x0 + 4, 131, "low", { anchor: "start", size: 10 }) + text(x0 + w - 4, 131, "high", { anchor: "end", size: 10 })
        + text(x0 + w / 2, 151, title, { colour: INK, weight: 650, size: 12.5 }) + text(x0 + w / 2, 167, what, { size: 10.5 });
    };
    const bell = (at, width) => (t) => Math.exp(-(((t - at) / width) ** 2));
    return svg(174, one(0, "Cut the rumble", "voice: turn down below 100 Hz", (t) => -1.35 / (1 + Math.exp((t - 0.2) * 34)))
      + one(1, "Clear the mud", "a small dip near 300 Hz", (t) => -0.75 * bell(0.4, 0.1)(t))
      + one(2, "Add air", "a gentle lift above 8 kHz", (t) => 0.7 / (1 + Math.exp((0.8 - t) * 22))), "Three common EQ moves");
  },

  /** What goes in and what comes out of a compressor at 4 : 1. */
  compressor() {
    const threshold = 0.42, ratio = 4, peaks = [0.95, 0.5, 0.8, 0.35];
    const down = (l) => (l > threshold ? threshold + (l - threshold) / ratio : l);
    const part = (y, title, level, fill) => text(12, y - 44, title, { anchor: "start", colour: INK, weight: 650 }) + wave(12, y, 470, 92, level, { fill, bars: 110 })
      + line(12, y - threshold * 46, 482, y - threshold * 46, { stroke: AMBER, dash: "4 4", width: 1.5 });
    const loud = hits(peaks);
    return svg(268, part(62, "Before", loud, INK) + text(488, 62 - threshold * 46 + 4, "Threshold", { anchor: "start", colour: AMBER, weight: 600 })
      + text(488, 88, "What is louder is", { anchor: "start", size: 11 }) + text(488, 102, "turned down.", { anchor: "start", size: 11 })
      + part(152, "After, at 4 : 1", (t) => down(loud(t)), BLUE) + part(238, "Then the whole turned up (Output)", (t) => down(loud(t)) * 1.55, BLUE)
      + text(488, 238, "Quiet parts come up,", { anchor: "start", size: 11 }) + text(488, 252, "peaks stay safe.", { anchor: "start", size: 11 }), "A compressor before and after");
  },

  /** Attack and release: how soon it starts, how soon it lets go. */
  attackRelease() {
    const one = (x0, title, what, attack) => {
      const w = 290, y = 58;
      const level = (t) => (t < 0.12 || t > 0.62 ? 0.18 : 0.42 + 0.5 * Math.exp(-(t - 0.12) * attack));
      return wave(x0, y, w, 88, level, { bars: 64, fill: BLUE }) + text(x0 + w / 2, 124, title, { colour: INK, weight: 650, size: 12.5 }) + text(x0 + w / 2, 140, what, { size: 10.8 });
    };
    return svg(146, one(12, "Fast attack (about 1 ms)", "the hit itself is turned down: smooth, controlled", 90) + one(338, "Slow attack (about 30 ms)", "the hit gets through first: punchy", 16), "Fast and slow attack");
  },

  /** Attack, decay, sustain, release. */
  adsr() {
    const y = 122, pts = [[40, y], [130, 24], [240, 62], [440, 62], [580, y]];
    const d = pts.map(([a, b], i) => `${i ? "L" : "M"}${a} ${b}`).join("");
    const names = [[85, "Attack", "how fast it starts"], [185, "Decay", "falls to…"], [340, "Sustain", "…the level it holds"], [510, "Release", "fades after you let go"]];
    return svg(178, path(`${d}Z`, { fill: FILL, stroke: "none" }) + pts.slice(1, 4).map(([a]) => line(a, 16, a, y, { dash: "3 4" })).join("") + line(30, y, 610, y, { stroke: SOFT })
      + path(d, { stroke: AMBER, width: 3 }) + names.map(([a, n, what]) => text(a, 141, n, { colour: INK, weight: 650, size: 13 }) + text(a, 156, what, { size: 10.5 })).join("")
      + path("M40 170H440", { stroke: BLUE, width: 3 }) + text(448, 174, "key held down", { anchor: "start", size: 11, colour: BLUE }), "Attack, decay, sustain, release");
  },

  /** What the four settings make of a pad, a pluck and an organ. */
  shapes() {
    const one = (i, name, how, pts) => {
      const x0 = 10 + i * 212, y = 84;
      const d = pts.map(([a, b], n) => `${n ? "L" : "M"}${x0 + 10 + a * 176} ${y - b * 62}`).join("");
      return box(x0, 10, 196, 82) + path(`${d}Z`, { fill: PALE, stroke: "none" }) + path(d, { stroke: BLUE, width: 2.5 }) + text(x0 + 98, 110, name, { colour: INK, weight: 650, size: 12.5 }) + text(x0 + 98, 125, how, { size: 10.5 });
    };
    return svg(132, one(0, "Pluck", "no sustain, short decay", [[0, 0], [0.02, 1], [0.35, 0]]) + one(1, "Organ", "on, held, off", [[0, 0], [0.02, 0.9], [0.8, 0.9], [0.83, 0]])
      + one(2, "Pad", "slow attack, long release", [[0, 0], [0.38, 0.9], [0.66, 0.85], [1, 0]]), "Three shapes of a sound");
  },

  /** The four plain waves and what they are like. */
  waves() {
    const shape = [(p) => Math.sin(p * 2 * Math.PI), (p) => (p < 0.25 ? 4 * p : p < 0.75 ? 2 - 4 * p : 4 * p - 4), (p) => 1 - 2 * p, (p) => (p < 0.5 ? 1 : -1)];
    const names = [["Sine", "round, sub bass"], ["Triangle", "soft, flute"], ["Saw", "bright, strings"], ["Square", "hollow, games"]];
    return svg(118, shape.map((f, i) => {
      const x0 = 10 + i * 158, w = 144;
      return box(x0, 8, w, 66) + path(curve(x0 + 8, x0 + w - 8, (x) => 41 - f((((x - x0 - 8) / (w - 16)) * 2) % 1) * 22, 0.5), { stroke: AMBER, width: 2.2 })
        + text(x0 + w / 2, 93, names[i][0], { colour: INK, weight: 650, size: 12.5 }) + text(x0 + w / 2, 108, names[i][1], { size: 10.5 });
    }).join(""), "Sine, triangle, saw and square waves");
  },

  /** A low-pass filter open and nearly closed. */
  filter() {
    const response = (cut, q) => (x) => { const f = 10 ** (((x - 30) / 420) * 3) * 20, r = f / cut; return 92 - 58 * Math.min(1.45, 1 / Math.sqrt((1 - r * r) ** 2 + (r / q) ** 2)); };
    const open = curve(30, 450, response(5000, 0.75)), shut = curve(30, 450, response(500, 1.3));
    return svg(120, box(30, 4, 420, 90) + path(open, { stroke: SOFT, dash: "5 5" }) + path(`${shut}L450 92L30 92Z`, { fill: PALE, stroke: "none" }) + path(shut, { stroke: BLUE, width: 2.5 })
      + text(34, 110, "low", { anchor: "start", size: 10.5 }) + text(446, 110, "high", { anchor: "end", size: 10.5 })
      + text(466, 26, "Cutoff high (dashed):", { anchor: "start", size: 11, colour: INK }) + text(466, 41, "bright, all of it", { anchor: "start", size: 11 })
      + text(466, 66, "Cutoff low (blue):", { anchor: "start", size: 11, colour: INK }) + text(466, 81, "dark, only the lows", { anchor: "start", size: 11 }), "A low-pass filter");
  },

  /** A hit, its echoes and its reverb. */
  space() {
    const part = (y, title, body) => text(12, y - 30, title, { anchor: "start", colour: INK, weight: 650 }) + line(12, y + 22, 628, y + 22) + body;
    const bar = (x, y, h, fill) => `<rect x="${x}" y="${y + 22 - h}" width="9" height="${h}" rx="2" fill="${fill}"/>`;
    const delay = [0, 1, 2, 3, 4].map((i) => bar(150 + i * 92, 48, 46 * 0.58 ** i, i ? AMBER : INK)).join("");
    const reverb = bar(150, 128, 46, INK) + Array.from({ length: 90 }, (_, i) => `<rect x="${164 + i * 5}" y="${150 - 32 * Math.exp(-i / 24) * (0.7 + 0.3 * Math.sin(i * 5.1))}" width="3" height="${32 * Math.exp(-i / 24) * (0.7 + 0.3 * Math.sin(i * 5.1))}" fill="${AMBER}" opacity="0.8"/>`).join("");
    return svg(162, part(48, "Delay: echoes", delay) + text(200, 88, "one 1/4 note", { size: 10.5 }) + part(128, "Reverb: a room", reverb), "Delay and reverb after one hit");
  },

  /** A track's sound on its way: strip, send, bus, master. */
  route() {
    const b = (x, y, w, name, what, fill = "#fff") => box(x, y, w, 40, { fill, stroke: "#bdb6a8" }) + text(x + w / 2, y + (what ? 18 : 25), name, { colour: INK, weight: 650, size: 12 }) + (what ? text(x + w / 2, y + 31, what, { size: 9.5 }) : "");
    return svg(150, b(10, 16, 92, "Clip or voice", "the sound") + arrow(102, 36, 126) + b(126, 16, 92, "Effects", "top to bottom") + arrow(218, 36, 242) + b(242, 16, 92, "Fader, pan", "how loud, where") + arrow(334, 36, 500) + b(500, 16, 130, "Master", "all tracks together", FILL)
      + path("M288 56V112H346", { stroke: AMBER, width: 1.8 }) + path("M341 108L347 112L341 116", { stroke: AMBER, width: 1.8 }) + text(280, 92, "Send: a copy", { anchor: "end", colour: AMBER, weight: 600, size: 11.5 })
      + b(348, 92, 112, "Reverb bus", "one room for all", "#faf3e4") + path("M460 112H565V58", { stroke: AMBER, width: 1.8 }) + path("M561 64L565 58L569 64", { stroke: AMBER, width: 1.8 }), "The way through the mixer");
  },

  /** Tracks from left to right between the speakers. */
  pan() {
    const at = [["Keys", 0.2], ["Backing", 0.34], ["Kick · Bass · Voice", 0.5], ["Backing", 0.66], ["Strings", 0.8]];
    return svg(84, line(40, 30, 600, 30, { stroke: SOFT }) + at.map(([n, p]) => `<circle cx="${40 + p * 560}" cy="30" r="7" fill="${p === 0.5 ? AMBER : BLUE}"/>` + text(40 + p * 560, 54, n, { colour: INK, size: 11.5, weight: p === 0.5 ? 650 : 400 })).join("")
      + text(40, 74, "Left speaker", { anchor: "start", size: 10.5 }) + text(600, 74, "Right speaker", { anchor: "end", size: 10.5 }), "A mix from left to right");
  },

  /** Bars, beats and sixteenths. */
  time() {
    const x = (s) => 20 + s * 37.5;
    let body = "";
    for (let s = 0; s <= 16; s++) body += line(x(s), s % 4 ? 40 : 26, x(s), 78, { stroke: s % 16 === 0 ? INK : s % 4 ? LINE : SOFT, width: s % 16 === 0 ? 2 : 1 });
    for (let b = 0; b < 4; b++) body += text(x(b * 4) + 5, 36, `beat ${b + 1}`, { anchor: "start", colour: INK, size: 11.5, weight: 600 });
    return svg(100, body + box(x(4) + 1, 50, 35.5, 20, { fill: FILL, stroke: AMBER }) + text(x(4) + 19, 64, "1/16", { colour: AMBER, weight: 650, size: 11 }) + path(`M${x(0)} 12H${x(16)}`, { stroke: AMBER, width: 2 }) + text(x(8), 9, "one bar of 4/4", { colour: AMBER, weight: 600, size: 11.5 })
      + text(x(0), 95, "At 120 BPM a beat is half a second, and this bar two seconds.", { anchor: "start", size: 11 }), "A bar, its beats and sixteenths");
  },

  /** C major and A minor on the keyboard. */
  keys() {
    const white = ["C", "D", "E", "F", "G", "A", "B"], black = [0, 1, 3, 4, 5];
    const board = (x0, title, lit, root) => {
      const w = 36;
      return text(x0, 14, title, { anchor: "start", colour: INK, weight: 650, size: 12.5 }) + white.map((n, i) => box(x0 + i * w, 22, w, 80, { fill: lit.includes(n) ? (n === root ? AMBER : FILL) : "#fff", stroke: "#a9a294", r: 3 })
        + text(x0 + i * w + w / 2, 94, n, { colour: n === root ? "#fff" : INK, weight: 600 })).join("") + black.map((i) => `<rect x="${x0 + (i + 1) * w - 11}" y="22" width="22" height="46" rx="2" fill="${INK}"/>`).join("");
    };
    return svg(112, board(20, "The key of C major: the white keys", white, "C") + board(360, "A chord in it: C E G (take every other key)", ["C", "E", "G"], "C"), "C major on the keyboard");
  },

  /** Sixteen steps of a first beat. */
  beat() {
    const rows = [["Closed Hat", [0, 2, 4, 6, 8, 10, 12, 14]], ["Snare", [4, 12]], ["Kick", [0, 8, 10]]];
    return svg(122, rows.map(([name, on], r) => text(96, 38 + r * 27, name, { anchor: "end", colour: INK, size: 12 }) + Array.from({ length: 16 }, (_, i) =>
      box(106 + i * 32.5, 22 + r * 27, 29, 22, { fill: on.includes(i) ? AMBER : i % 8 < 4 ? "#f4f0e7" : "#fff", stroke: on.includes(i) ? AMBER : LINE, r: 4 })).join("")).join("")
      + Array.from({ length: 16 }, (_, i) => text(120.5 + i * 32.5, 14, i + 1, { size: 10, colour: i % 4 ? SOFT : INK, weight: i % 4 ? 400 : 700 })).join("")
      + text(106, 118, "The bold numbers are the beats: tap your foot on 1, 5, 9 and 13.", { anchor: "start", size: 11 }), "Kick, snare and hi-hat in sixteen steps");
  },

  /** Range, loop, and a take each time round. */
  takes() {
    const row = (y, name, parts) => text(76, y + 17, name, { anchor: "end", colour: INK, size: 12 }) + parts.map(([a, b, on]) => box(86 + a * 440, y, (b - a) * 440 - 2, 25, { fill: on ? FILL : "#f7f4ee", stroke: on ? AMBER : LINE }) + wave(92 + a * 440, y + 12.5, (b - a) * 440 - 14, 18, (t) => 0.55 + 0.4 * Math.sin(t * 9 + y), { bars: Math.round((b - a) * 70), fill: on ? AMBER : "#c9c3b6" })).join("");
    return svg(150, row(6, "Comp", [[0, 0.4, 1], [0.4, 0.72, 1], [0.72, 1, 1]]) + text(536, 23, "what you hear", { anchor: "start", size: 11 }) + line(86, 38, 526, 38, { dash: "3 4" })
      + row(46, "Take 3", [[0, 0.4, 0], [0.4, 0.72, 1], [0.72, 1, 0]]) + row(78, "Take 2", [[0, 0.72, 0], [0.72, 1, 1]]) + row(110, "Take 1", [[0, 0.4, 1], [0.4, 1, 0]]) + text(536, 95, "every try is kept", { anchor: "start", size: 11 }), "A comp made from three takes");
  },

  /** Notes, and the line a voice really sings. */
  pitch() {
    const n = (x, y, w, s) => box(x, y, w, 20, { fill: PALE, stroke: BLUE }) + text(x + 8, y + 14, s, { anchor: "start", colour: INK, weight: 650 });
    const glide = "M24 86H128C146 86 148 52 166 52H286C306 52 306 30 326 30H400" + Array.from({ length: 6 }, (_, i) => `q9 ${i % 2 ? 10 : -10} 18 0`).join("");
    return svg(118, n(24, 76, 122, "sa") + n(156, 42, 150, "ku") + n(316, 20, 200, "ra") + path(glide, { stroke: AMBER, width: 2.5 })
      + text(150, 112, "slide between notes", { size: 11, colour: AMBER }) + text(456, 62, "vibrato: the pitch swings", { size: 11, colour: AMBER }), "Notes and the pitch line");
  },

  /** A curve over time, with the fader it moves. */
  automation() {
    const pts = [[40, 96], [190, 96], [320, 40], [470, 40], [600, 104]];
    const d = pts.map(([a, b], i) => `${i ? "L" : "M"}${a} ${b}`).join("");
    return svg(140, box(40, 12, 560, 100) + path(d, { stroke: AMBER, width: 2.5 }) + pts.slice(1, 4).map(([a, b]) => `<circle cx="${a}" cy="${b}" r="5" fill="#fff" stroke="${AMBER}" stroke-width="2"/>`).join("")
      + text(115, 130, "verse: quiet", { size: 11 }) + text(255, 130, "build up", { size: 11 }) + text(395, 130, "chorus: loud", { size: 11 }) + text(535, 130, "fade out", { size: 11 }) + text(46, 26, "Volume", { anchor: "start", colour: INK, weight: 650 }), "A volume curve over a song");
  },
};
