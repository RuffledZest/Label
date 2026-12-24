/** Label's mark: an L of two notes on a piano roll (tools/package/linux/icon.svg, without its tile). */
export function Mark({ size }: { size: number }) {
  return (
    <svg width={size} height={size} viewBox="62 56 144 144" aria-hidden="true" className="app-mark">
      <rect x="70" y="56" width="42" height="144" rx="13" fill="#f3f0e9" />
      <rect x="122" y="158" width="72" height="42" rx="13" fill="#e8b04a" />
    </svg>
  );
}
