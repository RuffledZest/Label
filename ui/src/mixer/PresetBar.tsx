import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { PluginState } from "../bridge/protocol";
import { Menu } from "../components/Menu";

/** An effect's presets and A/B compare (mixing step 2b): pick a preset to load it, save the
    current settings under a name, switch between two versions of the settings. Loading and
    switching are one undo step each. */
export function PresetBar({ plugin, onNotice }: { plugin: PluginState; onNotice: (m: string) => void }) {
  const [names, setNames] = useState<string[]>([]);
  const [saving, setSaving] = useState<string | null>(null); // the name being typed, or null
  const [replace, setReplace] = useState(false); // that name exists: ask before replacing it
  const bar = useRef<HTMLDivElement>(null);
  const wasSaving = useRef(false);

  const refresh = () => send({ type: "plugin.presets", id: plugin.id }).then((r) => r.ok && setNames(r.presets));
  useEffect(() => {
    refresh();
  }, [plugin.id]);

  // When the name field closes (saved or cancelled), the keyboard goes back to Save Preset….
  useEffect(() => {
    if (saving === null && wasSaving.current) bar.current?.querySelector<HTMLElement>(".preset-save")?.focus();
    wasSaving.current = saving !== null;
  }, [saving]);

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
      {saving === null ? (
        <>
          {/* A menu, not a list box: arrow keys move through it without loading anything. */}
          <Menu
            label={`${plugin.name} presets`}
            buttonClassName="preset-pick"
            buttonContent={<>Presets ▾</>}
            items={
              names.length
                ? names.map((n) => ({
                    label: n,
                    onSelect: () => send({ type: "plugin.loadPreset", id: plugin.id, name: n }).then((r) => !r.ok && onNotice(r.error)),
                  }))
                : [{ label: "No presets yet", disabled: true, onSelect: () => {} }]
            }
          />
          <button type="button" className="preset-save" onClick={() => setSaving("")}>
            Save Preset…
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
            aria-label="Preset name"
            placeholder="Preset name"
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
            {replace ? "Replace" : "Save"}
          </button>
          <button type="button" onClick={closeName}>
            Cancel
          </button>
          {replace && (
            <span className="preset-exists" role="status">
              A preset with that name exists.
            </span>
          )}
        </form>
      )}
      <button
        type="button"
        className="preset-compare"
        aria-pressed={side === "B"}
        aria-label={`Compare A/B: ${side} is playing`}
        title="A/B: switch between two versions of the settings (the first switch copies A to B)"
        data-side={side}
        onClick={() => send({ type: "plugin.compare", id: plugin.id }).then((r) => !r.ok && onNotice(r.error))}
      >
        <span data-on={side === "A"}>A</span>
        <span data-on={side === "B"}>B</span>
      </button>
    </div>
  );
}
