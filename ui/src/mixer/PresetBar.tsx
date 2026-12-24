import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { PluginState } from "../bridge/protocol";
import { Menu } from "../components/Menu";

/** An effect's presets and A/B compare (mixing step 2b): pick a preset to load it, save the
    current settings under a name, switch between two versions of the settings. Loading and
    switching are one undo step each. */
export function PresetBar({ plugin, onNotice }: { plugin: PluginState; onNotice: (m: string) => void }) {
  const [names, setNames] = useState<string[]>([]);
  const [builtIn, setBuiltIn] = useState<string[]>([]);
  const [saving, setSaving] = useState<string | null>(null); // the name being typed, or null
  const [deleting, setDeleting] = useState<string | null>(null); // the preset chosen to delete, or null
  const [replace, setReplace] = useState(false); // that name exists: ask before replacing it
  const bar = useRef<HTMLDivElement>(null);
  const wasSaving = useRef(false);
  const wasDeleting = useRef(false);

  const refresh = () => send({ type: "plugin.presets", id: plugin.id }).then((r) => {
    if (!r.ok) return;
    setNames(r.presets);
    setBuiltIn(r.builtIn);
  });
  const load = (name: string, own: boolean) => void send({ type: "plugin.loadPreset", id: plugin.id, name, builtIn: own || undefined }).then((r) => !r.ok && onNotice(r.error));
  useEffect(() => {
    refresh();
  }, [plugin.id]);

  // When the name field closes (saved or cancelled), the keyboard goes back to Save Preset….
  useEffect(() => {
    if (saving === null && wasSaving.current) bar.current?.querySelector<HTMLElement>(".preset-save")?.focus();
    wasSaving.current = saving !== null;
  }, [saving]);

  // The same for Delete a Preset…, which is in the Presets menu.
  useEffect(() => {
    if (deleting === null && wasDeleting.current) bar.current?.querySelector<HTMLElement>(".preset-pick")?.focus();
    wasDeleting.current = deleting !== null;
  }, [deleting]);

  const remove = () => {
    if (deleting === null) return;
    send({ type: "plugin.deletePreset", id: plugin.id, name: deleting }).then((r) => {
      if (!r.ok) onNotice(r.error);
      setDeleting(null);
      refresh();
    });
  };

  const closeName = () => {
    setSaving(null);
    setReplace(false);
  };

  const save = (overwrite: boolean) => {
    const name = (saving ?? "").trim();
    if (!name) return;
    send({ type: "plugin.savePreset", id: plugin.id, name, overwrite }).then((r) => {
      if (r.ok) {
        closeName();
        refresh();
      } else if (r.error.startsWith("exists:")) setReplace(true);
      else onNotice(r.error);
    });
  };

  const side = plugin.compare ?? "A";

  return (
    <div className="preset-bar" ref={bar}>
      {deleting !== null ? (
        <form
          className="preset-name preset-delete"
          onSubmit={(e) => {
            e.preventDefault();
            remove();
          }}
          onKeyDown={(e) => {
            if (e.key !== "Escape") return;
            // Only this closes, not the dialog around it (as with the name field).
            e.preventDefault();
            e.stopPropagation();
            setDeleting(null);
          }}
        >
          <select autoFocus aria-label={t("Preset to delete")} value={deleting} onChange={(e) => setDeleting(e.target.value)}>
            {names.map((n) => (
              <option key={n} value={n}>
                {n}
              </option>
            ))}
          </select>
          <button type="submit" title={t("Deletes the preset for every song. This can't be undone.")}>
            {t("Delete")}
          </button>
          <button type="button" onClick={() => setDeleting(null)}>
            {t("Cancel")}
          </button>
        </form>
      ) : saving === null ? (
        <>
          {/* A menu, not a list box: arrow keys move through it without loading anything. */}
          <Menu
            label={t("{name} presets", { name: plugin.name })}
            buttonClassName="preset-pick"
            buttonContent={t("Presets ▾")}
            items={
              names.length + builtIn.length
                ? [
                    // The user's own first: they're the ones looked for by name.
                    ...names.map((n) => ({ label: n, onSelect: () => load(n, false) })),
                    ...(names.length && builtIn.length ? [{ separator: true as const }] : []),
                    ...builtIn.map((n) => ({ label: t(n), onSelect: () => load(n, true) })),
                    ...(names.length ? [{ separator: true as const }, { label: t("Delete a Preset…"), onSelect: () => setDeleting(names[0]) }] : []),
                  ]
                : [{ label: t("No presets yet"), disabled: true, onSelect: () => {} }]
            }
          />
          <button type="button" className="preset-save" onClick={() => setSaving("")}>
            {t("Save Preset…")}
          </button>
        </>
      ) : (
        <form
          className="preset-name"
          onSubmit={(e) => {
            e.preventDefault();
            save(replace);
          }}
        >
          <input
            autoFocus
            aria-label={t("Preset name")}
            placeholder={t("Preset name")}
            value={saving}
            maxLength={80}
            onChange={(e) => {
              setSaving(e.target.value);
              setReplace(false);
            }}
            onKeyDown={(e) => {
              if (e.key !== "Escape") return;
              // Only the name field closes: preventDefault keeps the dialog open (a <dialog>
              // closes on Escape unless its keydown is prevented).
              e.preventDefault();
              e.stopPropagation();
              closeName();
            }}
          />
          <button type="submit" disabled={!saving.trim()}>
            {replace ? t("Replace") : t("Save")}
          </button>
          <button type="button" onClick={closeName}>
            {t("Cancel")}
          </button>
          {replace && (
            <span className="preset-exists" role="status">
              {t("A preset with that name exists.")}
            </span>
          )}
        </form>
      )}
      <button
        type="button"
        className="preset-compare"
        aria-pressed={side === "B"}
        aria-label={t("Compare A/B: {side} is playing", { side })}
        title={t("A/B: switch between two versions of the settings (the first switch copies A to B)")}
        data-side={side}
        onClick={() => send({ type: "plugin.compare", id: plugin.id }).then((r) => !r.ok && onNotice(r.error))}
      >
        <span data-on={side === "A"}>A</span>
        <span data-on={side === "B"}>B</span>
      </button>
    </div>
  );
}
