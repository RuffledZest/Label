import { useEffect, useLayoutEffect, useRef, useState } from "react";
import { createPortal } from "react-dom";
import { t } from "../i18n/i18n";
import { canOpenGuide, openGuideAt } from "./openGuide";
import { briefOf, type Topic } from "./topics";
import "./helpButton.css";

/** A panel's "?": what the panel is and what its controls do, on a card beside it. */
export function HelpButton({ topic }: { topic: Topic }) {
  const button = useRef<HTMLButtonElement>(null);
  const [open, setOpen] = useState(false);
  const label = t("What is this?");
  return (
    <>
      <button ref={button} type="button" className="icon-button help-button" aria-label={label} title={label} aria-haspopup="dialog" aria-expanded={open} onClick={() => setOpen(!open)}>
        ?
      </button>
      {open && (
        <HelpCard
          topic={topic}
          button={button}
          onClose={(refocus) => {
            setOpen(false);
            if (refocus) button.current?.focus();
          }}
        />
      )}
    </>
  );
}

const GAP = 6;
const EDGE = 8;

function HelpCard({ topic, button, onClose }: { topic: Topic; button: React.RefObject<HTMLButtonElement | null>; onClose: (refocus: boolean) => void }) {
  const card = useRef<HTMLDialogElement>(null);
  const [style, setStyle] = useState<React.CSSProperties>({});
  const { title, what, parts, page, slug } = briefOf(topic);

  // On the side of its button with more room, and inside the window.
  useLayoutEffect(() => {
    const at = button.current!.getBoundingClientRect();
    const { offsetWidth: width, offsetHeight: height } = card.current!; // as it will be: it opens a little smaller
    const below = window.innerHeight - at.bottom, above = at.top;
    const up = height + GAP + EDGE > below && above > below;
    const left = Math.max(EDGE, Math.min(at.left, window.innerWidth - width - EDGE));
    setStyle({
      left,
      ...(up ? { bottom: window.innerHeight - at.top + GAP } : { top: at.bottom + GAP }),
      maxHeight: (up ? above : below) - GAP - EDGE,
      transformOrigin: `${at.left + at.width / 2 - left}px ${up ? "100%" : "0"}`,
    });
  }, [button]);

  const close = useRef(onClose);
  close.current = onClose;
  useEffect(() => {
    card.current?.focus();
    const press = (e: PointerEvent) => {
      const at = e.target as Node;
      if (!card.current?.contains(at) && !button.current?.contains(at)) close.current(false);
    };
    const moved = () => close.current(false);
    window.addEventListener("pointerdown", press, true);
    window.addEventListener("resize", moved);
    return () => {
      window.removeEventListener("pointerdown", press, true);
      window.removeEventListener("resize", moved);
    };
  }, [button]);

  // A <dialog>, so the editors and the window leave its keys alone; not a modal one, so the song goes on.
  return createPortal(
    <dialog
      ref={card}
      open
      className="help-card"
      aria-label={title}
      tabIndex={-1}
      style={style}
      onKeyDown={(e) => {
        e.stopPropagation();
        if (e.key === "Escape") onClose(true);
      }}
    >
      <h2>{title}</h2>
      <p>{what}</p>
      <dl>
        {parts.map(([name, does]) => (
          <div key={name}>
            <dt>{name}</dt>
            <dd>{does}</dd>
          </div>
        ))}
      </dl>
      {canOpenGuide() && (
        <button
          type="button"
          className="text-button"
          onClick={() => {
            onClose(false);
            openGuideAt({ page, slug });
          }}
        >
          {t("More in the guide")}
        </button>
      )}
    </dialog>,
    document.body,
  );
}
