import type { KnownPlugin } from "../bridge/protocol";

/** A plugin's name in menus. When the same plugin is installed in two formats (Surge XT as VST3
    and as CLAP), each says which it is, so the two can be told apart. `withVendor` adds the
    maker (+ Track's menu). */
export function pluginMenuName(p: KnownPlugin, among: KnownPlugin[], withVendor = false): string {
  const twin = among.some((o) => o !== p && o.name === p.name && o.vendor === p.vendor && o.format !== p.format);
  const extras = [withVendor ? p.vendor || (twin ? "" : p.format) : "", twin ? p.format : ""].filter(Boolean);
  return extras.length ? `${p.name} (${extras.join(", ")})` : p.name;
}

/** Formats in order of preference when a plugin is installed in several. VST3 first: JUCE's VST3
    hosting is the more mature, and Label offers nothing CLAP-only yet (per-note modulation is
    still to come). */
const preferredFormats = ["VST3", "CLAP"];

/** Each plugin once for the menus (+ Track, + Effect), in its preferred format: the same plugin as
    VST3 and as CLAP does the same thing in Label, so listing both only makes people choose. Songs
    that use the other format still open with it. Keeps the list's order. */
export function onePerPlugin(plugins: KnownPlugin[]): KnownPlugin[] {
  const rank = (p: KnownPlugin) => {
    const i = preferredFormats.indexOf(p.format);
    return i < 0 ? preferredFormats.length : i;
  };
  const key = (p: KnownPlugin) => `${p.name} / ${p.vendor}`;
  const best = new Map<string, KnownPlugin>();
  for (const p of plugins) {
    const held = best.get(key(p));
    if (!held || rank(p) < rank(held)) best.set(key(p), p);
  }
  return plugins.filter((p) => best.get(key(p)) === p);
}
