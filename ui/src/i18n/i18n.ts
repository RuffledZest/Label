// The interface's language. The English text is the key: t("Save") is "Save" in English and its
// entry in the language's list otherwise, so code reads as the window does and a text nobody has
// translated yet shows in English. tests/ui/i18n.test.ts checks that every text passed to t() is in
// every list, and that no list keeps texts the interface no longer has. No React here (useLanguage.ts
// has the hook), so code without it can use t() and be tested on its own.
import { ja } from "./ja/index.ts";

export type Language = "en" | "ja";

/** Each language under its own name, as its speakers look for it. */
export const LANGUAGES: { id: Language; name: string }[] = [
  { id: "en", name: "English" },
  { id: "ja", name: "日本語" },
];

const texts: Record<Language, Readonly<Record<string, string>>> = { en: {}, ja };

let language: Language = "en";
const listeners = new Set<() => void>();

export const isLanguage = (value: unknown): value is Language => LANGUAGES.some((l) => l.id === value);

export function setLanguage(next: Language) {
  language = next;
  // For screen readers, and for the fonts and glyph shapes the system picks (styles.css).
  if (typeof document !== "undefined") document.documentElement.lang = next;
  listeners.forEach((l) => l());
}

export const currentLanguage = () => language;

/** Calls `listener` after each change of language, until the function returned is called. */
export function onLanguageChange(listener: () => void) {
  listeners.add(listener);
  return () => void listeners.delete(listener);
}

type Values = Record<string, string | number>;

/** `text` in the interface's language, each {name} in it replaced by that value. */
export function t(text: string, values?: Values): string {
  const found = texts[language][text] ?? text;
  return values ? found.replace(/\{(\w+)\}/g, (whole, name: string) => (name in values ? String(values[name]) : whole)) : found;
}

/** As t, for a text with elements in it (keys drawn as keys): the pieces, in the language's order. */
export function pieces(text: string): (string | { slot: string })[] {
  return t(text)
    .split(/(\{\w+\})/)
    .filter(Boolean)
    .map((p) => (/^\{\w+\}$/.test(p) ? { slot: p.slice(1, -1) } : p));
}
