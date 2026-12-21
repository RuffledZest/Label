/** The first level from 0 to max at which `fits(level)` is true, or max if none is. `fits` is
    called in order and last with the level returned, so what it set stays set. */
export function firstFit(max: number, fits: (level: number) => boolean): number {
  let level = 0;
  while (!fits(level) && level < max) level++;
  return level;
}
