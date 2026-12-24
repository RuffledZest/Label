const nameOf = (path: string) => path.split(/[\\/]/).at(-1)!.replace(/\.label$/i, "");
const folderOf = (path: string) => path.split(/[\\/]/).at(-2) ?? "";

/** The start screen's recent songs, newest first: each one's name and the folder it is in. */
export const recentPlaces = (paths: readonly string[], count = 6) => paths.slice(0, count).map((path) => ({ path, name: nameOf(path), folder: folderOf(path) }));

/** What the File menu lists: the newest songs but the open one, by name; two of the same name
    also say which folder they are in. */
export function recentEntries(paths: readonly string[], open: string | null, count = 5): { path: string; label: string }[] {
  const listed = paths.filter((p) => p !== open).slice(0, count);
  return listed.map((path) => {
    const name = nameOf(path);
    const twice = listed.some((other) => other !== path && nameOf(other) === name);
    return { path, label: twice ? `${name} (${folderOf(path)})` : name };
  });
}
