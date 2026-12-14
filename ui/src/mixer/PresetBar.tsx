import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import type { PluginState } from "../bridge/protocol";

/** An effect's presets and A/B compare (mixing step 2b): pick a preset to load it, save the
    current settings under a name, switch between two versions of the settings. Loading and
    switching are one undo step each. */
export function PresetBar({ plugin, onNotice }: { plugin: PluginState; onNotice: (m: string) => void }) {
  const [names, setNames] = useState<string[]>([]);
  const [saving, setSaving] = useState<string | null>(null); // the name being typed, or null
  const [replace, setReplace] = useState(false); // that name exists: ask before replacing it

  const refresh = () => send({ type: "plugin.presets", id: plugin.id }).then((r) => r.ok && setNames(r.presets));
  useEffect(() => {
    refresh();
  }, [plugin.id]);

  const save = (overwrite: boolean) => {
    const name = (saving ?? "").trim();
    if (!name) return;
    send({ type: "plugin.savePreset", id: plugin.id, name, overwrite }).then((r) => {
      if (r.ok) {
        setSaving(null);
        setReplace(false);
        refresh();
      } else if (r.error.startsWith("exists:")) setReplace(true);
      else onNotice(r.error);
    });
  };

  return (
    <div className="preset-bar">
      {saving === null ? (
        <>
          <select
            className="preset-pick"
            aria-label={`${plugin.name} preset`}
            value=""
            onChange={(e) => {
              const name = e.target.value;
              if (name) send({ type: "plugin.loadPreset", id: plugin.id, name }).then((r) => !r.ok && onNotice(r.error));
            }}
          >
            <option value="">{names.length ? "Load preset…" : "No presets yet"}</option>
            {names.map((n) => (
              <option key={n} value={n}>
                {n}
              </option>
            ))}
          </select>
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
              e.stopPropagation();
              setSaving(null);
              setReplace(false);
            }}
          />
          <button type="submit" disabled={!saving.trim()}>
            {replace ? "Replace" : "Save"}
          </button>
          <button type="button" onClick={() => (setSaving(null), setReplace(false))}>
            Cancel
          </button>
          {replace && <span className="preset-exists">A preset with that name exists.</span>}
        </form>
      )}
      <button
        type="button"
        className="preset-compare"
        aria-label={`Compare: now playing ${plugin.compare ?? "A"}. Switch`}
        title="A/B: switch between two versions of the settings (the first switch copies A to B)"
        data-side={plugin.compare ?? "A"}
        onClick={() => send({ type: "plugin.compare", id: plugin.id }).then((r) => !r.ok && onNotice(r.error))}
      >
        <span data-on={(plugin.compare ?? "A") === "A"}>A</span>
        <span data-on={plugin.compare === "B"}>B</span>
      </button>
    </div>
  );
}
