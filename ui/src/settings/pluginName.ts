import type { KnownPlugin } from "../bridge/protocol";

/** A plugin's name in menus. When the same plugin is installed in two formats (Surge XT as VST3
    and as CLAP), each says which it is, so the two can be told apart. `withVendor` adds the
    maker (+ Track's menu). */
export function pluginMenuName(p: KnownPlugin, among: KnownPlugin[], withVendor = false): string {
  const twin = among.some((o) => o !== p && o.name === p.name && o.vendor === p.vendor && o.format !== p.format);
  const extras = [withVendor ? p.vendor || (twin ? "" : p.format) : "", twin ? p.format : ""].filter(Boolean);
  return extras.length ? `${p.name} (${extras.join(", ")})` : p.name;
}
