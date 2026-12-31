import type { AudioDeviceInfo } from "../bridge/protocol";

/** The most the panel's slider goes to (engine/daw/SoundDelay.h's longestMs). */
export const LONGEST_MS = 1000;
/** How long the flash stays lit. */
export const FLASH_MS = 90;
/** Where the slider starts for wireless headphones that weren't measured yet: about what many of them add. */
const BLUETOOTH_GUESS_MS = 250;

type Delays = Pick<AudioDeviceInfo, "outputLatencyMs" | "measuredDelayMs" | "bluetooth">;

/** What the bottom bar says: the measured delay, else the driver's figure, with a + where the real one is
    longer (Bluetooth: Windows doesn't know what the headphones add). */
export function shownDelay({ outputLatencyMs, measuredDelayMs, bluetooth }: Delays): string {
  if (measuredDelayMs !== null) return `${Math.round(measuredDelayMs)} ms`;
  return `${Math.round(outputLatencyMs)}${bluetooth ? "+" : ""} ms`;
}

/** Where calibrating starts. */
export const firstGuess = ({ outputLatencyMs, measuredDelayMs, bluetooth }: Delays): number =>
  clampDelay(measuredDelayMs ?? (bluetooth ? Math.max(BLUETOOTH_GUESS_MS, outputLatencyMs) : outputLatencyMs));

export const clampDelay = (ms: number): number => Math.min(LONGEST_MS, Math.max(0, Math.round(ms)));

export type Click = { number: number; agoMs: number; periodMs: number };

/** When click 0 would have left Label, from each click's news: news comes late by a little and never early,
    so the middle one of the last few is used. */
export function addClick(starts: number[], { number, agoMs, periodMs }: Click, now: number): number[] {
  return [...starts, now - agoMs - number * periodMs].slice(-7);
}

export function middle(values: number[]): number {
  const sorted = [...values].sort((a, b) => a - b);
  return sorted[Math.floor(sorted.length / 2)];
}

/** Whether the flash is lit at `now`: `delayMs` after each click left Label. */
export function isLit(start: number, periodMs: number, delayMs: number, now: number): boolean {
  const since = (((now - start - delayMs) % periodMs) + periodMs) % periodMs;
  return since < FLASH_MS;
}
