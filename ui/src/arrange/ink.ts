/** Text on a full patch of a colour (#rrggbb): near-black or white, whichever reads better (WCAG contrast). */
export function inkOn(colour: string): string {
  const channel = (at: number) => {
    const c = parseInt(colour.slice(at, at + 2), 16) / 255;
    return c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4;
  };
  const light = 0.2126 * channel(1) + 0.7152 * channel(3) + 0.0722 * channel(5);
  return light > 0.18 || Number.isNaN(light) ? "#0c0c0e" : "#ffffff";
}
