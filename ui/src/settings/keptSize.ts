/** How Settings shows the size of what Label keeps on disk, such as sung phrases.

    Megabytes of 1024 × 1024 bytes, as the "1 GB" limits the notes name are 1024 × 1024 × 1024 bytes
    (engine/daw/SungPhrases.h): a full folder reads as 1024 MB of up to 1 GB, not 1074. Rounded up, so
    anything kept shows as at least 1 MB, and never more than the limit, even while the folder is
    briefly over it. No React here: tests/ui/keptSize.test.ts. */

const MB = 1024 * 1024;
export const GB = 1024 * MB;

export function keptMegabytes(bytes: number, limitBytes = GB): number {
  if (!(bytes > 0)) return 0;
  return Math.ceil(Math.min(bytes, limitBytes) / MB);
}
