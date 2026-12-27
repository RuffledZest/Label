import type { GuidePlace } from "./GuideDialog";

/** Opens the guide at a place, for a "?" anywhere in the window. The window says how; the Label Vocal
    plugin has no guide, and says nothing. */
let show: ((place: GuidePlace) => void) | null = null;

export function guideOpensWith(opener: (place: GuidePlace) => void) {
  show = opener;
  return () => {
    show = null;
  };
}
export const canOpenGuide = () => show !== null;
export const openGuideAt = (place: GuidePlace) => show?.(place);
