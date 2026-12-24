// When an earlier version of the song was saved, in words (VersionsDialog). No React here, so
// tests/ui can run it.

/** The days between two times, by the calendar: 0 the same day, 1 the day before. */
function daysBefore(then: Date, now: Date) {
  const day = (d: Date) => Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()) / 86_400_000;
  return day(now) - day(then);
}

/** Versions by the day they were saved, newest first as they come: the day in words, and each one's time. */
export function byDay(versions: { id: string; savedAt: string }[], now: Date, language: string) {
  const relative = new Intl.RelativeTimeFormat(language, { numeric: "auto" });
  const time = new Intl.DateTimeFormat(language, { hour: "numeric", minute: "2-digit" });
  const days: { day: string; versions: { id: string; time: string }[] }[] = [];

  for (const v of versions) {
    const then = new Date(v.savedAt);
    const ago = daysBefore(then, now);
    const sameYear = then.getFullYear() === now.getFullYear();
    const words = ago === 0 || ago === 1
      ? relative.format(-ago, "day")
      : new Intl.DateTimeFormat(language, { weekday: "long", month: "long", day: "numeric", ...(sameYear ? {} : { year: "numeric" }) }).format(then);
    const day = words.charAt(0).toLocaleUpperCase(language) + words.slice(1);
    if (days.at(-1)?.day !== day) days.push({ day, versions: [] });
    days.at(-1)!.versions.push({ id: v.id, time: time.format(then) });
  }
  return days;
}
