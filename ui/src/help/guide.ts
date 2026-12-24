// The user guide's pages (docs/guide/*.md) read for the window that shows them (GuideDialog): the Markdown
// they use, their links to each other, and a search. No React here, so tests/ui can run it on the real
// pages: one written with Markdown this doesn't know fails there.

export type Inline =
  | { kind: "text" | "strong" | "code"; text: string }
  /** To another page of the guide (and a heading on it), or, with no page, to a file of the project's. */
  | { kind: "link"; text: string; page: string | null; heading: string; href: string };

export type Block =
  | { kind: "heading"; level: number; slug: string; text: string }
  | { kind: "paragraph"; inline: Inline[] }
  | { kind: "list"; ordered: boolean; items: { inline: Inline[]; items: Inline[][] }[] }
  | { kind: "table"; head: Inline[][]; rows: Inline[][][] };

export type GuidePage = { id: string; title: string; blocks: Block[] };

/** A heading's address, as GitHub makes it (the pages link to each other that way there too). */
export const slugOf = (heading: string) =>
  heading.toLowerCase().replace(/[^\p{L}\p{N}\s_-]/gu, "").trim().replace(/\s/g, "-");

export function inlineOf(text: string): Inline[] {
  const parts: Inline[] = [];
  let from = 0;
  for (const m of text.matchAll(/\*\*(.+?)\*\*|`([^`]+)`|\[([^\]]+)\]\(([^)\s]+)\)/g)) {
    if (m.index > from) parts.push({ kind: "text", text: text.slice(from, m.index) });
    if (m[1] !== undefined) parts.push({ kind: "strong", text: m[1] });
    else if (m[2] !== undefined) parts.push({ kind: "code", text: m[2] });
    else {
      const [file, heading = ""] = m[4].split("#");
      const page = file === "" || /^[\w-]+\.md$/.test(file) ? file.replace(/\.md$/, "") : null;
      parts.push({ kind: "link", text: m[3], page, heading, href: m[4] });
    }
    from = m.index + m[0].length;
  }
  if (from < text.length) parts.push({ kind: "text", text: text.slice(from) });
  return parts;
}

export const plain = (inline: Inline[]) => inline.map((i) => i.text).join("");

const cells = (line: string) => line.trim().replace(/^\||\|$/g, "").split("|").map((c) => inlineOf(c.trim()));

export function parseGuidePage(id: string, markdown: string): GuidePage {
  const blocks: Block[] = [];
  const lines = markdown.replace(/\r/g, "").split("\n");
  // What a plain line goes on with: the paragraph or list item above it.
  let open: { text: string; done: (inline: Inline[]) => void } | null = null;
  const close = () => {
    open?.done(inlineOf(open.text));
    open = null;
  };

  for (let i = 0; i < lines.length; i++) {
    const line = lines[i];
    const heading = /^(#{1,4}) (.+)$/.exec(line);
    const item = /^(\s*)(-|\d+\.) (.+)$/.exec(line);

    if (!line.trim()) {
      close();
    } else if (heading) {
      close();
      blocks.push({ kind: "heading", level: heading[1].length, slug: slugOf(heading[2]), text: plain(inlineOf(heading[2])) });
    } else if (line.startsWith("|")) {
      close();
      const rows: Inline[][][] = [];
      for (; lines[i]?.startsWith("|"); i++) if (!/^[|\s:-]+$/.test(lines[i])) rows.push(cells(lines[i]));
      i--;
      blocks.push({ kind: "table", head: rows[0] ?? [], rows: rows.slice(1) });
    } else if (item) {
      close();
      const last = blocks.at(-1);
      const ordered = item[2] !== "-";
      const parent = last?.kind === "list" ? last.items.at(-1) : undefined;
      if (item[1] && parent) {
        open = { text: item[3], done: (inline) => parent.items.push(inline) };
      } else {
        const list = last?.kind === "list" && last.ordered === ordered ? last : { kind: "list" as const, ordered, items: [] };
        if (list !== last) blocks.push(list);
        const entry: { inline: Inline[]; items: Inline[][] } = { inline: [], items: [] };
        list.items.push(entry);
        open = { text: item[3], done: (inline) => (entry.inline = inline) };
      }
    } else if (open) {
      open.text += " " + line.trim();
    } else {
      open = { text: line.trim(), done: (inline) => blocks.push({ kind: "paragraph", inline }) };
    }
  }
  close();

  const title = blocks.find((b) => b.kind === "heading");
  return { id, title: title?.kind === "heading" ? title.text : id, blocks };
}

/** The guide's pages in the order its first page (README) lists them, that one first. */
export function guidePages(files: Record<string, string>): GuidePage[] {
  const pages = Object.entries(files).map(([path, text]) => parseGuidePage(path.replace(/^.*\//, "").replace(/\.md$/, ""), text));
  const start = pages.find((p) => p.id === "README");
  const listed = (start?.blocks ?? []).flatMap((b) => (b.kind === "list" ? b.items : [])).flatMap((i) => i.inline).flatMap((i) => (i.kind === "link" && i.page ? [i.page] : []));
  const place = (p: GuidePage) => (p === start ? -1 : listed.includes(p.id) ? listed.indexOf(p.id) : listed.length);
  return pages.sort((a, b) => place(a) - place(b) || a.title.localeCompare(b.title));
}

const textOf = (block: Block): string =>
  block.kind === "heading" ? block.text
  : block.kind === "paragraph" ? plain(block.inline)
  : block.kind === "list" ? block.items.map((i) => [plain(i.inline), ...i.items.map(plain)].join(" ")).join(" ")
  : [block.head, ...block.rows].map((r) => r.map(plain).join(" ")).join(" ");

/** The first `most` letters or fewer, ending with a word. */
const upTo = (text: string, most: number) => (text.length <= most ? text : text.slice(0, text.lastIndexOf(" ", most)) + "…");

export type GuideHit = { page: string; pageTitle: string; slug: string; heading: string; around: string };

/** The guide's sections with every word typed, those with all of them in their heading first. */
export function searchGuide(pages: GuidePage[], typed: string): GuideHit[] {
  const words = typed.toLocaleLowerCase().split(/\s+/).filter(Boolean);
  if (words.length === 0) return [];
  const hits: (GuideHit & { inHeading: boolean })[] = [];

  for (const page of pages) {
    const sections: { heading: string; slug: string; text: string }[] = [];
    for (const block of page.blocks) {
      if (block.kind === "heading") sections.push({ heading: block.text, slug: block.slug, text: "" });
      else if (sections.length) sections[sections.length - 1].text += (sections[sections.length - 1].text && " ") + textOf(block);
    }
    for (const { heading, slug, text } of sections) {
      const has = (s: string) => words.every((w) => s.toLocaleLowerCase().includes(w));
      if (!has(`${page.title} ${heading} ${text}`) || !words.some((w) => `${heading} ${text}`.toLocaleLowerCase().includes(w))) continue;
      // The text round the first word that's in it, from a word's start.
      const at = Math.max(0, Math.min(...words.map((w) => text.toLocaleLowerCase().indexOf(w)).filter((n) => n >= 0), text.length));
      const from = at < 40 || at === text.length ? 0 : text.lastIndexOf(" ", at - 30) + 1;
      hits.push({ page: page.id, pageTitle: page.title, slug, heading, around: (from > 0 ? "…" : "") + upTo(text.slice(from), 140), inHeading: has(heading) });
    }
  }
  return hits.sort((a, b) => Number(b.inHeading) - Number(a.inHeading)).map(({ inHeading: _, ...hit }) => hit);
}
