/** Where an effect dragged along the effects panel lands. Pure, so it's tested without a page. */

/** One effect's card as laid out on screen, left to right. */
export type CardBox = { id: string; left: number; right: number; /** The instrument or a MIDI effect: it keeps its place. */ instrument?: boolean };

/** The index among the cards counted without the dragged one (as plugin.move takes it), where to
    draw the line, and whether the effect is there already. */
export type EffectDrop = { index: number; lineX: number; unchanged: boolean };

export function effectDropTarget(cards: CardBox[], x: number, draggedId: string): EffectDrop {
  const others = cards.filter((c) => c.id !== draggedId);
  // The instrument is the track's sound: nothing goes before it but effects on its notes, which stay there.
  const first = others.filter((c) => c.instrument).length;
  const before = others.findIndex((c) => x < (c.left + c.right) / 2);
  const index = Math.max(first, before < 0 ? others.length : before);
  const lineX = index < others.length ? others[index].left : (others.at(-1)?.right ?? 0);
  return { index, lineX, unchanged: cards.findIndex((c) => c.id === draggedId) === index };
}
