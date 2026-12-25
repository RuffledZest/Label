import { useState, useSyncExternalStore } from "react";
import { send } from "../bridge/client";
import type { HarmonyPart, ProjectState, TrackState } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { t } from "../i18n/i18n";
import { KeyPicker } from "../pitch/KeyPicker";
import { hasKey } from "../pianoroll/songKey";
import { KEY_NAMES, scaleOfKey } from "../pitch/pitch";
import { askForHarmony, HARMONY_PARTS, harmonyAsked } from "./harmony";
import "./harmony.css";

type Props = { project: ProjectState; onNotice: (message: string) => void };

/** A vocal track's Add Harmony…: tick the parts to add below it. */
export function HarmonyDialog({ project, onNotice }: Props) {
  const asked = useSyncExternalStore(harmonyAsked.subscribe, harmonyAsked.current);
  const track = project.tracks.find((x) => x.id === asked);
  return track ? <Parts key={track.id} track={track} project={project} onNotice={onNotice} /> : null;
}

/** What each part is called, and what it's for. */
function words(part: HarmonyPart): [string, string] {
  switch (part) {
    case "thirdAbove": return [t("Third above"), t("The usual high harmony")];
    case "thirdBelow": return [t("Third below"), t("The usual low harmony")];
    case "fifthAbove": return [t("Fifth above"), t("Open and wide")];
    case "sixthBelow": return [t("Sixth below"), t("Low, and warmer than a third")];
    case "octaveAbove": return [t("Octave above"), t("Bright, for a lift")];
    case "octaveBelow": return [t("Octave below"), t("Adds weight")];
    case "double": return [t("A double"), t("The same notes, sung a little differently")];
  }
}

function Parts({ track, project, onNotice }: Props & { track: TrackState }) {
  const [chosen, setChosen] = useState<HarmonyPart[]>(["thirdAbove"]);
  const [adding, setAdding] = useState(false);
  const scale = scaleOfKey(project.key);
  const close = () => askForHarmony(null);

  const add = async () => {
    setAdding(true);
    const r = await send({ type: "track.addHarmony", id: track.id, parts: chosen });
    close();
    if (!r.ok) return onNotice(r.error);

    const what = { name: track.name, count: r.ids.length, key: `${KEY_NAMES[r.root]} ${t(r.scale)}` };
    const one = r.ids.length === 1;
    if (!r.usesKey) onNotice(one ? t("Added 1 part below {name}.", what) : t("Added {count} parts below {name}.", what));
    else if (r.guessed)
      onNotice(one ? t("Added 1 part below {name}, in {key} (Label's guess from the notes).", what) : t("Added {count} parts below {name}, in {key} (Label's guess from the notes).", what));
    else onNotice(one ? t("Added 1 part below {name}, in {key}.", what) : t("Added {count} parts below {name}, in {key}.", what));
  };

  return (
    <Dialog
      title={t("Add a harmony to {name}", { name: track.name })}
      className="harmony-dialog"
      onCancel={close}
      actions={[
        { label: t("Cancel"), onClick: close },
        { label: t("Add"), kind: "primary", disabled: adding || chosen.length === 0, onClick: () => void add() },
      ]}
    >
      <p>{t("Each part is a copy of this track, a little quieter, with its notes moved within the key.")}</p>
      <ul className="harmony-parts">
        {HARMONY_PARTS.map((part) => {
          const [name, hint] = words(part);
          return (
            <li key={part}>
              <label className="harmony-part">
                <input type="checkbox" value={part} checked={chosen.includes(part)}
                  onChange={(e) => setChosen(e.target.checked ? [...chosen, part] : chosen.filter((p) => p !== part))} />
                <span className="harmony-name">{name}</span>
                <span className="harmony-hint">{hint}</span>
              </label>
            </li>
          );
        })}
      </ul>
      <div className="harmony-key">
        <span>{t("The song's key")}</span>
        <KeyPicker scale={scale} keyTitle={t("The song's key")} scaleTitle={t("The song's scale")} onNotice={onNotice} />
      </div>
      {!hasKey(scale) && <p className="harmony-note">{t("With no key chosen, Label goes by the song's notes.")}</p>}
    </Dialog>
  );
}
