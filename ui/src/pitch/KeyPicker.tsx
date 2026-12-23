import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import { CHROMATIC, KEY_NAMES, SCALE_KINDS, type Scale } from "./pitch";
import "./pitch.css";

type Props = { scale: Scale; keyTitle: string; scaleTitle: string; onNotice: (message: string) => void };

/** The song's key (saved with it): its root and its scale, for the pitch view and the piano roll. */
export function KeyPicker({ scale, keyTitle, scaleTitle, onNotice }: Props) {
  const none = scale.steps.length === 12;
  const setScale = (next: Scale) =>
    void send(next.steps.length === 12 ? { type: "song.setKey", scale: "Chromatic" } : { type: "song.setKey", root: next.root, scale: next.name }).then(
      (r) => !r.ok && onNotice(r.error),
    );

  return (
    <>
      <select className="pitch-select" aria-label={t("Key")} title={keyTitle} value={none ? "" : String(scale.root)} disabled={none}
        onChange={(e) => setScale({ ...scale, root: Number(e.target.value) })}>
        {none && <option value="">–</option>}
        {KEY_NAMES.map((name, root) => (
          <option key={root} value={root}>
            {name}
          </option>
        ))}
      </select>
      <select className="pitch-select" aria-label={t("Scale")} title={scaleTitle} value={scale.name}
        onChange={(e) => {
          const kind = SCALE_KINDS.find((k) => k.name === e.target.value);
          setScale(kind ? { name: kind.name, root: none ? 0 : scale.root, steps: kind.steps } : CHROMATIC);
        }}>
        <option value="Chromatic">{t("Chromatic")}</option>
        {SCALE_KINDS.map((k) => (
          <option key={k.name} value={k.name}>
            {t(k.name)}
          </option>
        ))}
      </select>
    </>
  );
}
