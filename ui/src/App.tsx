import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import { isConnected, on, send } from "./bridge/client";
import { t } from "./i18n/i18n";
import { useLanguage } from "./i18n/useLanguage";
import type { AudioDeviceInfo, EffectType, InstrumentPreset, KnownPlugin, ProjectState } from "./bridge/protocol";
import { Arrange } from "./arrange/Arrange";
import { Browser } from "./browser/Browser";
import { useBrowser } from "./browser/useBrowser";
import { SaveChangesDialog, type SaveChoice } from "./song/SaveChangesDialog";
import { UnusedAudioDialog } from "./song/UnusedAudioDialog";
import { PanelEdge, usePanelSizes } from "./components/PanelEdge";
import { sizeStyle } from "./state/panelSizes";
import type { BrowserItem } from "./browser/items";
import { Assistant } from "./assistant/Assistant";
import { Dialog, Notice } from "./components/Dialog";
import { SoundOff } from "./components/SoundOff";
import { engineText } from "./i18n/engineText";
import { AudioSettings, type Tab as SettingsTab } from "./settings/AudioSettings";
import { useKeyBindings } from "./keys/useKeyBindings";
import { ExportDialog } from "./settings/ExportDialog";
import { PluginsDialog } from "./settings/PluginsDialog";
import { PianoRoll } from "./pianoroll/PianoRoll";
import { PitchEditor } from "./pitch/PitchEditor";
import { TakesEditor } from "./takes/TakesEditor";
import { Mixer } from "./mixer/Mixer";
import { EffectsPanel } from "./effects/EffectsPanel";
import { useActions, type Actions, type SwitchCommand } from "./state/actions";
import { followPlayhead } from "./state/following";
import { requestZoom } from "./arrange/zoom";
import { ContextMenuHost } from "./components/ContextMenu";
import { chordOf, commandById, fromPluginWindows, keyCommands, keysFor, resolve, type AppCommandId, type KeyCommand, type KeyOverrides } from "./keys/keymap";
import { CommandFinder } from "./keys/CommandFinder";
import type { Findable } from "./keys/commandSearch";
import { MENU_COMMANDS } from "./keys/menuCommands";
import { ShortcutsDialog } from "./help/ShortcutsDialog";
import { HistoryDialog } from "./history/HistoryDialog";
import { SaveTemplateDialog, TemplatesDialog } from "./templates/TemplatesDialog";
import { AboutDialog, type AppIdentity } from "./help/AboutDialog";
import { actOnKey, noteKey, noticed } from "./keys/keyLog";
import { keyWords } from "./keys/keyWords";
import { KeyMessage } from "./keys/KeyMessage";
import { onlyKeptFromBrowser, useDesktopBehaviour } from "./state/useDesktopBehaviour";
import { useProject } from "./state/useProject";
import { TransportBar } from "./transport/TransportBar";
import { system } from "./settings/system";
import { setUiSize, stepUiSize } from "./settings/uiSize";
import { trackSound } from "./components/KindIcon";
import { setLivePlay } from "./transport/livePlay";
import { MusicalTyping } from "./transport/MusicalTyping";
import { MidiActivity } from "./transport/MidiActivity";
import { DelayMeter } from "./transport/DelayMeter";
import { EngineLoad } from "./transport/EngineLoad";
import { MidiControlProvider, MidiLearnStatus } from "./mixer/midiControl";
import { useCurrentTrack } from "./state/useCurrentTrack";
import { SongCreditsDialog, VoiceTermsDialog, VoiceTermsReminder } from "./vocal/VoiceTerms";
import { TempoOffer } from "./arrange/TempoOffer";
import { MissingFilesDialog } from "./missing/MissingFilesDialog";
import { missingAudio, onMissingFilesRequest } from "./missing/missingFiles";
import { onVoiceTermsRequest, requestVoiceTerms } from "./vocal/terms";
import { ReportDialog } from "./report/ReportDialog";
import { SongNotesDialog } from "./songnotes/SongNotesDialog";
import { guideOpensWith } from "./help/openGuide";
import { GuideDialog, type GuidePlace } from "./help/GuideDialog";
import { VersionsDialog } from "./history/VersionsDialog";
import { QuantizeAudioDialog } from "./arrange/QuantizeAudioDialog";
import { StatusHint } from "./transport/StatusHint";
import { DeleteTrackDialog } from "./arrange/DeleteTrackDialog";
import { deleteTrack, pressedTrack } from "./arrange/deleteTrack";
import { CausesDialog } from "./mixer/CausesDialog";
import { HarmonyDialog } from "./vocal/HarmonyDialog";
import { songVoices } from "./vocal/voices";
import { trackActions } from "./arrange/trackActions";
import { visibleTracks } from "./arrange/trackOrder";
import { onePerPlugin } from "./settings/pluginName";

type Pending = { kind: "switch"; command: SwitchCommand } | { kind: "quit" };

export function App() {
  useLanguage();
  const connected = isConnected();
  const project = useProject();
  const [audio, setAudio] = useState<AudioDeviceInfo | null>(null);
  const [presets, setPresets] = useState<InstrumentPreset[]>([]);
  const [selection, setSelection] = useState<string[]>([]);
  const [notice, showNotice] = useState<string | null>(null);
  const setNotice = useCallback((message: string | null) => {
    if (message) noticed(message);
    showNotice(message);
  }, []);
  const [pending, setPending] = useState<Pending | null>(null);
  const [recoveryHandled, setRecoveryHandled] = useState(false);
  const [settingsOpen, setSettingsOpen] = useState(false);
  /** The tab Settings opens on (the MIDI light opens MIDI). */
  const [settingsTab, setSettingsTab] = useState<SettingsTab>("audio");
  const [exportOpen, setExportOpen] = useState(false);
  const openExport = useCallback(() => setExportOpen(true), []);
  const [editorClipId, setEditorClipId] = useState<string | null>(null);
  const [mixerOpen, setMixerOpen] = useState(false);
  /** The current track's effects, in the mixer's place (one of them at a time). */
  const [effectsOpen, setEffectsOpen] = useState(false);
  const browser = useBrowser();
  const panels = usePanelSizes();
  const [assistantOpen, setAssistantOpen] = useState(false);
  /** The note editor fills the window (the arrangement hides). Remembered while the app runs. */
  const [editorExpanded, setEditorExpanded] = useState(false);
  const [effectTypes, setEffectTypes] = useState<EffectType[]>([]);
  const [knownPlugins, setKnownPlugins] = useState<KnownPlugin[]>([]);
  const [pluginsOpen, setPluginsOpen] = useState(false);
  const openPlugins = useCallback(() => setPluginsOpen(true), []);
  const [shortcutsOpen, setShortcutsOpen] = useState(false);
  const openShortcuts = useCallback(() => setShortcutsOpen(true), []);
  const [finderOpen, setFinderOpen] = useState(false);
  const openFinder = useCallback(() => setFinderOpen(true), []);
  const [historyOpen, setHistoryOpen] = useState(false);
  const openHistory = useCallback(() => setHistoryOpen(true), []);
  const [templatesOpen, setTemplatesOpen] = useState(false);
  const openTemplates = useCallback(() => setTemplatesOpen(true), []);
  const [saveTemplateOpen, setSaveTemplateOpen] = useState(false);
  const openSaveTemplate = useCallback(() => setSaveTemplateOpen(true), []);
  const [aboutOpen, setAboutOpen] = useState(false);
  const openAbout = useCallback(() => setAboutOpen(true), []);
  const [identity, setIdentity] = useState<AppIdentity | null>(null);
  /** The voice whose terms are open (its folder), and whether Song credits is. */
  const [termsPath, setTermsPath] = useState<string | null>(null);
  const closeTerms = useCallback(() => setTermsPath(null), []);
  const [creditsOpen, setCreditsOpen] = useState(false);
  const [songNotesOpen, setSongNotesOpen] = useState(false);
  const [versionsOpen, setVersionsOpen] = useState(false);
  /** The guide, open where the reader was or at a section. */
  const [guideOpen, setGuideOpen] = useState<boolean | GuidePlace>(false);
  const [reportOpen, setReportOpen] = useState(false);
  const openCredits = useCallback(() => setCreditsOpen(true), []);
  const openNotes = useCallback(() => setSongNotesOpen(true), []);
  const openVersions = useCallback(() => setVersionsOpen(true), []);
  const openGuide = useCallback(() => setGuideOpen(true), []);
  useEffect(() => {
    return guideOpensWith(setGuideOpen);
  }, []);
  const reportProblem = useCallback(() => setReportOpen(true), []);
  const community = identity?.community;
  const joinDiscord = useCallback(() => {
    if (community) void send({ type: "app.openLink", url: community }).then((r) => !r.ok && setNotice(r.error));
  }, [community]);
  /** Musical typing (Ctrl+K): the computer's keys play the current (or armed) instrument tracks. */
  const [musicalTyping, setMusicalTyping] = useState(false);
  const toggleMusicalTyping = useCallback(() => setMusicalTyping((m) => !m), []);
  /** The tracks the MIDI input plays now. The drum pads on screen join it when it plays only theirs. */
  const livePlayers = project?.tracks.filter((t) => (t.kind === "instrument" || t.kind === "vocal") && t.live) ?? [];
  const onlyLive = livePlayers.length === 1 ? livePlayers[0].id : null;
  useEffect(() => setLivePlay({ track: onlyLive }), [onlyLive]);
  useEffect(() => onVoiceTermsRequest(setTermsPath), []);
  const [missingOpen, setMissingOpen] = useState(false);
  useEffect(() => onMissingFilesRequest(() => setMissingOpen(true)), []);
  const toggleMixer = useCallback(() => {
    setEditorClipId(null);
    setEffectsOpen(false);
    setMixerOpen((m) => !m);
  }, []);
  const toggleEffects = useCallback(() => {
    setEditorClipId(null);
    setMixerOpen(false);
    setEffectsOpen((o) => !o);
  }, []);
  const closeEditor = useCallback(() => setEditorClipId(null), []);

  useDesktopBehaviour();

  const report = useCallback((reply: { ok: boolean; error?: string; warnings?: string[] }) => {
    if (!reply.ok) setNotice(reply.error ?? t("Something went wrong."));
    else if (reply.warnings?.length) setNotice(reply.warnings.join("\n"));
  }, []);

  /** New / Open: ask about unsaved changes first if the engine says there are any. */
  const switchSong = useCallback(
    async (command: SwitchCommand) => {
      const reply = await send(command);
      if (!reply.ok && reply.code === "unsaved") setPending({ kind: "switch", command });
      else report(reply);
    },
    [report],
  );

  const openAudioSettings = useCallback(() => {
    setSettingsTab("audio");
    setSettingsOpen(true);
  }, []);
  const openMidiSettings = useCallback(() => {
    setSettingsTab("midi");
    setSettingsOpen(true);
  }, []);
  const [currentTrack, chooseTrack] = useCurrentTrack(project, selection);
  const actions = useActions({ project, selection, setSelection, currentTrack, report, switchSong, openAudioSettings, openExport, toggleMixer, toggleBrowser: browser.toggle, browseInstruments: () => browser.change({ open: true, tab: "instruments" }), toggleEffects, openPlugins, openShortcuts, openFinder, openHistory, openTemplates, openSaveTemplate, openAbout, openCredits, openNotes, openVersions, openGuide, reportProblem, joinDiscord, toggleMusicalTyping });

  useEffect(() => {
    if (!connected) return;
    // The app keeps the WebView hidden until this, so the first thing you see is a finished UI.
    // (Not rAF: a hidden WebView doesn't run animation frames.)
    void send({ type: "ui.ready" });
    send({ type: "app.info" }).then((reply) => {
      if (!reply.ok) return;
      setIdentity({ name: reply.name, version: reply.version, repository: reply.repository ?? "", community: reply.community ?? "" });
      setAudio(reply.audio);
      setPresets(reply.instrumentPresets);
      setEffectTypes(reply.effects);
    });
    send({ type: "plugins.list" }).then((reply) => reply.ok && setKnownPlugins(reply.plugins));
    const offs = [
      on("audio.device", setAudio),
      on("app.notice", ({ message }) => setNotice(engineText(message))),
      on("app.quitRequested", () => setPending({ kind: "quit" })),
      on("app.openRequested", ({ path }) => switchSong({ type: "project.open", path })),
    ];
    return () => offs.forEach((off) => off());
  }, [connected, switchSong]);

  const controls = project?.midiControls;
  const learning = project?.midiLearn ?? "";
  const midiLinks = useMemo(() => ({ controls: controls ?? [], learning }), [controls, learning]);

  const keyBindings = useKeyBindings(setNotice);
  useShortcuts(actions, selection, setSelection, keyBindings.overrides, project, currentTrack, setNotice);

  // Selected clips that no longer exist (deleted, undone) drop out. Checked only when a new song
  // state arrives: a paste selects its clips from the reply, before the state that contains them.
  const selectionRef = useRef(selection);
  selectionRef.current = selection;
  useEffect(() => {
    if (!project || !selectionRef.current.length) return;
    // Clips on tracks the arrange view shows (a collapsed folder hides its tracks' clips).
    const live = new Set(visibleTracks(project.tracks).flatMap((t) => t.clips.map((c) => c.id)));
    const kept = selectionRef.current.filter((id) => live.has(id));
    if (kept.length !== selectionRef.current.length) setSelection(kept);
  }, [project]);

  if (!connected) {
    return (
      <div className="shell shell-message">
        <p>Open this page inside the {document.title} app; the engine isn't reachable from a browser tab.</p>
      </div>
    );
  }

  if (!project) return <div className="shell" />;

  /** Adds something from the browser: where it was dropped, or (without `at`) a file at the playhead
      and an effect on the current track. */
  const addItem = async (item: BrowserItem, at?: { trackId?: string; time: number }) => {
    if (item.type === "instrument") return report(await send({ type: "track.add", kind: "instrument", preset: item.preset, plugin: item.plugin }));
    const current = project.tracks.find((t) => t.id === currentTrack);
    if (item.type === "effect") {
      const target = at ? at.trackId : current?.id;
      if (!target) return setNotice(at ? t("Drop {name} on a track to add it there.", { name: item.name }) : t("Select a track to add {name} to.", { name: item.name }));
      const reply = await send({ type: "plugin.add", target, effect: item.effect, plugin: item.plugin });
      report(reply);
      if (reply.ok) setNotice(t("Added {name} to {track}.", { name: item.name, track: project.tracks.find((x) => x.id === target)?.name ?? t("the track") }));
      return;
    }
    if (item.kind === "song") return switchSong({ type: "project.open", path: item.path });
    const trackId = at ? at.trackId : current?.kind === "audio" ? current.id : undefined;
    report(await send({ type: "project.import", paths: [item.path], trackId, start: at?.time }));
  };

  /** What the command finder lists: the commands that can act now, the menus' others, the song's
      markers, and what can be added. */
  const findable = (): Findable[] => {
    const run = commandRuns(actions, () => setSelection([]));
    const track = project.tracks.find((x) => x.id === currentTrack);
    const song = t("Song");
    return [
      ...keyCommands.flatMap((c: KeyCommand) =>
        c.scope === "pianoRoll" || c.id === "findCommand" || (c.needsSelection && selection.length === 0) || (c.editsClips && notesOpen())
          ? []
          : [{ id: c.id, label: t(c.label), also: c.label, group: t(c.group), keys: keysFor(c.id, keyBindings.overrides)[0], run: run[c.id as AppCommandId] }],
      ),
      ...MENU_COMMANDS.map((c) => ({ id: c.action, label: t(c.label), also: c.label, group: song, run: () => void actions[c.action]() })),
      ...project.markers.map((m) => ({ id: `marker:${m.id}`, label: t("Go to {name}", { name: m.name }), also: "Go to", group: t("Markers"), run: () => actions.goToTime(m.time) })),
      ...(track
        ? trackActions(track, setNotice, chooseTrack)
            .filter((a) => !a.disabled)
            .map((a) => ({ id: `track:${a.id}`, label: `${a.label}: ${track.name}`, also: a.id, group: t("Track"), run: a.onSelect }))
        : []),
      ...(track
        ? [
            ...effectTypes.map((e) => ({ id: `effect:${e.id}`, name: t(e.name), also: e.name, effect: e.id })),
            ...onePerPlugin(knownPlugins).filter((p) => !p.instrument).map((p) => ({ id: `plugin:${p.id}`, name: p.name, also: p.vendor, plugin: p.id })),
          ].map(({ id, name, also, ...what }) => ({ id, label: t("Add {name} to {track}", { name, track: track.name }), also: `Add ${also}`, group: t("Effects"), run: () => void addItem({ type: "effect", name, ...what }) }))
        : []),
      ...[
        ...presets.map((p) => ({ id: `preset:${p.id}`, name: t(p.name), also: p.name, preset: p.id })),
        ...onePerPlugin(knownPlugins).filter((p) => p.instrument).map((p) => ({ id: `plugin:${p.id}`, name: p.name, also: p.vendor, plugin: p.id })),
      ].map(({ id, name, also, ...what }) => ({ id, label: t("Add a track: {name}", { name }), also: `Add ${also}`, group: t("Instruments"), run: () => void addItem({ type: "instrument", name, ...what }) })),
    ];
  };

  const resolvePending = async (choice: SaveChoice) => {
    const p = pending;
    setPending(null);
    if (!p || choice === "cancel") return;

    if (p.kind === "quit") {
      report(await send({ type: "app.quit", save: choice === "save" }));
      return;
    }

    if (choice === "save") {
      const saved = await send({ type: "project.save", endRecording: true }); // the take is part of what's saved
      if (!saved.ok || saved.cancelled) return report(saved);
    }
    report(await send({ ...p.command, discardChanges: true }));
  };

  return (
    <MidiControlProvider value={midiLinks}>
    <div className="shell" data-editor={editorClipId !== null || mixerOpen || effectsOpen} data-mixer={mixerOpen && editorClipId === null} data-effects={effectsOpen && editorClipId === null} data-editor-expanded={editorClipId !== null && editorExpanded} data-assistant={assistantOpen} data-browser={browser.state.open}
      style={sizeStyle(panels.sizes) as React.CSSProperties}>
      <TransportBar project={project} actions={actions} keys={keyBindings.overrides} hasSelection={selection.length > 0} mixerOpen={mixerOpen} browserOpen={browser.state.open}
        assistantOpen={assistantOpen} onToggleAssistant={() => setAssistantOpen((a) => !a)} />

      <Arrange project={project} selection={selection} onSelect={setSelection} currentTrack={currentTrack} onChooseTrack={chooseTrack}
        onNotice={setNotice} instrumentPresets={presets}
        instrumentPlugins={knownPlugins.filter((p) => p.instrument)}
        onImport={actions.importAudio}
        onOpenSong={actions.open}
        onOpenRecent={actions.openRecent}
        onDropItem={(item, at) => void addItem(item, at)}
        onStartFromTemplate={actions.startFromTemplate}
        actions={actions}
        keyOf={(id) => keysFor(id, keyBindings.overrides)[0] ?? ""}
        onOpenEditor={(id) => {
          setSelection([id]);
          setMixerOpen(false);
          setEffectsOpen(false);
          setEditorClipId(id);
        }}
      />

      {browser.state.open && (
        <Browser places={browser.places} onPlaces={browser.setPlaces} state={browser.state} onState={browser.change} presets={presets} effects={effectTypes}
          plugins={onePerPlugin(knownPlugins)} onAdd={(item) => void addItem(item)}
          soundTrack={project.tracks.find((x) => x.id === currentTrack && x.kind === "instrument") ?? null}
          onSetSound={(item) => {
            if (item.type === "instrument" && currentTrack) void send({ type: "track.setInstrument", id: currentTrack, preset: item.preset, plugin: item.plugin }).then(report);
          }}
          onClose={browser.toggle} onNotice={setNotice} />
      )}

      {editorClipId &&
        (project.tracks.some((t) => t.clips.some((c) => c.id === editorClipId && c.kind === "audio")) ? (
          <PitchEditor project={project} clipId={editorClipId} onClose={closeEditor} onNotice={setNotice}
            expanded={editorExpanded} onToggleExpanded={() => setEditorExpanded((x) => !x)} />
        ) : project.tracks.some((t) => t.clips.some((c) => c.id === editorClipId && c.kind === "takes")) ? (
          <TakesEditor project={project} clipId={editorClipId} onClose={closeEditor} onNotice={setNotice}
            expanded={editorExpanded} onToggleExpanded={() => setEditorExpanded((x) => !x)} />
        ) : (
          <PianoRoll project={project} clipId={editorClipId} onClose={closeEditor} onNotice={setNotice}
            expanded={editorExpanded} onToggleExpanded={() => setEditorExpanded((x) => !x)}
            onOpenClip={(id) => {
              setSelection([id]);
              setEditorClipId(id);
            }} />
        ))}
      {mixerOpen && !editorClipId && <Mixer project={project} effects={effectTypes} plugins={knownPlugins.filter((p) => !p.instrument)} onClose={() => setMixerOpen(false)} onNotice={setNotice} />}
      {effectsOpen && !editorClipId && (
        <EffectsPanel project={project} track={project.tracks.find((x) => x.id === currentTrack)} effects={effectTypes} plugins={knownPlugins.filter((p) => !p.instrument)}
          onDropItem={(item) => void addItem(item, { trackId: currentTrack ?? undefined, time: 0 })} onClose={() => setEffectsOpen(false)} onNotice={setNotice} />
      )}

      <Assistant open={assistantOpen} project={project} selection={selection} editorClip={editorClipId} onClose={() => setAssistantOpen(false)} />

      {browser.state.open && <PanelEdge panel="browser" label={t("Width of the browser")} onChange={panels.change} />}
      {assistantOpen && <PanelEdge panel="assistant" label={t("Width of the assistant")} onChange={panels.change} />}
      {editorClipId !== null && !editorExpanded && <PanelEdge panel="editor" label={t("Height of the editor")} onChange={panels.change} />}
      {mixerOpen && !editorClipId && <PanelEdge panel="mixer" label={t("Height of the mixer")} onChange={panels.change} />}
      {effectsOpen && !mixerOpen && !editorClipId && <PanelEdge panel="effects" label={t("Height of the effects panel")} onChange={panels.change} />}

      <footer className="status-bar">
        <button type="button" className="status-device" onClick={openAudioSettings} title={t("Settings (Ctrl+,)")}>
          <span className="status-dot" data-ok={audio !== null} aria-hidden="true" />
          {describeAudio(audio)}
        </button>
        {audio && <DelayMeter audio={audio} onError={setNotice} />}
        <MidiActivity onOpen={openMidiSettings} />
        <EngineLoad onSettings={openAudioSettings} onTrack={chooseTrack} />
        <span className="status-spacer" />
        {missingAudio(project) > 0 && (
          <button type="button" className="status-shortcuts status-missing" onClick={() => setMissingOpen(true)}>
            {t("Find Missing Audio…")}
          </button>
        )}
        <MidiLearnStatus onNotice={setNotice} />
        <MusicalTyping on={musicalTyping} onClose={() => setMusicalTyping(false)} anyArmed={livePlayers.length > 0} kit={livePlayers.length > 0 && livePlayers.every((t) => trackSound(t) === "drums")} />
        {!termsPath && <VoiceTermsReminder voices={songVoices(project.tracks)} onOpen={requestVoiceTerms} />}
        <TempoOffer song={project.song} songBpm={project.bpm} clipIds={new Set(project.tracks.flatMap((t) => t.clips.map((c) => String(c.id))))} onNotice={setNotice} />
        <StatusHint project={project} />
        <button type="button" className="status-effects" aria-pressed={effectsOpen && !editorClipId} onClick={toggleEffects} title={t("The current track's effects, side by side ({key})", { key: keysFor("toggleEffects", keyBindings.overrides)[0] ?? "" })}>
          {t("Effects")}
        </button>
        <button type="button" className="status-shortcuts" onClick={openShortcuts} title={t("Every keyboard shortcut (? or F1)")}>
          {t("All shortcuts")}
        </button>
      </footer>

      {project.recovery && !recoveryHandled && (
        <Dialog
          title={t("Restore unsaved work?")}
          actions={[
            {
              label: t("Discard"),
              kind: "danger",
              onClick: async () => {
                setRecoveryHandled(true);
                report(await send({ type: "project.recover", restore: false }));
              },
            },
            {
              label: t("Restore"),
              kind: "primary",
              onClick: async () => {
                setRecoveryHandled(true);
                const restored = await send({ type: "project.recover", restore: true });
                report(restored);
                if (!restored.ok) setRecoveryHandled(false); // the work is still there: ask again
              },
            },
          ]}
        >
          <p>
            {t("{app} closed before “{name}” was saved. Your changes up to {time} were kept.", {
              app: document.title,
              name: project.recovery.name,
              time: new Date(project.recovery.savedAt).toLocaleTimeString([], { hour: "numeric", minute: "2-digit" }),
            })}
          </p>
        </Dialog>
      )}

      {pending && <SaveChangesDialog name={project.name} untitled={project.untitled} recording={project.recording} onChoose={resolvePending} />}

      {settingsOpen && (
        <AudioSettings initialTab={settingsTab} onClose={() => setSettingsOpen(false)} keys={keyBindings.overrides} onKeysChange={keyBindings.change} />
      )}
      {shortcutsOpen && (
        <ShortcutsDialog
          keys={keyBindings.overrides}
          onClose={() => setShortcutsOpen(false)}
          onEdit={() => {
            setShortcutsOpen(false);
            setSettingsTab("shortcuts");
            setSettingsOpen(true);
          }}
        />
      )}
      {finderOpen && <CommandFinder commands={findable()} onGuide={setGuideOpen} onClose={() => setFinderOpen(false)} />}
      {templatesOpen && (
        <TemplatesDialog
          onChoose={(id) => {
            setTemplatesOpen(false);
            actions.startFromTemplate(id);
          }}
          onClose={() => setTemplatesOpen(false)}
          onError={setNotice}
        />
      )}
      {saveTemplateOpen && project && (
        <SaveTemplateDialog
          suggestedName={project.untitled ? "" : project.name}
          onClose={() => setSaveTemplateOpen(false)}
          onDone={(message) => {
            setSaveTemplateOpen(false);
            setNotice(message);
          }}
        />
      )}
      {historyOpen && project && <HistoryDialog history={project.history} onClose={() => setHistoryOpen(false)} onError={setNotice} />}
      {aboutOpen && <AboutDialog app={identity} onClose={() => setAboutOpen(false)} onNotice={setNotice} />}
      {pluginsOpen && <PluginsDialog plugins={knownPlugins} onPluginsChanged={setKnownPlugins} onClose={() => setPluginsOpen(false)} />}
      {exportOpen && <ExportDialog onClose={() => setExportOpen(false)} deviceRate={audio?.sampleRate ?? null} range={project?.range ?? null} sections={project?.markers.length ?? 0} tracks={project?.tracks ?? []} />}

      {termsPath && <VoiceTermsDialog path={termsPath} onClose={closeTerms} onNotice={setNotice} />}
      {reportOpen && identity?.repository && <ReportDialog repository={identity.repository} community={identity.community} onClose={() => setReportOpen(false)} onNotice={setNotice} />}
      {guideOpen && <GuideDialog app={identity} place={guideOpen === true ? undefined : guideOpen} onClose={() => setGuideOpen(false)} onNotice={setNotice} />}
      {versionsOpen && (
        <VersionsDialog
          untitled={project.untitled}
          onClose={() => setVersionsOpen(false)}
          onOpen={(id) => {
            setVersionsOpen(false);
            void switchSong({ type: "project.openVersion", id });
          }}
        />
      )}
      <HarmonyDialog project={project} onNotice={setNotice} />
      <DeleteTrackDialog tracks={project.tracks} selection={selection} onNotice={setNotice} />
      <QuantizeAudioDialog project={project} onNotice={setNotice} />
      <CausesDialog project={project} />
      {songNotesOpen && <SongNotesDialog notes={project.notes} onClose={() => setSongNotesOpen(false)} onError={setNotice} />}
      {creditsOpen && <SongCreditsDialog songName={project.name} onClose={() => setCreditsOpen(false)} onNotice={setNotice} />}

      {missingOpen && <MissingFilesDialog onClose={() => setMissingOpen(false)} onNotice={setNotice} />}
      <UnusedAudioDialog onNotice={setNotice} />
      <ContextMenuHost />
      {project && <SoundOff tracks={project.tracks} />}
      <KeyMessage />
      {notice && <Notice message={notice} onDone={() => setNotice(null)} />}
    </div>
    </MidiControlProvider>
  );
}

function describeAudio(audio: AudioDeviceInfo | null) {
  if (!audio) return t("No audio output");
  const rate = `${(audio.sampleRate / 1000).toLocaleString(undefined, { maximumFractionDigits: 1 })} kHz`;
  const device = audio.followsSystem ? `${audio.device} (${t(system.defaultDevice)})` : audio.device;
  return t("{device} · {rate} · {samples} samples", { device, rate, samples: audio.bufferSize });
}

function useShortcuts(actions: Actions, selection: string[], setSelection: (ids: string[]) => void, keys: KeyOverrides, project: ProjectState | null, currentTrack: string | null, onNotice: (message: string) => void) {
  const now = { selection, setSelection, keys, project, currentTrack, onNotice };
  const ref = useRef(now);
  ref.current = now;

  useEffect(() => {
    const run = commandRuns(actions, () => ref.current.setSelection([]));

    let deletingTrack = false; // what the Delete key held down now began with
    const onKey = (e: KeyboardEvent) => {
      if (e.defaultPrevented && !onlyKeptFromBrowser(e)) return;
      const target = e.target as HTMLElement;
      // Text fields keep their keys. Sliders don't: after dragging a fader it keeps focus, and
      // Space / Ctrl+Z must still work. (Home stays with a focused slider: it jumps to its minimum.)
      const slider = target instanceof HTMLInputElement && target.type === "range";
      if (!slider && target.closest("input, textarea, [contenteditable='true'], dialog, [role=menu]")) return;
      if (slider && (target.closest("dialog") || e.key === "Home" || e.key === "End")) return;

      const chord = chordOf(e);
      const id = chord ? resolve(chord, ref.current.keys) : null;
      // N and P choose the Vocal Editor's tools: with no notes open, say where they are.
      if (!id && chord && !e.repeat && !notesOpen()) {
        const tool = resolve(chord, ref.current.keys, "pianoRoll");
        if (tool === "toolPitch") ref.current.onNotice(t("The pitch pen is in the Vocal Editor: double-click a vocal clip to open it."));
        if (tool === "toolNotes") ref.current.onNotice(t("The notes tool is in the Vocal Editor: double-click a vocal clip to open it."));
      }
      if (!id || !chord) return;

      const command = commandById(id);
      // Holding undo/redo or Delete repeats them. Nothing else repeats: a held Ctrl+V used to
      // paste several copies onto one spot.
      if (e.repeat && !command.repeats) return e.preventDefault();
      // Delete, with a track's header pressed last: the track, not the clips still selected elsewhere.
      // Held on, or pressed again once the track is gone, it doesn't go on to those clips either.
      if (id === "deleteClip") {
        const pressed = pressedTrack();
        if (pressed || (e.repeat && deletingTrack)) {
          e.preventDefault();
          if (e.repeat) return;
          deletingTrack = true;
          const track = ref.current.project?.tracks.find((x) => x.id === pressed);
          if (track) void actOnKey(id, chord, t("Delete {track}", { track: track.name }), () => deleteTrack(track, ref.current.onNotice));
          return;
        }
        deletingTrack = false;
      }
      if (command.editsClips && notesOpen()) return;
      if (command.needsSelection && ref.current.selection.length === 0) {
        // (Ctrl+C with text marked copies the text.)
        if (!e.repeat && window.getSelection()?.isCollapsed !== false) noteKey(id, chord, t("No clip is selected"));
        return;
      }
      e.preventDefault();
      const words = keyWords(id, ref.current.project, ref.current.currentTrack); // before it acts: "Loop on" or "Loop off"
      void actOnKey(id, chord, words, run[id as AppCommandId], t("Cancelled")); // resolve() in the app's scope gives only these
    };

    window.addEventListener("keydown", onKey);
    const offPlugins = on("plugin.key", (key) => {
      const chord = chordOf(key);
      const id = chord ? resolve(chord, ref.current.keys) : null;
      if (!id || !chord || !fromPluginWindows.includes(id) || document.querySelector("dialog[open]")) return;
      void actOnKey(id, chord, keyWords(id, ref.current.project, ref.current.currentTrack), run[id as AppCommandId], t("Cancelled"));
    });
    return () => {
      window.removeEventListener("keydown", onKey);
      offPlugins();
    };
  }, [actions]);
}

/** Whether a piano roll or Vocal Editor is open, whose keys act on its notes. */
const notesOpen = () => document.querySelector(".piano-roll:not(.takes-editor):not(.pitch-view)") !== null;

/** What each keyboard command does (the keys are in keys/keymap.ts, the user's changes on top). */
function commandRuns(actions: Actions, deselect: () => void): Record<AppCommandId, () => unknown> {
  return {
    togglePlay: actions.togglePlay, goToStart: actions.goToStart, record: actions.record, captureMidi: actions.captureMidi,
    toggleLoop: actions.toggleLoop, toggleMetronome: actions.toggleMetronome, musicalTyping: actions.musicalTyping, tapTempo: actions.tapTempo,
    newSong: actions.newSong, open: actions.open, save: actions.save, saveAs: actions.saveAs, saveVersion: actions.saveVersion, importAudio: actions.importAudio,
    exportSong: actions.exportSong, undo: actions.undo, redo: actions.redo, history: actions.history, audioSettings: actions.audioSettings,
    selectAll: actions.selectAll, deselect, split: actions.split, cut: actions.cut, copy: actions.copy,
    paste: actions.paste, duplicate: actions.duplicate, deleteClip: actions.deleteClip, muteClips: actions.muteClips, joinClips: actions.joinClips, repeatClips: actions.repeatClips, zoomToFit: () => requestZoom("fit"), followPlayhead: () => followPlayhead(true),
    addMarker: actions.addMarker, previousMarker: actions.previousMarker, nextMarker: actions.nextMarker,
    muteTrack: actions.muteTrack, soloTrack: actions.soloTrack,
    toggleMixer: actions.toggleMixer, toggleBrowser: actions.toggleBrowser, toggleEffects: actions.toggleEffects, toggleAutomation: actions.toggleAutomation, shortcuts: actions.shortcuts, findCommand: actions.findCommand,
    uiLarger: () => void stepUiSize(1), uiSmaller: () => void stepUiSize(-1), uiNormal: () => void setUiSize(100),
  };
}
