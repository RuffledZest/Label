/** Small line drawings for what a track plays, all on a 24-unit grid. */
const DRAWINGS: Record<string, string> = {
  vocal: "M12 3.5a3 3 0 0 1 3 3V11a3 3 0 0 1-6 0V6.5a3 3 0 0 1 3-3ZM5.5 10.5V11a6.5 6.5 0 0 0 13 0v-.5M12 17.5v3M8.5 20.5h7",
  keys: "M3.5 5.5h17v13h-17ZM9.2 5.5v13M14.8 5.5v13M7.3 5.5v7.2h3.8V5.5M12.9 5.5v7.2h3.8V5.5",
  bass: "M2.5 12c1.6-9 4.7-9 6.3 0s4.8 9 6.4 0 4.7-9 6.3 0",
  lead: "M2.5 16.5 8 7.5v9l5.5-9v9l5.5-9v9",
  pad: "M2.5 15c3-6 5-6 9.5-3s6.5 3 9.5-3M2.5 19c3-6 5-6 9.5-3s6.5 3 9.5-3M2.5 11c3-6 5-6 9.5-3s6.5 3 9.5-3",
  drums: "M3.5 9c0-2 3.8-3.5 8.5-3.500S20.5 7 20.5 9 16.7 12.5 12 12.5 3.5 11 3.5 9ZM3.5 9v7c0 2 3.8 3.5 8.5 3.500s8.5-1.5 8.5-3.500V9M8 12v7M16 12v7",
  audio: "M3 12h1.500M7 8.500v7M10.3 5v14M13.7 8v8M17 10v4M19.5 12H21",
};

export function TrackIcon({ name }: { name: string }) {
  return (
    <svg viewBox="0 0 24 24" className="track-icon" aria-hidden="true">
      <path d={DRAWINGS[name] ?? DRAWINGS.lead} />
    </svg>
  );
}
