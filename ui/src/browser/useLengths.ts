import { useEffect, useState } from "react";
import { isConnected, send } from "../bridge/client";
import type { Row } from "./items";

/** Lengths read so far, by path and size (a file saved again at another length is read again). */
const known = new Map<string, number>();
const SETTLED_MS = 80;

/** How long the audio files among rows `first` to `last` are, in seconds: undefined until it is known,
    0 when it can't be. Only files in sight are read, once the list has stopped moving. */
export function useLengths(rows: Row[], first: number, last: number): (path: string) => number | undefined {
  const [turn, setTurn] = useState(0);
  const keys = new Map<string, string>();
  for (const row of rows.slice(first, last))
    if (row.row === "item" && row.item.type === "file" && row.item.kind === "audio") keys.set(row.item.path, `${row.item.path}|${row.detail}`);
  const wanted = [...keys].filter(([, key]) => !known.has(key));
  const asked = wanted.map(([, key]) => key).join("\n");

  useEffect(() => {
    if (!asked || !isConnected()) return;
    let gone = false;
    const timer = setTimeout(async () => {
      const reply = await send({ type: "browser.lengths", paths: wanted.map(([path]) => path) });
      if (!reply.ok) return;
      reply.seconds.forEach((s, i) => known.set(wanted[i][1], s));
      if (!gone) setTurn((n) => n + 1); // and asks again for any it left out
    }, SETTLED_MS);
    return () => {
      gone = true;
      clearTimeout(timer);
    };
  }, [asked, turn]); // `wanted` says the same as `asked`

  return (path) => known.get(keys.get(path) ?? "");
}
