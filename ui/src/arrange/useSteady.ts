import { useRef, useState } from "react";

// eslint-disable-next-line @typescript-eslint/no-explicit-any
type Functions = Record<string, (...args: any[]) => unknown>;

/** The same functions for as long as the component lives, each doing what the last render's does:
    for a memoised child's event handlers. Not for what it calls while drawing, which may be old. */
export function useSteady<T extends Functions>(latest: T): T {
  const now = useRef(latest);
  now.current = latest;
  const [steady] = useState(() => Object.fromEntries(Object.keys(latest).map((name) => [name, (...args: unknown[]) => now.current[name](...args)])) as T);
  return steady;
}
