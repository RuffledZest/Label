// Song markers (arranging step 3): the parts the marker lane, the keys and the tests share.
import type { Marker, MarkerColour } from "../bridge/protocol";

/** The colours a marker can have, in the order the picker shows them ("" = the default). */
export const MARKER_COLOURS: { id: MarkerColour; name: string }[] = [
  { id: "", name: "Grey" },
  { id: "red", name: "Red" },
  { id: "orange", name: "Orange" },
  { id: "yellow", name: "Yellow" },
  { id: "green", name: "Green" },
  { id: "teal", name: "Teal" },
  { id: "blue", name: "Blue" },
  { id: "purple", name: "Purple" },
  { id: "pink", name: "Pink" },
];

/** A section (a marker to the next one) moved one place: earlier goes before the previous marker;
    later goes after the next section (before the marker after next, or "" for the end). Absent
    where it can't go. */
export function sectionMoves(markers: Marker[], index: number): { earlier?: string; later?: string } {
  return {
    earlier: index > 0 ? markers[index - 1].id : undefined,
    later: index >= 0 && index < markers.length - 1 ? (markers[index + 2]?.id ?? "") : undefined,
  };
}

/** The marker to jump to from a time: the next one after it, or the previous one before it (a few
    milliseconds away at least, so pressing again goes on to the one after). */
export function markerFrom(markers: Marker[], seconds: number, direction: 1 | -1): Marker | undefined {
  const slack = 0.005;
  return direction > 0 ? markers.find((m) => m.time > seconds + slack) : [...markers].reverse().find((m) => m.time < seconds - slack);
}
