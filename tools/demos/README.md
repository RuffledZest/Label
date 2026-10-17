# Demo songs

`make-demo-songs.mjs` builds two songs with a real voicebank through the same commands the UI
sends, so they show what Label sounds like after a change: "Sakura Sakura" (Japanese) and
"Amazing Grace" (English lyrics), with drums, bass, keys, pad and a tuned vocal.

```
node tools/demos/make-demo-songs.mjs "<voicebank folder>" "<output folder>"
```

Label must be running with the DevTools port (see tests/e2e/README.md). Only public-domain songs
go here, and the voicebank is the user's own: Label never ships or downloads voices.
