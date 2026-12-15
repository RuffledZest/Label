// Faders that move together (mixing step 4): Ctrl+click (Cmd on a Mac) strip names to select
// them; dragging one of the selected faders moves the others by as many dB. A plain click on a
// name clears the selection.

/** The selection after a click on a strip's name: additive (Ctrl/Cmd) toggles it in or out;
    a plain click clears it. */
export function clickName(group: readonly string[], id: string, additive: boolean): string[] {
  if (!additive) return [];
  return group.includes(id) ? group.filter((g) => g !== id) : [...group, id];
}

/** The faders that move with this one's drag (itself included), or null when it moves alone: it
    isn't selected, or fewer than two of the selected strips still exist. */
export function movingWith(group: readonly string[], id: string, existing: readonly string[]): string[] | null {
  const live = group.filter((g) => existing.includes(g));
  return live.includes(id) && live.length >= 2 ? live : null;
}
