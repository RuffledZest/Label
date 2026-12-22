import { send } from "../bridge/client";
import { isLanguage, LANGUAGES, setLanguage, t } from "../i18n/i18n";
import { useLanguage } from "../i18n/useLanguage";

/** Settings → Language: what the window is written in (kept with the app, not the song). */
export function LanguageSettings({ onError }: { onError: (message: string) => void }) {
  const language = useLanguage();

  const choose = async (next: string) => {
    if (!isLanguage(next)) return;
    setLanguage(next);
    const reply = await send({ type: "ui.setLanguage", language: next });
    if (!reply.ok) onError(reply.error);
  };

  return (
    <>
      <label className="settings-row">
        {/* In both, for someone who can't read the one Label is in now. */}
        <span>Language / 言語</span>
        <select value={language} onChange={(e) => void choose(e.target.value)}>
          {LANGUAGES.map((l) => (
            <option key={l.id} value={l.id} lang={l.id}>
              {l.name}
            </option>
          ))}
        </select>
      </label>
      {language !== "en" && <p className="settings-note">{t("The translation is in progress: texts not translated yet are in English.")}</p>}
    </>
  );
}
