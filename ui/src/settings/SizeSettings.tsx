import { useEffect } from "react";
import { t } from "../i18n/i18n";
import { refreshUiSize, setUiSize, UI_SIZES, useUiSize } from "./uiSize";

/** Settings → Display: how large the window's contents are (kept with the app, not the song). */
export function SizeSettings({ onError }: { onError: (message: string) => void }) {
  const { chosen, shown } = useUiSize();
  const sizes = UI_SIZES.some((s) => s === chosen) ? [...UI_SIZES] : [...UI_SIZES, chosen].sort((a, b) => a - b);

  useEffect(() => {
    const refresh = () => void refreshUiSize();
    refresh();
    window.addEventListener("resize", refresh);
    return () => window.removeEventListener("resize", refresh);
  }, []);

  const choose = async (percent: number) => {
    const reply = await setUiSize(percent);
    if (!reply.ok) onError(reply.error);
  };

  return (
    <>
      <label className="settings-row">
        <span>{t("Size of everything")}</span>
        <select data-setting="ui-size" value={chosen} onChange={(e) => void choose(Number(e.target.value))}>
          {sizes.map((s) => (
            <option key={s} value={s}>
              {s}%
            </option>
          ))}
        </select>
      </label>
      {shown < chosen && <p className="settings-note">{t("The window is too small for {chosen}%: it's at {shown}% now, and grows with the window.", { chosen, shown })}</p>}
    </>
  );
}
