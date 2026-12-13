import type { MenuItem } from "../components/Menu";

export type TakeCommand = { type: "clip.selectTake" | "clip.deleteTake"; take: number } | { type: "clip.keepTake" };

/** A MIDI clip's take menu (arranging step 6c): each take, the playing one checked, then delete
    and keep. Takes are numbered from 1, oldest first. */
export function takeMenuItems(takes: { count: number; current: number }, run: (command: TakeCommand) => void): MenuItem[] {
  const items: MenuItem[] = [];
  for (let i = 0; i < takes.count; i++)
    items.push({ label: `Take ${i + 1}`, checked: i === takes.current, onSelect: () => run({ type: "clip.selectTake", take: i }) });
  items.push({ separator: true });
  items.push({ label: `Delete Take ${takes.current + 1}`, onSelect: () => run({ type: "clip.deleteTake", take: takes.current }) });
  items.push({ label: "Keep Only This Take", onSelect: () => run({ type: "clip.keepTake" }) });
  return items;
}
