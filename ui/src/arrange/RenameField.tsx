import { useEffect, useRef } from "react";

/** A name being typed in place (a track's, a clip's): Enter or clicking away keeps it, Escape
    doesn't (null). */
export function RenameField({ initial, label, className = "track-rename", onDone }: {
  initial: string;
  label: string;
  className?: string;
  onDone: (name: string | null) => void;
}) {
  const ref = useRef<HTMLInputElement>(null);
  const done = useRef(false);

  useEffect(() => {
    ref.current?.focus();
    ref.current?.select();
  }, []);

  const finish = (name: string | null) => {
    if (done.current) return;
    done.current = true;
    onDone(name);
  };

  return (
    <input
      ref={ref}
      className={className}
      defaultValue={initial}
      aria-label={label}
      maxLength={100}
      onPointerDown={(e) => e.stopPropagation()}
      onDoubleClick={(e) => e.stopPropagation()}
      onKeyDown={(e) => {
        e.stopPropagation(); // typing here must not trigger shortcuts
        if (e.key === "Enter") finish(e.currentTarget.value);
        if (e.key === "Escape") finish(null);
      }}
      onBlur={(e) => finish(e.currentTarget.value)}
    />
  );
}
