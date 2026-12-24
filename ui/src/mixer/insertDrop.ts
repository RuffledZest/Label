/** Where an insert dragged in the mixer lands (mixing step 2a). Pure, so it's tested without a page. */

/** One slot as laid out on screen. */
export type SlotBox = { id: string; top: number; bottom: number; /** The instrument or a MIDI effect: it keeps its place. */ instrument?: boolean };

/** One strip's inserts section as laid out on screen. Master isn't one: its chain isn't a track's. */
export type StripBox = { target: string; left: number; right: number; top: number; bottom: number; slots: SlotBox[] };

/** A place to drop: the strip, the index among its slots counted without the dragged one (as
    plugin.move takes it), where to draw the line, and whether that's where the insert already is. */
export type InsertDrop = { target: string; index: number; lineY: number; left: number; right: number; unchanged: boolean };

/** Space above and below a strip's inserts that still counts as over them. */
const SLACK = 16;

export function insertDropTarget(strips: StripBox[], x: number, y: number, draggedId: string, from: string): InsertDrop | null {
  const strip = strips.find((s) => x >= s.left && x < s.right && y >= s.top - SLACK && y <= s.bottom + SLACK);
  if (!strip) return null;

  const others = strip.slots.filter((s) => s.id !== draggedId);
  // The instrument is the track's sound: nothing goes above it but effects on its notes, which stay there.
  const first = others.filter((s) => s.instrument).length;

  let index = others.length;
  for (let i = 0; i < others.length; i++) {
    if (y < (others[i].top + others[i].bottom) / 2) {
      index = i;
      break;
    }
  }
  index = Math.max(first, index);

  const lineY = index < others.length ? others[index].top : others.length ? others[others.length - 1].bottom : strip.top;
  const at = strip.slots.findIndex((s) => s.id === draggedId);
  return { target: strip.target, index, lineY, left: strip.left, right: strip.right, unchanged: strip.target === from && at === index };
}
