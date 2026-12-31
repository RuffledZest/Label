/** Where the song was, tick by tick: what the ear hears now left Label a little while ago. */
export type Moment = { position: number; at: number };

/** Adds a tick, and drops what is older than any delay can reach. `restart`: the song just started, or the
    user moved the playhead, so what came before isn't on its way to the ear any more. */
export function remember(past: Moment[], now: Moment, delayMs: number, restart: boolean): Moment[] {
  if (restart || delayMs <= 0) return [now];
  const reach = now.at - delayMs;
  // The newest one the ear has reached is still needed, those before it aren't.
  let first = 0;
  while (first + 1 < past.length && past[first + 1].at <= reach) first++;
  return [...past.slice(first), now];
}

/** Where the song is for the ear, `delayMs` behind. Until the first sound has arrived it stays where it began. */
export function heardAt(past: Moment[], delayMs: number, now: number): number {
  const then = now - delayMs;
  for (let i = past.length - 1; i >= 0; i--) if (past[i].at <= then) return past[i].position + (then - past[i].at) / 1000;
  return past[0].position;
}

/** Nothing has reached the ear yet since the song started: the playhead waits. */
export const isWaiting = (past: Moment[], delayMs: number, now: number): boolean => delayMs > 0 && past[0].at > now - delayMs;
