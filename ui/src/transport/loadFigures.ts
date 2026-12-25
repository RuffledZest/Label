// The status bar's audio load: what the engine's figures (audio.stats) say to someone playing a song.

/** The figures it uses: the callback's share of its time, and gaps in the sound, counted since some reset. */
export type LoadFigures = { cpu: number; slowBlocks: number; driverDropouts: number | null };

export type LoadView = {
  /** 0 to 100. */
  percent: number;
  /** Gaps in the sound since playback last started. */
  dropouts: number;
  /** ok; high: little room left; late: there were gaps. */
  state: "ok" | "high" | "late";
};

const HIGH = 80;
const gapsIn = (f: LoadFigures) => f.slowBlocks + Math.max(0, f.driverDropouts ?? 0);

/** Counts from here on (playback started). Until its first figures, `from` isn't known. */
export type LoadCount = { from: number | null };
export const startCount = (): LoadCount => ({ from: null });

/** The next figures: what to show, and the count to go on with. */
export function readLoad(count: LoadCount, figures: LoadFigures): { count: LoadCount; view: LoadView } {
  const gaps = gapsIn(figures);
  // The first figures, or the engine's own count began again.
  const from = count.from === null || gaps < count.from ? gaps : count.from;
  const percent = Math.min(100, Math.max(0, Math.round(figures.cpu * 100)));
  const dropouts = gaps - from;
  return { count: { from }, view: { percent, dropouts, state: dropouts > 0 ? "late" : percent >= HIGH ? "high" : "ok" } };
}

// ---- Per plugin (LoadPanel) --------------------------------------------------------------------

type Loaded = { id: string; load: number };

/** The plugins, heaviest first. Loads flicker, so one only passes the one above it when it is clearly
    heavier (a fifth more, and half a percent of the time): rows stay put to be read and clicked. */
export function rankLoads<T extends Loaded>(before: Loaded[], now: T[]): T[] {
  const place = new Map(before.map((p, i) => [p.id, i]));
  const byLoad = (a: T, b: T) => b.load - a.load;
  if (!now.some((p) => place.has(p.id))) return [...now].sort(byLoad);
  const out = now.filter((p) => place.has(p.id)).sort((a, b) => place.get(a.id)! - place.get(b.id)!);
  for (let i = 1; i < out.length; i++)
    for (let k = i; k > 0 && out[k].load > out[k - 1].load * 1.2 && out[k].load > out[k - 1].load + 0.005; k--) [out[k - 1], out[k]] = [out[k], out[k - 1]];
  for (const p of now.filter((x) => !place.has(x.id)).sort(byLoad)) {
    const at = out.findIndex((x) => x.load < p.load);
    out.splice(at < 0 ? out.length : at, 0, p);
  }
  return out;
}

/** "12%", "3.4%", "<0.1%". */
export function shownLoad(load: number): string {
  const percent = Math.max(0, load) * 100;
  if (percent < 0.05) return percent === 0 ? "0%" : "<0.1%";
  return percent >= 10 ? `${Math.round(percent)}%` : `${percent.toFixed(1)}%`;
}

/** "5.3 ms", or a dash for a plugin that adds no delay. */
export const shownLatency = (ms: number) => (ms < 0.05 ? "–" : `${ms >= 100 ? Math.round(ms) : ms.toFixed(1)} ms`);
