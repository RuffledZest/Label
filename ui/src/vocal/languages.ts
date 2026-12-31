import { currentLanguage, t } from "../i18n/i18n.ts";

/** The languages a vocal track can be set to: Japanese and English, then the others its voice names. The one it
    has stays in the list even if its voice (another one now) doesn't name it. */
export function languageChoices(named: readonly string[] | undefined, current: string): string[] {
  const others = new Set([...(named ?? []), current]);
  others.delete("ja");
  others.delete("en");
  return ["ja", "en", ...[...others].sort()];
}

/** A language's name in the window's language ("zh": "Chinese"); its code when there is none. */
export function languageName(code: string): string {
  if (code === "ja") return t("Japanese");
  if (code === "en") return t("English");
  try {
    return new Intl.DisplayNames([currentLanguage()], { type: "language" }).of(code) ?? code;
  } catch {
    return code; // a voice may use a code of its own
  }
}
