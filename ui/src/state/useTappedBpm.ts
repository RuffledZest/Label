import { useSyncExternalStore } from "react";
import { isTapping, onTapped, tappedBpm } from "./tapTempo";

/** The tempo tapped so far, while tapping. */
export const useTappedBpm = () => useSyncExternalStore(onTapped, tappedBpm);

/** Whether the user is tapping it, from the first tap on. */
export const useTapping = () => useSyncExternalStore(onTapped, isTapping);
