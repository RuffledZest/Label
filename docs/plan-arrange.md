# Arranging and editing: plan (12 Dec 2026)

The stage after Vocal Pro in the order decided on 8 Dec (`docs/plan-m7.md` "Decided": "arranging
and editing: tempo/time-signature changes along the song, folder tracks and groups, crossfades,
slip/ripple editing, clip gain, time-stretch and pitch-shift, MIDI CC lanes, groove quantize").
Editing should work the way people coming from any studio DAW expect. Tempo changes along the song
were brought forward into Vocal Pro (step 6, done). This draft also carries the v1 editing items
`docs/feature-spec.md` lists that aren't built yet (fades, normalize, reverse, templates).

Steps 1 and 2 are merged (#86, #96); step 3's markers (#97) and sections are built; the
decisions at the end were taken on 12 Dec 2026.

## What's there today

- **Clips:** move, trim, split, duplicate, copy/paste, delete, snap to grid, zoom (`clip.*`).
  Audio clips have a gain in the song state (`gainDb`), but nothing in the UI changes it. No fades,
  except inside take folders (`daw/Takes`: comps crossfade their joins). No normalize or reverse.
- **Tempo:** a tempo map with a lane under the ruler (Vocal Pro step 6). **Time signature:** one
  per song (`timeSignature.set`); an import with several keeps the first, and says so.
- **Tracks:** audio, instrument, vocal, bus; colour (picked automatically), rename, delete.
  Track order is the order of adding: there's no reorder, no folder tracks, no groups.
- **Piano roll:** draw, move, resize, delete, quantize (to the grid), velocity lane; vocal tracks
  also have the Sounds lane and expression curves. No note copy/paste, split or merge, no CC or
  pitch-bend lanes, no swing.
- **Recording:** audio takes with comping (M5), MIDI from keyboards and musical typing (#72, #76-#83
  if merged). Loop recording into MIDI takes isn't there (Tracktion can do it; Label would need
  to show and switch takes, and save them).
- **No** markers, sections, templates, key-command editor or undo history panel.

## Steps (recommended order)

1. **Fades, clip gain, normalize, reverse** (audio clips; the v1 gaps first). *Built 12 Dec
   (branch pc/arrange-fades), with the recommended defaults below, each a setting.*
   - Fade handles at a clip's top corners: drag for length, right-click for the curve (linear,
     convex, concave, S). Overlapping audio clips on one track crossfade over their overlap.
   - A gain handle on the clip (drag up/down; double-click to type dB); the waveform follows it.
   - Normalize sets the clip's gain so its peak reaches a target. Reverse plays it backwards
     (Tracktion's clips do it without touching the file).
   - `project.json` gets fades, curve, gain and reverse, with a migration; golden audio for each.
2. **Time-signature changes along the song**, in the tempo lane's row or a second row beside it.
   *Built 12-13 Dec (branch pc/arrange-timesig): a Signature lane under the tempo lane. A change
   sets the beats in its bars; the beat note (the bottom number) stays the song's own, because
   notes, clips and automation are kept in beats and a different beat note mid-song would play
   every later note at another length. Changing the bottom number changes it for the whole song.
   Mixed beat notes (4/4 to 6/8) can come later, with the notes converted. Left for step 6: the
   piano roll's bar lines (it draws one bar length from the clip's start).*
   *Piano roll bar lines built 14 Dec (branch pc/pianoroll-bars, ui/src/pianoroll/bars.ts): the
   note editor draws and numbers the song's bars (time-signature changes, and a clip that starts
   partway through a bar), and a clip grown by its notes ends on a song bar line. Snapping stays
   in the clip's beats, which match the song's when the clip starts on a beat.*
   The ruler, grid, bar numbers, the piano roll, MIDI import/export and the AI's bar counting
   follow (they already use the tempo map). Migration: one signature becomes a one-entry list.
3. **Markers and sections.** A marker lane (named, coloured; jump with keys). A section is the
   stretch between two markers: duplicate, move or delete a whole chorus. That means every
   track's clips, the tempo and automation in that stretch, in one undo step.
   *Markers built 13 Dec (step 3a, branch pc/arrange-markers): a Markers lane above Tempo, M to
   add at the playhead, , and . to jump, nine colours, kept in beats (a tempo change keeps them on
   their bars), saved as an optional "markers" list (no version bump: older builds open these
   songs and play them the same), MIDI marker events, and the AI's set_marker.*
   *Sections built 13 Dec (step 3b, branch pc/arrange-sections, daw/Sections): duplicate, delete,
   move (before another marker, or to the end) from the marker's editor or Ctrl+D / Alt+Left/Right
   on it, and the AI's edit_section. Worked out in beats: the song is cut at the edges, each thing
   gets its new beat or a copy, the tempo map and time signatures are rebuilt, then everything is
   put at its new time; one undo step. The last marker's section runs to the end of the content,
   rounded up to a bar. With time-signature changes in the song, sections must start and end on
   bar lines (refused otherwise, saying so).*
4. **Track order and folders.** Drag headers to reorder (the mixer follows). Choose a track's
   colour. Folder tracks, which collapse and sum their tracks (a folder is a bus with its own
   fader).
   *Order and colour built 13 Dec (step 4a, branch pc/arrange-tracks, daw/TrackOrder): drag a
   header (a line shows where it lands, Escape cancels), Alt+Up/Down on a track's name, and the
   colour bar's menu (eight colours, Move Up/Down). Tracktion's moveTrack keeps the song's own
   tempo, marker and chord tracks first; the mixer and project.json follow the edit's order, so
   no format change. Folder tracks are step 4b (a format bump: older builds must refuse songs
   with folders).*
   *Folders built 13 Dec (step 4b, branch pc/arrange-folders, daw/Folders): Tracktion's submix
   folder track (its tracks sum through its volume and pan; mute and solo follow), one level deep,
   no buses inside. Format 11 ("kind": "folder" entries, a track's "folder" index). In: drag onto a
   folder's lower half or between its tracks, Alt+Up/Down (stepping in and out), the colour bar's
   menu (New Folder With This Track, Move Into, Take Out Of); a collapse arrow (saved, not an undo
   step); the lane shows its tracks' clips; a mixer strip with its meter; Unpack or Delete (with its
   tracks). Label keeps folder names itself (Tracktion clears "Folder N" names). Not yet: folder
   automation lanes, stems per folder, the AI seeing folders.*
   *Folder automation lanes built 14 Dec (branch pc/folder-automation): a folder has Volume and
   Pan lanes, drawn and played like the master's (no Touch/Latch/Write: "Folder" shows where a
   track's mode is); the A button on its header; sections copy and move its curves; saved as the
   folder entry's optional "automation" (no format bump: older builds ignore it).*
   *Stems by folder built 14 Dec (branch pc/export-folder-stems): Export → "Stems by folder" writes
   one file per folder (its tracks that sound, through the folder's fader and pan, named after it),
   one per track outside folders and one per bus (project.export what "folderStems").*
   *The AI with folders built 14 Dec (branch pc/ai-folders): it already saw them in get_song; now
   add_folder, move_track, unpack_folder and set_track_colour let it group, order and colour
   tracks (docs/plan-ai.md).*
5. **Slip, ripple, nudge.** Move a clip's content inside it (a modifier while dragging). A ripple
   switch: moving, deleting or trimming a clip shifts what's after it on that track. Arrow keys
   nudge the selection by a grid step.
   *Built 13 Dec (branch pc/arrange-ripple, daw/Ripple): the Ripple switch is a song mode (saved,
   optional "playback.ripple"; not an undo step), applied by the engine to clip.move (group and
   single), clip.trim (by how far the end moved), clip.delete and clip.cut (gaps close, later
   ones first), take folders included, so the AI's edits ripple too. ← / → nudge the selection to
   the next grid line (Alt: 10 ms). Ctrl+Alt+drag slips (clip.trim with only the offset; "Slip
   Clip"); not on take folders. Not yet: rippling paste and duplicate.*
   *Ripple paste and duplicate built 14 Dec (branch pc/arrange-ripple-paste): with Ripple on, a
   paste or duplicate goes in as an insert: on each track the new clips land on, what starts at or
   after them moves later by the group's length first (tracks stay lined up), in the same undo
   step. A clip that starts before the insert point and runs past it stays (the new clip overlaps
   it), as with ripple off.*
6. **Piano roll and MIDI.** Note copy/paste, split and merge; quantize strength and swing; a CC
   lane (mod wheel, expression, sustain, any number) and a pitch-bend lane on MIDI clips; MIDI
   takes from loop recording (Stage 2's leftover: show, switch, keep).
   *6a built 13 Dec (branch pc/arrange-notes, ui/src/pianoroll/noteEdits.ts): Ctrl+C / X / V notes
   (also between clips; a paste lands at the playhead inside the clip, else right after the
   copied notes), Ctrl+D duplicate, S split at the playhead (vocal: the second part holds the
   sound, "+"), J join (per pitch, gaps filled), and Quantize's menu: strength 100/75/50/25%,
   swing up to 100% (every second grid line a third of a step later). The AI's transform_notes
   takes quantize_swing (same formula). Next: 6b CC and pitch-bend lanes, 6c MIDI takes.*
   *6b built 13 Dec (branch pc/arrange-cc, daw/Controllers, ui/src/pianoroll/controllers.ts): lanes
   under instrument clips' notes as tabs (Velocity, Mod wheel, Expression, Sustain, Pitch bend,
   More: named CCs and any CC number); a stroke puts one event per grid line, and the value in
   effect after it (or the lane's resting value) comes back where it ends; Alt- or right-drag
   erases. MIDI units (CC 0-127, bend -8192..8191), stored as Tracktion's controller events, so
   they play, record and copy with the clip. Optional "controllers" per clip in project.json
   (no format bump); clip.setControllers (one undo step per lane); MIDI export writes them, a
   trimmed clip starting with the value in effect. Not yet: CCs from imported MIDI files, the AI
   editing lanes.*
   *CCs from imported MIDI files built 14 Dec (branch pc/midi-import-cc): an imported MIDI file's
   instrument parts bring their CCs (0-119; channel-mode messages left out) and pitch bend as the
   clip's lanes, in the song's beats like the notes; a value set before the clip starts is put at
   its start. Vocal parts take none. Export then import gives the lanes back.*
   *6c built 13 Dec (branch pc/arrange-midi-takes, daw/MidiTakes, ui/src/arrange/ClipTakes.tsx):
   recording with looping on keeps each MIDI pass as a take of one clip (Tracktion's takes mode,
   turned into Label's own takes once the recording lands, in the same "Record" undo step). MIDI
   already under the loop gives up that stretch and becomes the first take, so nothing is lost.
   The playing take is the clip's own notes and lanes (piano roll, playback and export unchanged);
   the others are kept on the clip and saved as optional "takes"/"take" in project.json (no format
   bump). A "Take 2/3" badge on the clip opens its menu: play another take, delete this one, keep
   only this one (clip.selectTake / deleteTake / keepTake, one undo step each). Audio Settings →
   MIDI → "Each pass is a take" (on by default) brings back merging passes. Not yet: the AI
   choosing takes, comping MIDI takes.*
   *The AI and steps 6b/6c, built 14 Dec (branch pc/ai-lanes-takes): get_song lists a clip's lanes
   and takes (count, playing; numbered from 1), get_notes its lanes as [beat, value] pairs;
   set_lane draws one lane (clip.setControllers), choose_take plays, deletes or keeps only a take
   (deleting asks the user first, as deleting their clips does).*
7. **Workflow:** song and track templates (New from template), a key-command editor (with
   "reset to defaults", so nothing can be lost), an undo history panel.
   *7a built 13 Dec (branch pc/arrange-workflow, ui/src/history): Edit → Undo History…
   (Ctrl+Alt+Z) lists every step by name, oldest first, from "Song opened"; the current one is
   marked and undone ones stay dimmed until a new edit replaces them. A click goes back or forward
   to just after that step (edit.jump: several undos or redos at once). The song state carries
   history { undo (newest 100), redo, earlier }. Next: 7b templates, 7c key-command editor.*
   *7b built 13 Dec (branch pc/arrange-templates, daw/Templates, ui/src/templates): File → New
   from Template… and the empty song's chips start a song from a built-in template (Song: vocal,
   keys, bass, pad; Vocal only; Instrumental: keys, bass, lead, pad) or one of the user's own.
   File → Save as Template… saves the song as it is, audio included, as a .label bundle in Label's
   local app-data Templates folder (the song itself stays put); a new song from it is an untitled
   copy, so its saves never touch the template. template.list / save (code "exists" unless
   overwrite) / delete; project.new { template }. Next: track templates, then 7c.*
   *7b part 2 built 14 Dec (branch pc/arrange-track-templates): a track's colour-bar menu → Save
   as Track Template… keeps its setup (kind, instrument, effects with their settings, volume, pan,
   name, colour; not clips, automation, sends or inputs) as XML in Templates/Tracks; + Track lists
   them ("Template: name") and adds a copy with new ids at the end, one undo step. Folders and
   buses can't be saved. trackTemplate.list / save (code "exists" unless overwrite) / delete;
   track.add { template }. Replacing a song template writes the new one aside and swaps it in
   (templates::replaceBundle). + Track → Track Templates… (once there are some) lists them: click
   one to add it, Delete… asks, then removes it.*
   *7c built 13 Dec (branch pc/arrange-keys, ui/src/keys): Settings → Shortcuts lists every
   app-wide command (keys/keymap.ts: id, group, default keys, needs a selection, repeats) with its
   keys; Change waits for the next key press, a key in use says which command has it and moves
   only on "Use it here", Reset per command and Reset All to Defaults. App.tsx's handler, the
   menus, the transport's tooltips and the shortcut sheet all read the keymap; Label's settings
   keep only the changes (keys.get / keys.set). Not yet: the piano roll's own keys.*
   *The piano roll's keys built 14 Dec (branch pc/keys-piano-roll): its commands (select all, copy,
   cut, paste, duplicate, delete, split, join, quantize, the Vocal Editor's two tools) are keymap
   commands with scope "pianoRoll", listed and changed in Settings → Shortcuts like the rest. Two
   commands clash when both would act at once: app-wide ones always, the piano roll's with each
   other and with app-wide ones that still act while it's open (play, undo; not the clip commands,
   which wait). Escape and the arrows stay fixed.*
8. **Done when:** a song arranged from scratch uses each of the above. Two sections are
   rearranged with sections, and a part is comped with fades. The result plays, exports and
   reopens the same. Every format change ships a migration, with golden audio for fades and gain.

Time-stretch and pitch-shift of audio clips are left out on purpose. They're the hardest engine
work (warp markers, quality) and deserve a stage of their own, after the mixer.

## Decided (12 Dec 2026)

All five as recommended:

1. The steps in the order listed (fades and gain first).
2. The behaviour defaults below, each with a setting (step 1 ships them).
3. Folder tracks sum: a folder is a bus, and its fader turns its whole section up or down.
4. Time-stretch and pitch-shift get a stage of their own, after the mixer. Until then audio clips
   play as recorded, loops included (#93).
5. The key-command editor comes in this stage, with "reset to defaults".

## Decisions as they were put

1. **Order of the steps** above (fades and gain first because they're v1 gaps), or time
   signatures first. Recommendation: as listed.
2. **Behaviour defaults**, each with a setting, as agreed for questions like these (12 Dec):
   - overlapping audio clips crossfade automatically: **on**;
   - a short fade (about 5 ms) at every audio clip's edges, so cuts never click: **on**;
   - ripple editing: **off** (a switch in the toolbar);
   - normalize target: **-1 dB peak**.
3. **Folder tracks sum** (they're buses), or only group and collapse. Recommendation: sum. A
   folder's fader then turns its whole section up or down.
4. **Time-stretch and pitch-shift** wait for their own stage (recommended), or come in here.
5. **Key-command editor in this stage** (recommended, with reset), or later.
