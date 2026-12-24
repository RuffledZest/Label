import { useSyncExternalStore } from "react";
import { onTapped, tappedBpm } from "./tapTempo";

/** The tempo tapped so far, while tapping. */
export const useTappedBpm = () => useSyncExternalStore(onTapped, tappedBpm);
