// Reads a crash note from an installed Label: turns "Label.exe + 0x1a2b3c" into function names, with
// the .map files of the same release (build/package/<Name>-<version>-maps.zip, unpacked).
//   node tools/package/crash-lookup.mjs <note.txt> <folder with the .map files>
import fs from "node:fs";
import path from "node:path";
import { pathToFileURL } from "node:url";

/** A linker map: when it was linked, and its functions by place, in order. */
export function readMap(text) {
  const stamp = /Timestamp is ([0-9a-f]{8})/i.exec(text)?.[1]?.toLowerCase() ?? null;
  const base = BigInt("0x" + (/Preferred load address is ([0-9a-f]+)/i.exec(text)?.[1] ?? "0"));
  const functions = [];
  //  0001:00000230       ?play@Session@label@@QEAAXXZ 0000000140001230 f   Session.obj
  for (const m of text.matchAll(/^ [0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16}) f\b.*?(\S+)\s*$/gim))
    functions.push({ name: m[1], at: Number(BigInt("0x" + m[2]) - base), from: m[3] });
  functions.sort((a, b) => a.at - b.at);
  return { stamp, functions };
}

/** The function a place is in, or null before the first. */
export function functionAt(map, at) {
  let low = 0, high = map.functions.length;
  while (low < high) {
    const mid = (low + high) >> 1;
    if (map.functions[mid].at <= at) low = mid + 1;
    else high = mid;
  }
  return map.functions[low - 1] ?? null;
}

/** ?play@Session@label@@QEAAXXZ → label::Session::play. Templates and operators stay as they are. */
export function readable(name) {
  const m = /^\?([A-Za-z_]\w*)((?:@[A-Za-z_]\w*)*)@@/.exec(name);
  return m ? [...m[2].split("@").filter(Boolean).reverse(), m[1]].join("::") : name;
}

/** The note with a function after each place in a program there's a map for. */
export function lookUp(note, maps) {
  const program = /^(\S+)/.exec(note)?.[1];
  const build = /\(build ([0-9a-f]{8})\)/i.exec(note)?.[1]?.toLowerCase();
  const own = maps.get(program?.toLowerCase());
  const warning = own && build && own.stamp !== build ? `These maps are of another build (${own.stamp}, the note is from ${build}): the names below are wrong.\n\n` : "";
  // The place after a call is where it returns to: a byte before it is still in the caller.
  const lines = note.split(/\r?\n/).map((line) => {
    const m = /^(\d+): (.+)\.exe \+ 0x([0-9a-f]+)/i.exec(line);
    const map = m && maps.get(m[2].toLowerCase());
    if (!map) return line;
    const at = parseInt(m[3], 16) - (m[1] === "0" ? 0 : 1);
    const f = functionAt(map, at);
    return f ? `${line}  ${readable(f.name)} + 0x${(at - f.at).toString(16)}  [${f.from}]` : line;
  });
  return warning + lines.join("\n");
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const [file, folder] = process.argv.slice(2);
  if (!file || !folder) {
    console.error("node tools/package/crash-lookup.mjs <note.txt> <folder with the .map files>");
    process.exit(2);
  }
  const maps = new Map(fs.readdirSync(folder).filter((f) => f.endsWith(".map"))
    .map((f) => [path.basename(f, ".map").toLowerCase(), readMap(fs.readFileSync(path.join(folder, f), "latin1"))]));
  console.log(lookUp(fs.readFileSync(file, "utf8"), maps));
}
