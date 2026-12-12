// A voice's terms of use (VoiceTerms.tsx): when to remind the user to read them, and the requests
// to open them from anywhere (the clip's Voice menu, the reminder). No React here, so tests/ui
// can run it.
import type { VoiceTerms } from "../bridge/protocol";

/** Should the first-use reminder show for this voice? Not once its terms are read on this PC; not
    for a voice that came with nothing to read (unless its vocoder's licence is non-commercial). */
export function needsReminder(terms: Pick<VoiceTerms, "read" | "documents" | "vocoder">): boolean {
  if (terms.read) return false;
  return terms.documents.length > 0 || !!terms.vocoder?.nonCommercial;
}

/** The reminder's words. */
export function reminderText(terms: Pick<VoiceTerms, "name" | "documents" | "vocoder">): { lead: string; warning: string | null } {
  const warning = terms.vocoder?.nonCommercial ? `Its vocoder's licence limits commercial use.` : null;
  const lead = terms.documents.length > 0
    ? "comes with terms of use. Read them before you share music made with it."
    : "has no terms file of its own.";
  return { lead, warning };
}

/** The tabs of the terms dialog: the voice's files, then its vocoder's. */
export function termsTabs(terms: Pick<VoiceTerms, "documents" | "vocoder">) {
  return [
    ...terms.documents.map((d) => ({ ...d, group: "voice" as const })),
    ...(terms.vocoder?.documents ?? []).map((d) => ({ ...d, group: "vocoder" as const })),
  ];
}

// "Open this voice's terms" from anywhere; App shows the dialog.
const requests = new EventTarget();

export function requestVoiceTerms(path: string) {
  requests.dispatchEvent(new CustomEvent<string>("terms", { detail: path }));
}

export function onVoiceTermsRequest(handler: (path: string) => void) {
  const listener = (e: Event) => handler((e as CustomEvent<string>).detail);
  requests.addEventListener("terms", listener);
  return () => requests.removeEventListener("terms", listener);
}

// The end-to-end tests open a voice's terms directly (a voice that can't sing, so no menu offers it).
(globalThis as { __labelOpenVoiceTerms?: (path: string) => void }).__labelOpenVoiceTerms = requestVoiceTerms;
