// The engine's messages (why something couldn't be done) in the window's language. The engine writes
// them in English with names and numbers filled in, so a message is looked up whole first, then
// against the texts with {slots}. One nobody has translated stays as it came. Every reply and notice
// goes through this in one place (bridge/client.ts), so nothing that shows one has to think of it.
import { currentLanguage } from "./i18n.ts";
import { engine } from "./ja/engine.ts";
import { steps } from "./ja/steps.ts";

type Pattern = { match: RegExp; slots: string[]; text: string; /** How many characters it has besides its slots. */ fixed: number };

const escape = (text: string) => text.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");

const patternsOf = (texts: Readonly<Record<string, string>>): Pattern[] => Object.entries(texts)
  .filter(([english]) => english.includes("{"))
  .map(([english, text]) => {
    const parts = english.split(/\{(\w+)\}/); // text, slot, text, slot, ... text
    return { match: new RegExp(`^${parts.map((p, i) => (i % 2 ? "(.+?)" : escape(p))).join("")}$`), slots: parts.filter((_, i) => i % 2), text, fixed: parts.filter((_, i) => i % 2 === 0).join("").length };
  })
  // The one that says most first: "{name} isn't at {path} any more." before "{name} already exists."
  .sort((a, b) => b.fixed - a.fixed);

const enginePatterns = patternsOf(engine);
const stepPatterns = patternsOf(steps);

function find(line: string, texts: Readonly<Record<string, string>>, patterns: Pattern[]): string {
  const whole = texts[line];
  if (whole) return whole;
  for (const { match, slots, text } of patterns) {
    const found = match.exec(line);
    if (found) return text.replace(/\{(\w+)\}/g, (_, slot: string) => found[1 + slots.indexOf(slot)] ?? "");
  }
  return line;
}

export function engineText(message: string): string {
  return currentLanguage() === "ja" ? message.split("\n").map((line) => find(line, engine, enginePatterns)).join("\n") : message;
}

/** An undo step's name ("Move Clip"). */
export const stepText = (name: string) => (currentLanguage() === "ja" ? find(name, steps, stepPatterns) : name);

/** A reply or an event with what it tells the user in the window's language. */
export function withEngineText<T>(reply: T): T {
  if (currentLanguage() !== "ja" || typeof reply !== "object" || reply === null) return reply;
  const said = reply as { error?: unknown; warnings?: unknown };
  const out: Record<string, unknown> = {};
  if (typeof said.error === "string") out.error = engineText(said.error);
  if (Array.isArray(said.warnings)) out.warnings = said.warnings.map((w) => (typeof w === "string" ? engineText(w) : w));
  return Object.keys(out).length ? { ...reply, ...out } : reply;
}
