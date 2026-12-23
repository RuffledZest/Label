import { useEffect, useRef } from "react";
import { t } from "../i18n/i18n";
import "./dialog.css";

export type DialogAction = {
  label: string;
  onClick: () => void;
  kind?: "primary" | "default" | "danger";
  disabled?: boolean;
};

type Props = {
  title: string;
  children: React.ReactNode;
  actions: DialogAction[];
  /** Escape / click outside. Omit to make the dialog require a choice. */
  onCancel?: () => void;
  /** An extra class (a wider dialog). */
  className?: string;
};

/** Modal built on the native <dialog>: focus is trapped and returned by the browser. */
export function Dialog({ title, children, actions, onCancel, className }: Props) {
  const ref = useRef<HTMLDialogElement>(null);

  useEffect(() => {
    const dialog = ref.current!;
    if (!dialog.open) dialog.showModal();
    // showModal focuses the first focusable element (a scrolling list, say), which beats React's
    // autoFocus: put focus on the default button as the dialog intends.
    dialog.querySelector<HTMLElement>(".dialog-actions [data-default]")?.focus();
    return () => dialog.close();
  }, []);

  return (
    <dialog
      ref={ref}
      className={className ? `dialog ${className}` : "dialog"}
      aria-labelledby="dialog-title"
      onCancel={(e) => {
        e.preventDefault();
        onCancel?.();
      }}
      onPointerDown={(e) => {
        if (e.target === e.currentTarget) onCancel?.(); // backdrop
      }}
      onKeyDown={(e) => e.stopPropagation()}
    >
      <h2 id="dialog-title">{title}</h2>
      <div className="dialog-body">{children}</div>
      <div className="dialog-actions">
        {actions.map((a, i) => (
          <button
            key={a.label}
            type="button"
            className={`dialog-button dialog-button-${a.kind ?? "default"}`}
            autoFocus={a.kind === "primary" || (i === actions.length - 1 && !actions.some((x) => x.kind === "primary"))}
            data-default={a.kind === "primary" || (i === actions.length - 1 && !actions.some((x) => x.kind === "primary")) || undefined}
            disabled={a.disabled}
            onClick={a.onClick}
          >
            {a.label}
          </button>
        ))}
      </div>
    </dialog>
  );
}

/** Brief message at the bottom of the window; announced to screen readers. */
export function Notice({ message, onDone }: { message: string; onDone: () => void }) {
  // The window draws again at every edit, with a new onDone: that mustn't start the wait again.
  const done = useRef(onDone);
  done.current = onDone;
  useEffect(() => {
    const timer = setTimeout(() => done.current(), 5000);
    return () => clearTimeout(timer);
  }, [message]);

  return (
    <div className="notice" role="status">
      <span>{message}</span>
      <button type="button" className="notice-close" aria-label={t("Dismiss")} onClick={onDone}>
        <svg viewBox="0 0 12 12" aria-hidden="true">
          <path d="M3 3l6 6M9 3l-6 6" />
        </svg>
      </button>
    </div>
  );
}
