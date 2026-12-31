import { askWhatCauses } from "../mixer/causes";
import { useMemo, useRef } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { Command, ProjectState } from "../bridge/protocol";
import { transport } from "./transport";
import { dawProjectNotice } from "./dawProject";
import { requestUnusedAudio } from "../song/unusedAudio";
import { tapTempo } from "./tapTempo";
import { tempoPoints } from "../arrange/time";
import { addMarkerAtPlayhead } from "../arrange/MarkerLane";
import { markerFrom } from "../arrange/markers";
import { canRepeat, repeatLength } from "../arrange/repeats";

export type SwitchCommand = Extract<Command, { type: "project.new" | "project.open" | "project.openVersion" }>;

type Deps = {
  project: ProjectState | null;
  /** Selected clips, the most recently clicked last. */
  selection: string[];
  setSelection: (ids: string[]) => void;
  /** The track the user is on (state/currentTrack.ts). */
  currentTrack: string | null;
  report: (reply: { ok: boolean; error?: string; warnings?: string[] }) => void;
  /** New/Open go through the unsaved-changes check. */
  switchSong: (command: SwitchCommand) => Promise<void>;
  openAudioSettings: () => void;
  openExport: () => void;
  toggleMixer: () => void;
  toggleBrowser: () => void;
  browseInstruments: () => void;
  toggleEffects: () => void;
  openPlugins: () => void;
  openShortcuts: () => void;
  openFinder: () => void;
  openHistory: () => void;
  openTemplates: () => void;
  openSaveTemplate: () => void;
  openAbout: () => void;
  openCredits: () => void;
  openNotes: () => void;
  openVersions: () => void;
  openGuide: () => void;
  reportProblem: () => void;
  joinDiscord: () => void;
  toggleMusicalTyping: () => void;
};

/** Everything the menus and keyboard shortcuts can do, in one place so they never drift apart. */
export function useActions(deps: Deps) {
  const ref = useRef(deps);
  ref.current = deps;

  return useMemo(() => {
    const d = () => ref.current;
    /** The top track holding a selected clip: a paste lands there. */
    const topSelectedTrack = () => {
      const ids = new Set(d().selection);
      return d().project?.tracks.find((t) => t.clips.some((c) => ids.has(c.id)))?.id;
    };
    const selected = () => (d().selection.length ? { ids: [...d().selection] } : null);
    const run = async (command: Command) => {
      const reply = await send(command);
      d().report(reply);
      return reply;
    };

    return {
      newSong: () => d().switchSong({ type: "project.new" }),
      newFromTemplate: () => d().openTemplates(),
      /** Starts a song from template `id` (asks about unsaved changes first). */
      startFromTemplate: (id: string) => d().switchSong({ type: "project.new", template: id }),
      saveAsTemplate: () => d().openSaveTemplate(),
      open: () => d().switchSong({ type: "project.open" }),
      openZip: () => d().switchSong({ type: "project.open", zip: true }),
      openRecent: (path: string) => d().switchSong({ type: "project.open", path }),
      /** Sets the tempo at the playhead (as the tempo box does) from taps in time with the music. */
      tapTempo: () => {
        const p = d().project;
        if (!p) return;
        const segments = tempoPoints({ bpm: p.bpm, timeSignature: p.timeSignature, tempos: p.tempos, meters: p.timeSignatures });
        const now = transport.positionNow();
        const index = Math.max(0, segments.filter((s) => s.time <= now + 1e-9).length - 1);
        const { bpm, secondsPerBeat } = segments[index];
        tapTempo((bpm * secondsPerBeat) / 60, (tapped) => run({ type: "tempo.set", bpm: tapped, index }));
      },
      save: () => run({ type: "project.save" }),
      saveAs: () => run({ type: "project.saveAs" }),
      saveVersion: () => run({ type: "project.saveVersion" }),
      importAudio: () => run({ type: "project.import" }),
      audioSettings: () => d().openAudioSettings(),
      exportSong: () => d().openExport(),
      toggleMixer: () => d().toggleMixer(),
      toggleBrowser: () => d().toggleBrowser(),
      /** The browser, open at its instruments. */
      browseInstruments: () => d().browseInstruments(),
      toggleEffects: () => d().toggleEffects(),
      plugins: () => d().openPlugins(),
      shortcuts: () => d().openShortcuts(),
      findCommand: () => d().openFinder(),
      history: () => d().openHistory(),
      about: () => d().openAbout(),
      credits: () => d().openCredits(),
      songNotes: () => d().openNotes(),
      whatCauses: () => askWhatCauses(),
      versions: () => d().openVersions(),
      unusedAudio: requestUnusedAudio,
      guide: () => d().openGuide(),
      reportProblem: () => d().reportProblem(),
      joinDiscord: () => d().joinDiscord(),
      exportMidi: async () => {
        const reply = await send({ type: "project.exportMidi" });
        if (reply.ok && reply.path) d().report({ ok: true, warnings: [`Saved ${reply.path}`] });
        else d().report(reply);
      },
      exportZip: async () => {
        const reply = await send({ type: "project.exportZip" });
        if (!reply.ok || !reply.path) return d().report(reply);
        const needs = (reply.voices ?? 0) + (reply.plugins ?? 0) > 0;
        d().report({ ok: true, warnings: [t(needs ? "Saved {path}. Its voices and plugins aren't in it: a note inside lists them." : "Saved {path}.", { path: reply.path })] });
      },
      exportDawProject: async () => {
        const reply = await send({ type: "project.exportDawProject" });
        if (reply.ok && reply.path) d().report({ ok: true, warnings: dawProjectNotice(reply.path, reply.leftOut ?? []) });
        else d().report(reply);
      },
      musicalTyping: () => d().toggleMusicalTyping(),
      /** Stuck notes: every instrument stops every note. */
      midiPanic: () => run({ type: "midi.panic" }),
      /** Shift+R: what was just played, recording or not, becomes a clip (selected). */
      captureMidi: async () => {
        const reply = await send({ type: "midi.capture" });
        if (reply.ok) d().setSelection(reply.ids);
        d().report(reply);
      },
      undo: () => run({ type: "edit.undo" }),
      redo: () => run({ type: "edit.redo" }),

      cut: () => {
        const ids = selected();
        if (ids) return run({ type: "clip.cut", ...ids });
      },
      copy: () => {
        const ids = selected();
        if (ids) return run({ type: "clip.copy", ...ids });
      },
      /** At the playhead, on the selected clips' top track (else where they were copied from). */
      paste: async () => {
        const reply = await send({ type: "clip.paste", trackId: topSelectedTrack(), start: transport.positionNow() });
        if (reply.ok) d().setSelection(reply.ids);
        d().report(reply);
      },
      duplicate: async () => {
        const ids = selected();
        if (!ids) return;
        const reply = await send({ type: "clip.duplicate", ...ids });
        if (reply.ok) d().setSelection(reply.ids);
        d().report(reply);
      },
      /** Unmutes when every selected clip is muted, else mutes them all. */
      muteClips: () => {
        const ids = selected();
        if (!ids) return;
        const clips = d().project?.tracks.flatMap((t) => t.clips).filter((c) => ids.ids.includes(c.id)) ?? [];
        return run({ type: "clip.setMuted", ...ids, on: !clips.every((c) => c.muted) });
      },
      joinClips: async () => {
        const ids = selected();
        if (!ids) return;
        const reply = await send({ type: "clip.join", ...ids });
        if (reply.ok) d().setSelection([reply.id]);
        d().report(reply);
      },
      /** Repeats the selected clips up to the next clip (repeats.ts); if all of them do, they stop. */
      repeatClips: async () => {
        const tracks = d().project?.tracks ?? [];
        const chosen = new Set(d().selection);
        const clips = tracks.flatMap((track) => track.clips.filter((c) => chosen.has(c.id)).map((clip) => ({ clip, track })));
        if (!clips.length) return;
        if (clips.every((c) => c.clip.loop)) return run({ type: "clip.unloop", ids: clips.map((c) => c.clip.id) });
        const songEnd = Math.max(0, ...tracks.flatMap((track) => track.clips.map((c) => c.start + c.length)));
        const able = clips.filter(({ clip, track }) => !clip.loop && canRepeat(clip, track.kind === "vocal"));
        // One that can't is sent as it is, for the engine to say why.
        if (!able.length) return run({ type: "clip.loop", loops: [{ id: clips.find((c) => !c.clip.loop)!.clip.id, length: 1 }] });
        const loops = able.flatMap(({ clip, track }) => {
          const length = repeatLength(clip, track.clips, songEnd);
          return length === null ? [] : [{ id: clip.id, length }];
        });
        if (!loops.length) return d().report({ ok: false, error: "There's no room to repeat it: another clip starts where it ends." });
        await run({ type: "clip.loop", loops });
      },
      deleteClip: () => {
        const ids = selected();
        if (ids) return run({ type: "clip.delete", ...ids });
      },
      /** Splits the selected clips under the playhead; with nothing selected, every clip there
          (but a frozen track's, which can't be edited). */
      split: async () => {
        const time = transport.positionNow();
        const chosen = new Set(d().selection);
        const ids = (d().project?.tracks ?? [])
          .flatMap((t) => (chosen.size ? t.clips.filter((c) => chosen.has(c.id)) : t.frozen ? [] : t.clips))
          .filter((c) => time > c.start && time < c.start + c.length)
          .map((c) => c.id);
        if (!ids.length) return d().report({ ok: false, error: "Place the playhead inside the clip to split it." });
        await run({ type: "clip.split", ids, time });
      },
      selectAll: () => d().setSelection(d().project?.tracks.flatMap((t) => t.clips.map((c) => c.id)) ?? []),

      togglePlay: () => run({ type: "transport.toggle", heard: transport.heard() }),
      /** Records into every armed track; pressed again (or Space), stops and keeps the takes. */
      record: () => run({ type: "transport.record" }),
      toggleCountIn: () => {
        const project = d().project;
        if (project) run({ type: "transport.setCountIn", on: !project.countIn });
      },
      toggleRipple: () => {
        const project = d().project;
        if (project) run({ type: "edit.setRipple", on: !project.ripple });
      },
      togglePunch: () => {
        const project = d().project;
        if (project) run({ type: "transport.setPunch", on: !project.punch });
      },
      toggleLoop: () => {
        const project = d().project;
        if (project) return run({ type: "transport.setLoop", on: !project.loop });
      },
      /** Like Logic's A: closes every open automation lane, or opens the lanes that have curves
          (else Volume on the selected clips' track, or on every track when nothing is selected). */
      toggleAutomation: async () => {
        const project = d().project;
        if (!project) return;
        const owners = [...project.tracks, { id: "master", automation: project.master.automation }];
        const open = owners.flatMap((t) => t.automation.lanes.filter((l) => l.shown).map((l) => ({ track: t.id, key: l.key })));
        if (open.length) {
          for (const o of open) await send({ type: "automation.show", trackId: o.track, key: o.key, on: false });
          return;
        }
        let toOpen = owners.flatMap((t) => t.automation.lanes.filter((l) => l.points.length).map((l) => ({ track: t.id, key: l.key })));
        if (!toOpen.length) {
          const selectedTrack = topSelectedTrack();
          toOpen = project.tracks
            .filter((t) => (selectedTrack ? t.id === selectedTrack : true))
            .map((t) => ({ track: t.id, key: t.automation.volume }));
        }
        for (const o of toOpen) d().report(await send({ type: "automation.show", trackId: o.track, key: o.key, on: true }));
      },
      muteTrack: () => {
        const track = d().project?.tracks.find((t) => t.id === d().currentTrack);
        if (track) return run({ type: "track.setMute", id: track.id, on: !track.mute });
        else d().report({ ok: false, error: t("Click a track's header first.") });
      },
      soloTrack: () => {
        const track = d().project?.tracks.find((t) => t.id === d().currentTrack);
        if (track) return run({ type: "track.setSolo", id: track.id, on: !track.solo });
        else d().report({ ok: false, error: t("Click a track's header first.") });
      },
      toggleMetronome: () => {
        const project = d().project;
        if (project) return run({ type: "metronome.set", on: !project.metronome });
      },
      goToStart: () => goToTime(0),
      goToTime,
      /** A marker at the playhead (on the nearest beat), its name field open. */
      addMarker: () => {
        const p = d().project;
        if (!p) return;
        addMarkerAtPlayhead({ bpm: p.bpm, timeSignature: p.timeSignature, tempos: p.tempos, meters: p.timeSignatures }, (message) =>
          d().report({ ok: false, error: message }),
        );
      },
      /** The playhead to the previous / next marker (nothing there: stays). */
      previousMarker: () => jumpToMarker(-1),
      nextMarker: () => jumpToMarker(1),
    };

    /** The playhead goes there at once, and the timeline with it, also when the user had scrolled away. */
    function goToTime(time: number) {
      transport.setLocal({ position: time });
      send({ type: "transport.seek", time });
    }

    function jumpToMarker(direction: 1 | -1) {
      const marker = markerFrom(d().project?.markers ?? [], transport.positionNow(), direction);
      if (marker) goToTime(marker.time);
    }
  }, []);
}

export type Actions = ReturnType<typeof useActions>;
