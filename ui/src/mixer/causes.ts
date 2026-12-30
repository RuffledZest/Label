import type { CauseFinding } from "../bridge/protocol";
import { t } from "../i18n/i18n.ts";

/** "What's Causing This?…" was chosen: the menus ask, and the window draws the dialog (CausesDialog). */
let open = false;
const listeners = new Set<() => void>();

export function askWhatCauses(on = true) {
  open = on;
  listeners.forEach((l) => l());
}

export const causesAsked = {
  subscribe(listener: () => void) {
    listeners.add(listener);
    return () => void listeners.delete(listener);
  },
  current: () => open,
};

/** What is wrong with the sound, in the words it is complained about with. */
export const complaint = (id: CauseFinding["id"]) =>
  ({ peak: t("Too loud"), boom: t("Boomy"), mud: t("Muddy"), honk: t("Nasal"), harsh: t("Harsh"), sharp: t("Sharp") })[id];

/** Under this many dB either way a track makes no difference worth naming: a synth's own renders differ by as much. */
export const SLIGHT = 1;

/** "−4.2 dB", "+1.5 dB", "0 dB": what the mix does without a track (`without`: how much it falls). */
export function changeText(without: number): string {
  const db = Math.abs(without) >= 60 ? t("almost all of it") : `${Math.abs(without).toFixed(1)} dB`;
  if (Math.abs(without) < 0.05) return "0 dB";
  return Math.abs(without) >= 60 ? db : `${without > 0 ? "−" : "+"}${db}`;
}

/** The finding in a sentence. */
export function verdict(finding: CauseFinding): string {
  const [first, second] = finding.tracks;
  if (!first || finding.db <= -90) return t("There is no sound here in this range.");
  if (first.without >= 60) return t("Almost all of it is {name}.", { name: first.name });
  if (first.without >= SLIGHT) {
    if (second && second.without >= SLIGHT && second.without >= first.without / 2)
      return t("Mostly {first} and {second} together.", { first: first.name, second: second.name });
    return t("Mostly {name}.", { name: first.name });
  }
  const cancelling = finding.tracks.filter((x) => x.without <= -SLIGHT);
  if (cancelling.length) return t("No track stands out, but {name} cancels part of the others: without it, this gets louder.", { name: cancelling[cancelling.length - 1].name });
  return t("No track stands out: it is spread over all of them.");
}

/** How long each row's bar is, 0 to 1, against the track that matters most. */
export const barLength = (without: number, finding: CauseFinding) =>
  Math.abs(without) / Math.max(SLIGHT, ...finding.tracks.map((x) => Math.abs(x.without)));
