import type { SamplerSound } from "../bridge/protocol";

/** Which part of the recording the sampler plays, and its loop. No React here: tests/ui/region.test.ts. */

export type Handle = "start" | "end" | "loopStart" | "loopEnd";
type Region = Pick<SamplerSound, "length" | "start" | "end" | "loop" | "loopStart" | "loopEnd" | "oneShot">;

/** The least between two handles, as the engine keeps it. */
const SHORTEST = 0.005;

/** Where each handle is, in seconds (an end kept as 0 is "as far as it goes"). */
export function handlesOf(r: Region): Record<Handle, number> {
  const end = r.end > 0 ? r.end : r.length;
  const loopEnd = r.loopEnd > 0 ? Math.min(r.loopEnd, end) : end;
  return { start: r.start, end, loopStart: Math.min(Math.max(r.loopStart, r.start), loopEnd), loopEnd };
}

/** How far a handle can go: never past its partner, and the ends stay outside a loop that is on. */
export function limitsOf(r: Region, handle: Handle): [number, number] {
  const at = handlesOf(r);
  const loops = r.loop && !r.oneShot;
  // A loop that follows an end of the part goes along with it.
  const loopFrom = loops && r.loopStart > r.start ? at.loopStart : null;
  const loopTo = loops && r.loopEnd > 0 ? at.loopEnd : null;
  const limits: Record<Handle, [number, number]> = {
    start: [0, loopFrom ?? (loopTo ?? at.end) - SHORTEST],
    end: [loopTo ?? (loopFrom ?? at.start) + SHORTEST, r.length],
    loopStart: [at.start, at.loopEnd - SHORTEST],
    loopEnd: [at.loopStart + SHORTEST, at.end],
  };
  const [low, high] = limits[handle];
  return [low, Math.max(low, high)];
}

export function placed(r: Region, handle: Handle, seconds: number): number {
  const [low, high] = limitsOf(r, handle);
  return Math.min(high, Math.max(low, seconds));
}
