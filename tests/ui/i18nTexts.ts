// Finds the texts passed to t() and pieces() in the interface's source, for i18n.test.ts and
// tools that list what is left to translate.
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";

const root = join(import.meta.dirname, "../../ui/src");
const files = (dir: string): string[] =>
  readdirSync(dir, { withFileTypes: true }).flatMap((e) => (e.isDirectory() ? files(join(dir, e.name)) : /\.tsx?$/.test(e.name) ? [join(dir, e.name)] : []));

/** The string literals in the first argument of each t(…) and pieces(…) call of `source`. */
export function textsIn(source: string): string[] {
  const out: string[] = [];
  for (const call of source.matchAll(/(?<![\w.$])(?:t|text|pieces)\(/g)) {
    let depth = 0;
    for (let i = call.index + call[0].length; i < source.length; i++) {
      const c = source[i];
      if (c === '"') {
        const end = /^"(?:[^"\\\n]|\\.)*"/.exec(source.slice(i));
        if (!end) break;
        out.push(JSON.parse(end[0]));
        i += end[0].length - 1;
      } else if (c === "`") break;
      else if ("([{".includes(c)) depth++;
      else if (")]}".includes(c)) {
        if (depth-- === 0) break;
      } else if (c === "," && depth === 0) break;
    }
  }
  return out;
}

export const allTexts = () => new Set(files(root).filter((f) => !/[\\/]i18n[\\/]/.test(f)).flatMap((f) => textsIn(readFileSync(f, "utf8"))));
