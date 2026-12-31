/** How far ahead a playhead's motion is handed to the browser, and in what steps (a tempo change bends it). */
const AHEAD_S = 10;
const STEP_S = 0.25;
/** The engine's ticks arrive a little unevenly: a difference this small isn't worth a jump. */
const TOLERANCE_S = 0.02;

export type Motion = {
  /** The song position it started from, in seconds, and when (performance.now()). */
  from: number;
  at: number;
  /** Where the line is every STEP_S from then. */
  path: number[];
};

/** The places the playhead passes in the next seconds, STEP_S apart. The path ends where the line jumps
    (a repeating clip's next pass in the note editor), carrying straight on for the step the jump is in. */
export function pathFrom(position: number, xOf: (seconds: number) => number): number[] {
  const path = [xOf(position)];
  let stride = Math.max(0, (xOf(position + 0.001) - path[0]) * STEP_S * 1000);
  while (path.length <= AHEAD_S / STEP_S) {
    const last = path[path.length - 1];
    const next = xOf(position + path.length * STEP_S);
    if (next < last || next - last > stride * 4 + 4) return [...path, last + stride];
    stride = next - last;
    path.push(next);
  }
  return path;
}

/** Whether the motion must start again: the song is elsewhere (a seek, a loop's end), the line is (its
    clip's next pass), or the path soon runs out. */
export function mustRestart({ from, at, path }: Motion, position: number, x: number, now: number): boolean {
  const gone = (now - at) / 1000;
  const length = (path.length - 1) * STEP_S;
  if (Math.abs(from + gone - position) > TOLERANCE_S || gone > length - Math.min(1, length / 5)) return true;
  const step = Math.floor(gone / STEP_S);
  const stride = path[step + 1] - path[step];
  const shown = path[step] + stride * (gone / STEP_S - step);
  return Math.abs(shown - x) > 3 + (Math.abs(stride) / STEP_S) * TOLERANCE_S;
}

type Transport = {
  get(): { playing: boolean };
  positionNow(): number;
  /** Playing, but nothing heard yet: the line waits where it is. */
  waiting?(): boolean;
  subscribe(fn: () => void): () => void;
};

/**
 * Keeps a playhead line where the song is, and calls `follow` with its x some 30 times a second while
 * playing (`stopped`, while not). The browser's compositor moves the line between the engine's ticks: moving it from here on
 * every frame made the browser sort the whole window into layers anew each time. Returns the function
 * that stops it.
 */
export function movePlayhead(line: HTMLElement, transport: Transport, xOf: (seconds: number) => number, follow: (x: number) => void, stopped?: (x: number) => void) {
  let motion: Motion | null = null;
  let animation: Animation | null = null;
  const at = (x: number) => `translateX(${x}px)`;

  const stop = () => {
    animation?.cancel();
    animation = null;
    motion = null;
  };

  const update = () => {
    const position = transport.positionNow();
    const x = xOf(position);
    if (!transport.get().playing) {
      line.style.transform = at(x);
      stop();
      stopped?.(x);
      return;
    }
    if (transport.waiting?.()) {
      line.style.transform = at(x);
      stop();
      return follow(x);
    }
    const now = performance.now();
    if (!motion || mustRestart(motion, position, x, now)) {
      line.style.transform = at(x);
      const path = pathFrom(position, xOf);
      const next = line.animate(path.map((x) => ({ transform: at(x) })), { duration: (path.length - 1) * STEP_S * 1000, fill: "both" });
      next.startTime = now;
      animation?.cancel();
      animation = next;
      motion = { from: position, at: now, path };
    }
    follow(x);
  };

  update();
  const off = transport.subscribe(update);
  return () => {
    off();
    stop();
  };
}
