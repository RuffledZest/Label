import { t } from "../i18n/i18n";

/** What a chord of CHORDS (noteTools.ts) is called, in the window's language. */
export const chordName = (id: string) =>
  ({
    key: t("Triad in key"),
    key7: t("Seventh in key"),
    major: t("Major"),
    minor: t("Minor"),
    major7: t("Major 7th"),
    minor7: t("Minor 7th"),
    dominant7: t("Dominant 7th"),
    sus2: t("Suspended 2nd"),
    sus4: t("Suspended 4th"),
    diminished: t("Diminished"),
    augmented: t("Augmented"),
    fifth: t("Fifth"),
    octave: t("Octave"),
  })[id] ?? id;
