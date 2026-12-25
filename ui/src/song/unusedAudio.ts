// "Remove Unused Audio…" from the File menu; UnusedAudioDialog answers.
const requests = new EventTarget();

export const requestUnusedAudio = () => void requests.dispatchEvent(new Event("open"));

export function onUnusedAudioRequest(handler: () => void) {
  requests.addEventListener("open", handler);
  return () => requests.removeEventListener("open", handler);
}
