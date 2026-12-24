// Finding a command by its name (Ctrl+Shift+P): what matches what was typed, the best first.

/** Something the finder can do. `also`: other words that find it (its English name, in another language). */
export type Findable = { id: string; label: string; also?: string; group: string; keys?: string; run: () => void };

const plain = (text: string) => text.normalize("NFKD").replace(/\p{M}/gu, "").toLowerCase();

/** How well one typed word fits a text: at its start, at a word's start, inside one, or not (0). */
function fit(text: string, word: string): number {
  const at = text.indexOf(word);
  if (at < 0) return 0;
  if (at === 0) return 4;
  for (let i = at; i >= 0; i = text.indexOf(word, i + 1)) if (!/[\p{L}\p{N}]/u.test(text[i - 1])) return 3;
  return 1;
}

/**
 * What to list for what was typed: everything, those used last first, when it's empty; else what
 * holds every word of it (in its name, or its group's), best fit first, and in the given order
 * where they fit alike.
 */
export function findCommands<T extends Findable>(items: readonly T[], typed: string, recent: readonly string[] = []): T[] {
  const words = plain(typed).split(/\s+/).filter(Boolean);
  const used = (x: T) => {
    const i = recent.indexOf(x.id);
    return i < 0 ? 0 : recent.length - i;
  };
  const scored = items.map((item) => {
    let score = 0;
    const label = plain(item.label);
    const other = plain(`${item.also ?? ""} ${item.group}`);
    for (const word of words) {
      const best = Math.max(fit(label, word) * 2, fit(other, word));
      if (best === 0) return { item, score: -1 };
      score += best;
    }
    return { item, score };
  });
  return scored
    .filter((x) => x.score >= 0)
    .sort((a, b) => b.score - a.score || used(b.item) - used(a.item))
    .map((x) => x.item);
}

/** The commands used last, newest first, with this one added. */
export const withUsed = (recent: readonly string[], id: string) => [id, ...recent.filter((x) => x !== id)].slice(0, 8);
