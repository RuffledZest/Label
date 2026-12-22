import { useSyncExternalStore } from "react";
import { currentLanguage, onLanguageChange, type Language } from "./i18n";

/** Draws again when the language changes. Called once, by the app: everything under it follows. */
export const useLanguage = (): Language => useSyncExternalStore(onLanguageChange, currentLanguage);
