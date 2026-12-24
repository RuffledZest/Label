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
