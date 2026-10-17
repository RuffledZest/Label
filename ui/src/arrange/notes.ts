import type { Note } from "../bridge/protocol";

/**
 * Draws a MIDI clip's notes as small bars, pitch bottom to top, scaled to the
 * clip's pitch range (at least an octave, so a single note isn't a full-height block).
 * With `lyrics` (vocal clips), each note's lyric is written above it where it fits.
 */
export function drawNotes(
  canvas: HTMLCanvasElement,
  notes: Note[],
  o: { secondsPerBeat: number; pxPerSecond: number; offset: number; fromPx: number; lyrics?: boolean },
) {
  const dpr = window.devicePixelRatio || 1;
  const width = Math.max(1, Math.round(canvas.clientWidth * dpr));
  const height = Math.max(1, Math.round(canvas.clientHeight * dpr));
  if (canvas.width !== width) canvas.width = width;
  if (canvas.height !== height) canvas.height = height;

  const ctx = canvas.getContext("2d");
  if (!ctx) return;
  ctx.clearRect(0, 0, width, height);
  if (notes.length === 0) return;

  let lo = 127;
  let hi = 0;
  for (const n of notes) {
    lo = Math.min(lo, n.pitch);
    hi = Math.max(hi, n.pitch);
  }
  const spare = Math.max(0, 12 - (hi - lo));
  lo -= Math.floor(spare / 2);
  hi += Math.ceil(spare / 2);

  const rows = hi - lo + 1;
  const rowHeight = height / rows;
  const barHeight = Math.max(dpr, Math.min(rowHeight - dpr, 4 * dpr));
  const pxPerBeat = o.secondsPerBeat * o.pxPerSecond * dpr;

  ctx.fillStyle = "rgb(255 255 255 / 0.8)";
  ctx.font = `${10 * dpr}px system-ui, sans-serif`;
  ctx.textBaseline = "bottom";
  for (const n of notes) {
    // Position within the clip: beats from the content start, minus the trimmed-off part.
    const x = (n.start * o.secondsPerBeat - o.offset) * o.pxPerSecond * dpr - o.fromPx * dpr;
    const w = Math.max(dpr, n.length * pxPerBeat - dpr);
    if (x + w < 0 || x > width) continue;
    const y = (hi - n.pitch) * rowHeight + (rowHeight - barHeight) / 2;
    ctx.fillRect(x, y, w, barHeight);
    if (o.lyrics && n.lyric && w > 10 * dpr) {
      ctx.save();
      ctx.beginPath();
      ctx.rect(x, 0, w, height);
      ctx.clip();
      ctx.fillText(n.lyric, x + dpr, Math.max(11 * dpr, y - dpr));
      ctx.restore();
    }
  }
}
