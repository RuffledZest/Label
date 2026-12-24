import { useEffect, useMemo, useRef, useState } from "react";
import { send } from "../bridge/client";
import { Dialog } from "../components/Dialog";
import { currentLanguage, t } from "../i18n/i18n";
import type { AppIdentity } from "./AboutDialog";
import { searchGuide, type Block, type Inline } from "./guide";
import { pages } from "./pages";
import "./guide.css";

// Where the reader was: the window is closed to try something, and opened again to read on.
let lastPage = pages[0]?.id ?? "";
let lastScroll = 0;

/** A section of the guide: a page and its heading ("" for its top). */
export type GuidePlace = { page: string; slug: string };

/** Help → User Guide: docs/guide's pages, with a search. Opens at `place`, or where the reader was. */
export function GuideDialog({ app, place, onClose, onNotice }: { app: AppIdentity | null; place?: GuidePlace; onClose: () => void; onNotice: (message: string) => void }) {
  const [pageId, setPageId] = useState(place?.page ?? lastPage);
  const [typed, setTyped] = useState("");
  const [goTo, setGoTo] = useState<{ slug: string } | null>(place ?? null);
  const scroller = useRef<HTMLDivElement>(null);
  const page = pages.find((p) => p.id === pageId) ?? pages[0];
  const hits = useMemo(() => searchGuide(pages, typed), [typed]);
  const searching = typed.trim() !== "";

  const show = (id: string, slug = "") => {
    setTyped("");
    setPageId(id || page.id);
    setGoTo({ slug });
  };

  useEffect(() => {
    if (scroller.current) scroller.current.scrollTop = lastScroll;
  }, []);
  useEffect(() => {
    lastPage = page.id;
  }, [page]);
  // Once the page is drawn: to its heading, or its top.
  useEffect(() => {
    if (!goTo || !scroller.current) return;
    const heading = goTo.slug ? scroller.current.querySelector<HTMLElement>(`[id="guide-${CSS.escape(goTo.slug)}"]`) : null;
    if (heading) heading.scrollIntoView({ block: "start" });
    else scroller.current.scrollTop = 0;
    (heading ?? scroller.current).focus({ preventScroll: true });
  }, [goTo]);

  const inline = (parts: Inline[]) =>
    parts.map((p, i) => {
      if (p.kind !== "link") return p.kind === "strong" ? <strong key={i}>{p.text}</strong> : p.kind === "code" ? <code key={i}>{p.text}</code> : p.text;
      if (p.page !== null) return <button key={i} type="button" className="guide-link" onClick={() => show(p.page ?? "", p.heading)}>{p.text}</button>;
      // Another file of the project's (the changelog): on its site.
      const url = app?.repository ? `${app.repository}/blob/main/${p.href.replace(/^(\.\.\/)+/, "")}` : "";
      return url
        ? <button key={i} type="button" className="guide-link" onClick={() => void send({ type: "app.openLink", url }).then((r) => !r.ok && onNotice(r.error))}>{p.text}</button>
        : p.text;
    });

  const draw = (block: Block, i: number) => {
    if (block.kind === "paragraph") return <p key={i}>{inline(block.inline)}</p>;
    if (block.kind === "heading") {
      const Tag = block.level === 1 ? "h3" : block.level === 2 ? "h4" : "h5";
      return <Tag key={i} id={`guide-${block.slug}`} tabIndex={-1}>{block.text}</Tag>;
    }
    if (block.kind === "table")
      return (
        <table key={i}>
          <thead><tr>{block.head.map((c, n) => <th key={n} scope="col">{inline(c)}</th>)}</tr></thead>
          <tbody>{block.rows.map((r, n) => <tr key={n}>{r.map((c, m) => <td key={m}>{inline(c)}</td>)}</tr>)}</tbody>
        </table>
      );
    const List = block.ordered ? "ol" : "ul";
    return (
      <List key={i}>
        {block.items.map((item, n) => (
          <li key={n}>
            {inline(item.inline)}
            {item.items.length > 0 && <ul>{item.items.map((sub, m) => <li key={m}>{inline(sub)}</li>)}</ul>}
          </li>
        ))}
      </List>
    );
  };

  return (
    <Dialog title={t("User Guide")} className="guide-dialog" actions={[{ label: t("Close"), kind: "primary", onClick: onClose }]} onCancel={onClose}>
      <div className="guide">
        <div className="guide-side">
          <input type="search" className="guide-search" placeholder={t("Search the guide")} aria-label={t("Search the guide")} value={typed} onChange={(e) => setTyped(e.target.value)} />
          <nav aria-label={t("Pages")}>
            {pages.map((p) => (
              <button key={p.id} type="button" className="guide-page" aria-current={!searching && p === page ? "page" : undefined} onClick={() => show(p.id)}>
                {p.id === "README" ? t("Start here") : p.title}
              </button>
            ))}
          </nav>
        </div>
        <div ref={scroller} className="guide-text" tabIndex={0} role="region" aria-label={searching ? t("Search the guide") : page.title} lang="en"
          onScroll={(e) => {
            if (!searching) lastScroll = e.currentTarget.scrollTop;
          }}>
          {!searching && currentLanguage() !== "en" && <p className="guide-note" lang={currentLanguage()}>{t("The guide is in English for now.")}</p>}
          {!searching && page.blocks.map(draw)}
          {searching && hits.length === 0 && <p role="status" lang={currentLanguage()}>{t("Nothing in the guide has all of those words.")}</p>}
          {searching && hits.map((hit) => (
            <button key={`${hit.page}#${hit.slug}`} type="button" className="guide-hit" onClick={() => show(hit.page, hit.slug)}>
              <span className="guide-hit-title">{hit.heading}</span>
              {hit.heading !== hit.pageTitle && <span className="guide-hit-page">{hit.pageTitle}</span>}
              <span className="guide-hit-text">{hit.around}</span>
            </button>
          ))}
        </div>
      </div>
    </Dialog>
  );
}
