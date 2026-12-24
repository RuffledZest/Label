// A problem report as text, and the address of a new issue with it filled in. No React here, so
// tests/ui can run it.

/** The longest address Windows hands to a browser is a little over 2000 characters. */
export const maxUrl = 1900;

export function reportText(happened: string, system: string, crash: string | null): string {
  const part = (title: string, body: string) => `### ${title}\n\n${body}`;
  const code = (text: string) => "```\n" + text.replace(/```/g, "'''") + "\n```";
  return [
    part("What happened", happened.trim() || "(please describe what you did and what went wrong)"),
    part("Computer", code(system)),
    ...(crash ? [part("Last crash", code(crash))] : []),
  ].join("\n\n");
}

// (Label refuses addresses with quotes in them: links::isProjectPage.)
const encode = (text: string) => encodeURIComponent(text).replace(/'/g, "%27");

/** The page for a new issue with the report in it; `fits` is false when it's too long for an address,
    and the page asks for it to be pasted instead. */
export function issueUrl(repository: string, report: string): { url: string; fits: boolean } {
  const page = (body: string) => `${repository}/issues/new?body=${encode(body)}`;
  const url = page(report);
  return url.length <= maxUrl ? { url, fits: true } : { url: page("(Paste the report here: Label has copied it.)"), fits: false };
}
