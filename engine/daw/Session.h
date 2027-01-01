#pragma once

#include "daw/MidiCapture.h"
#include "daw/MidiInput.h"
#include "daw/AudioPitch.h"
#include "daw/PitchEdits.h"
#include "daw/Automation.h"
#include "daw/ClipEdits.h"
#include "daw/ClipMove.h"
#include "daw/DawEngine.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/KeptSound.h"
#include "daw/FilePreview.h"
#include "daw/VersionSound.h"
#include "daw/PluginLibrary.h"
#include "daw/PluginWindows.h"
#include "daw/PeakCache.h"
#include "daw/Project.h"
#include "daw/Recording.h"
#include "daw/Recovery.h"
#include "daw/Takes.h"
#include "daw/Vocals.h"
#include "ai/Agent.h"
#include "ai/AgentPipe.h"
#include "ai/Tools.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <map>
#include <optional>
#include <set>

namespace label
{

class DrumSampler;
class Sampler;
class SungPhrases;

/** The app's working state: the open project, its transport, autosave and
    recovery, and every command the UI can send. All on the message thread.

    The UI never edits state directly. It sends commands; Session applies them to
    the Tracktion Edit (one undo step each) and broadcasts the resulting
    "project.state" snapshot. That keeps one source of truth, here.
*/
class Session final : private juce::ValueTree::Listener,
                      private juce::AsyncUpdater,
                      private juce::Timer,
                      private juce::ChangeListener,
                      private te::TransportControl::Listener
{
public:
    using Reply = std::function<void (juce::var)>;
    using Emit = std::function<void (const juce::Identifier& event, const juce::var& payload)>;
    /** An event whose payload is already JSON text (the song's state, made once per refresh). */
    using EmitJson = std::function<void (const juce::Identifier& event, const juce::String& json)>;

    Session (DawEngine&, Emit, EmitJson);
    ~Session() override;

    /** Handles one "project.* / transport.* / track.* / clip.* / edit.* / tempo.*" command.
        Some replies are async (they wait for a file dialog). */
    void handle (const juce::String& type, const juce::var& command, Reply reply);

    /** Files dropped on the timeline (paths from the WebView patch). Audio is imported;
        a dropped song (.label folder or its project.json) is opened. */
    void handleDrop (const juce::var& payload);

    /** Opens a song from outside the UI (command line, drop, second launch).
        With unsaved changes, the UI is asked first ("app.openRequested"). */
    void requestOpen (const juce::File& songOrProjectFile);

    /** The .label folder for a path that is one, or is its project.json; otherwise {}. */
    static juce::File songBundleFor (const juce::File&);
    /** Whether openSong or requestOpen can open it: a song's folder, or a ZIP with one. */
    static bool isSong (const juce::File&);

    /** Called ~30 times a second: playhead + master meter, or null var when idle. */
    juce::var tick();

    /** Serves /peaks/<key>.bin (audio waveforms) and /vocal/<track id>/<n>.bin (the Vocal
        Editor's pitch lines and waveform) to the WebView. */
    std::optional<juce::WebBrowserComponent::Resource> getResource (const juce::String& path);

    /** True if quitting now would lose work (the UI then asks the user). */
    bool hasUnsavedChanges();

    /** Whether closing the song now would lose something: unsaved changes, or a recording under way. */
    bool wouldLoseWork();

    /** Clean shutdown: the user has decided about their work. */
    void prepareToQuit (bool keepUnsavedChanges);

    juce::var describeRecovery() const;
    /** The song as the UI sees it. dirty: its "Edited" when already known (a refresh in a big
        song, dirtyForRefresh), else worked out here (hasUnsavedChanges). */
    juce::var snapshot (std::optional<bool> dirty = {}, const std::map<juce::String, juce::var>* keep = nullptr);

    /** An AI turn (engine/ai, docs/plan-ai.md): every change until endTurn is one undo step
        called `name`, and Tracktion's own timed new steps are held off meanwhile, so one undo
        takes back everything the AI did for one request. */
    void beginTurn (const juce::String& name);
    void endTurn();

    /** Called when the user confirms quitting from the UI dialog. */
    std::function<void()> onQuitConfirmed;

    /** How large the window's contents are, in percent (daw/UiSize.h). onUiSize applies it and
        returns what is shown, less in a window too small for it. */
    int uiSize = 100;
    std::function<int()> onUiSize;

private:
    using Clip = te::Clip;

    // Commands
    juce::var openProject (std::unique_ptr<Project>);
    void chooseAndOpen (Reply);
    void chooseAndSaveAs (Reply, std::function<void()> afterSave = {});
    juce::String whyNotSaveAs();   // empty: it can go ahead
    void landRecording();          // ends a recording and puts it in the song, before a save that closes it
    void chooseAndImport (te::AudioTrack*, tracktion::TimePosition, Reply);
    void startExport (const Exporter::Settings&, const juce::File&, Reply);
    /** Copies the files into the song on the import thread, then places them (one undo step) and
        replies { clipIds, warnings } or the reason nothing was imported. */
    void importFiles (const juce::Array<juce::File>&, te::AudioTrack*, tracktion::TimePosition, Reply);

    /** A MIDI, UST or USTX file as new tracks (vocal/core/ScoreImport.h), one undo step. A song
        with no clips yet takes the file's tempo map and time signature. */
    juce::var importSongFile (const juce::File&);
    void importDawProject (const juce::File&, juce::Array<juce::File> others, te::AudioTrack*, tracktion::TimePosition, Reply);

    /** The voice folder a song file names (UST VoiceDir, USTX singer), if it's on this PC. */
    juce::File findImportedVoice (const juce::String& named, const juce::File& songFile);
    /** Audio files the song plays that aren't there (daw/MissingFiles.h): lists them, and puts back
        those it's shown. Looking through a folder happens on its own thread. */
    bool missingFilesCommand (const juce::String& type, const juce::var&, Reply);
    void lookForMissing (const juce::File& folder, Reply);
    juce::var describeMissing();
    std::shared_ptr<std::atomic<bool>> stopLooking = std::make_shared<std::atomic<bool>> (false);
    juce::ThreadPool lookThread { juce::ThreadPoolOptions().withThreadName ("Label look for files").withNumberOfThreads (1) };

    juce::ThreadPool importThread { juce::ThreadPoolOptions().withThreadName ("Label import").withNumberOfThreads (1) };

    /** The browser panel (daw/Browser): the folders it starts from, those the user added among
        them, and one folder's contents, listed on its own thread (a sleeping or network drive can
        take seconds). A listing asked for while another runs ends that one. */
    void replyPlaces (Reply, const juce::String& path = {});
    juce::StringArray addedFolders() const;
    void setAddedFolders (const juce::StringArray&);
    juce::StringArray testFolders; // the e2e tests' own, in place of the user's (LABEL_FORGET_PANELS)
    void listFolder (const juce::String& path, Reply);
    void readLengths (const juce::StringArray& paths, Reply);
    std::shared_ptr<std::atomic<int>> listGeneration = std::make_shared<std::atomic<int>> (0);
    std::shared_ptr<std::atomic<int>> lengthGeneration = std::make_shared<std::atomic<int>> (0);
    juce::ThreadPool browserThread { juce::ThreadPoolOptions().withThreadName ("Label browser").withNumberOfThreads (2) };
    /** Plays a file from the browser before it's in the song. */
    FilePreview preview;
    /** Earlier versions heard without opening them (daw/VersionSound): rendered once each, until the list
        of them closes. By version id; "now" is the song as it is. */
    VersionSound versionSound;
    std::map<juce::String, VersionSound::Sound> versionSounds;
    juce::File versionSoundFolder;
    void hearVersion (const juce::String& id, double from, Reply);
    void forgetVersionSounds();
    juce::String previewPath;
    void stopPreview();

    /** Detects a file's tempo on its own thread (daw/TempoDetection), once per file contents;
        `done` runs on the message thread (not at all if Session goes first). */
    void detectTempo (const juce::File&, std::function<void (std::optional<double>)> done);
    juce::ThreadPool tempoThread { juce::ThreadPoolOptions().withThreadName ("Label tempo").withNumberOfThreads (1) };
    std::map<juce::String, std::optional<double>> detectedTempos;
    std::map<juce::String, std::vector<std::function<void (std::optional<double>)>>> detectingTempos;
    /** Finds the hits in a file on a thread of their own (daw/Transients: selecting many clips
        mustn't hold up a tempo offer), once per file contents; `done` gets their times in the file
        (null: it couldn't be read, or the song changed first) on the message thread. A search
        still to run or running for an earlier song stops. */
    void findTransients (const juce::File&, std::function<void (const std::vector<double>*)> done);
    /** Audio clips' hits pulled to the grid (daw/AudioQuantize), once every clip's are found. */
    void quantizeAudio (const juce::var& command, Reply);
    /** An audio clip's hits onto the pads of a new drum track (daw/Slices). */
    void sliceToPads (te::WaveAudioClip&, Reply);
    /** The tune in an audio clip as notes on a new instrument or vocal track (daw/Melody). */
    void melodyToTrack (te::WaveAudioClip&, bool vocal, Reply);
    void beatToTrack (te::WaveAudioClip&, Reply);
    /** A new vocal track with the voice used last, or null. Part of the open undo step. */
    te::AudioTrack* newVocalTrack (te::TrackInsertPoint);
    juce::ThreadPool transientThread { juce::ThreadPoolOptions().withThreadName ("Label hits").withNumberOfThreads (1) };
    std::map<juce::String, std::vector<double>> foundTransients;
    std::map<juce::String, std::vector<std::function<void (const std::vector<double>*)>>> findingTransients;
    /** The pitch and notes of a file (daw/AudioPitch) on a thread of their own, as findTransients
        (slower: a few seconds a minute of audio); `done` gets null when the file couldn't be read
        or the song changed first. */
    void findPitch (const juce::File&, std::function<void (const audiopitch::Analysis*)> done);
    /** Writes the song as a DAWproject file (daw/DawProject) on a thread of its own: it copies the
        song's audio. Quitting stops it (nothing is left half-written). */
    void exportDawProject (const juce::File& target, Reply);
    /** The song in one ZIP (daw/SongPackage). */
    void exportZip (const juce::File& target, Reply);
    /** Unpacks a song's ZIP beside it, then opens it. */
    void openZip (const juce::File& zip, bool discardChanges, Reply);
    void chooseZipToOpen (bool discardChanges, Reply);
    /** Lists the audio the song doesn't use (daw/UnusedAudio), or moves it to the bin. */
    void findUnusedAudio (bool remove, bool withVersions, Reply);
    void moveToBin (std::vector<juce::File>, juce::int64 moved, int tries, std::function<void (juce::int64 bytes, int kept)> done);
    juce::ThreadPool dawProjectThread { juce::ThreadPoolOptions().withThreadName ("Label DAWproject").withNumberOfThreads (1) };
    juce::ThreadPool pitchThread { juce::ThreadPoolOptions().withThreadName ("Label pitch").withNumberOfThreads (1) };
    std::map<juce::String, audiopitch::Analysis> foundPitches;
    std::map<juce::String, std::vector<std::function<void (const audiopitch::Analysis*)>>> findingPitches;
    /** Points every audio clip at what its pitch edits say should play (daw/PitchEdits::sync),
        rendering the corrected copies still missing on pitchThread (each once); a copy made
        syncs again. Runs after any change of edits (an edit, undo, redo) and when a song opens. */
    void syncPitchEdits();
    bool pitchEditsChanged = false;
    /** Counts changes of pitch edits: a render asked for before the latest stops (stale). */
    std::shared_ptr<std::atomic<int>> pitchGeneration = std::make_shared<std::atomic<int>> (0);
    /** A clip's corrected copy: playing (or none needed), being made, or couldn't be made. */
    enum class PitchCopy { playing, making, failed };
    PitchCopy pitchState (const te::WaveAudioClip&) const;
    /** No clip waits for its corrected copy (an export waits for this; a failed copy doesn't count). */
    bool pitchCopiesReady();
    std::set<juce::String> renderingPitchCopies, failedPitchCopies;
    /** Clips playing their recording to compare (clip.pitchCompare): not saved, not undone. */
    std::set<juce::String> comparingPitch;
    /** songSerial, for the transient and pitch threads to see. */
    std::shared_ptr<std::atomic<int>> currentSong = std::make_shared<std::atomic<int>> (0);
    /** Set when Session goes: a detection in progress stops at its next block. */
    std::shared_ptr<std::atomic<bool>> stopDetecting = std::make_shared<std::atomic<bool>> (false);
    /** Counts the songs opened (new, opened, recovered): a late result for an earlier song is dropped
        (an Edit's address and its clips' ids can come again in the next song). */
    int songSerial = 0;
    /** Offer the tempo detected in the first audio file put into an empty song (Settings). */
    bool offerDetectedTempo() const;
    /** After an import into an empty song: emits "tempo.offer" { clipId, name, bpm, songBpm }
        when the first clip's file sounds like another tempo than the song's (step 4). */
    void offerTempoOf (te::Clip* first);
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    /** An export (or bounce, or freeze) that waits for the song's vocals and clip copies to finish
        rendering before it starts: looked at every 100 ms, so the window stays usable. */
    struct ExportWait
    {
        Exporter::Settings settings;
        juce::File target;
        Reply reply;
        int song;                               // songSerial
        std::pair<int, int> sung { -1, -1 };    // phrases sung, of how many
        juce::uint32 movedAt = juce::Time::getMillisecondCounter();
        bool cancelled = false;
    };

    std::unique_ptr<ExportWait> exportWait;
    te::LambdaTimer exportWaitTimer { [this] { waitToExport(); } };
    static constexpr juce::uint32 exportStallMs = 600000; // one phrase, at full quality, on a slow PC
    void waitToExport();
    void cancelExport();
    bool vocalsReady();
    std::pair<int, int> phrasesSung() const;
    /** Edits from now on sing as drafts again (what was sung in full stays). */
    void singDraftsAgain();
    /** An export runs, or waits for the vocals. */
    bool isExporting() const                          { return exportWait != nullptr || exporter.isBusy(); }
    juce::var recover (bool restore);
    void clearRecovery(); // the autosaved work, unless it is from before a crash and not yet answered for
    juce::var openSong (const juce::File& path);
    juce::File lastFolder() const;
    void rememberFolder (const juce::File& song);

    te::AudioTrack* findTrack (const juce::var& id) const;
    /** A folder track (arranging step 4b), or null. */
    te::FolderTrack* findFolder (const juce::var& id) const;
    /** Handles the track.* and folder.* commands a folder takes; nothing if `id` isn't a folder. */
    std::optional<juce::var> folderCommand (const juce::String& type, const juce::var& c);
    te::Plugin* findPlugin (const juce::var& id) const;
    /** A frozen track (daw/Freeze) whose sound the command would change, or null. Such commands
        are refused: its clips, instrument, voice, input stage and effects are locked. */
    te::AudioTrack* frozenTargetOf (const juce::String& type, const juce::var& c);
    /** Whether the track's sound can't be changed: frozen, or being frozen. One that only rests plays
        live from here on (wake), and isn't locked. */
    bool isLocked (te::AudioTrack&);

    /** A track that can hold clips (not a bus), or nullptr. */
    te::AudioTrack* findClipTrack (const juce::var& id) const;

    /** Adds a bus track (named "Bus N", optionally starting with a built-in effect) inside
        the current undo step. nullptr if all bus numbers are taken. */
    te::AudioTrack* addBus (const juce::String& effect);

    /** Vocal tracks: hands each renderer its notes and voicebank (cheap when nothing changed). */
    void updateVocals();
    juce::var describeVocal (te::AudioTrack&);
    /** A voice for the UI: { path, kind, name, error, ... } (void for none). `error`: why it
        can't sing, if already known; `notice`: a DiffSinger track's last render problem. */
    juce::var describeVoice (const juce::File& folder, const juce::String& language, juce::String error, const juce::String& notice,
                             const juce::String& speaker = {});
    /** Checks a chosen voice folder: ok { name, kind } and the voice's own folder in `voiceFolder`
        (a voicebank may be found inside the chosen folder), or why it isn't a voice. */
    juce::var checkVoice (const juce::File& folder, const juce::String& language, juce::File& voiceFolder);
    /** Loads a voicebank for a vocal track (one undo step). Replies { name } or the reason it isn't one. */
    juce::var setVoice (te::AudioTrack&, const juce::File& folder, bool rememberAsLast);
    /** After a voice that was missing (its path as written) was chosen again at `folder`: finds the
        song's others from that, in the same undo step, and adds how many to the reply ("also"). */
    void followMovedVoices (const juce::String& missing, const juce::File& folder, const juce::String& language, juce::var& reply);
    /** A clip's own voice (one undo step), as setVoice. */
    juce::var setClipVoice (te::MidiClip&, const juce::File& folder, bool rememberAsLast);
    /** Asks the user for a voice folder, then `apply`s it (unless cancelled) and replies with its result. */
    void chooseVoice (std::function<juce::var (const juce::File&)> apply, Reply);
    /** Gives a voice to `apply` (which also gets whether the user picked it): the command's `path` (a
        folder, or a ZIP to install), or one the user picks: a ZIP with `zip`, else a folder. */
    void voiceFor (const juce::var& command, std::function<juce::var (const juce::File&, bool)> apply, Reply);
    /** Unpacks a voice's ZIP into `parent` (daw/VoiceZip), then does the same. */
    void installVoice (const juce::File& zip, const juce::File& parent, std::function<juce::var (const juce::File&)> apply, Reply);
    /** A voice dropped on the window: for the vocal track it was dropped on, else a new one. */
    void dropVoice (const juce::File&, const juce::var& trackId);
    /** The voices to offer: those chosen before, and any others the open song sings with. */
    juce::var listVoices();
    juce::var describeVocoder (const vocal::diffsinger::Voice&);
    static juce::var lanesOf (const vocal::diffsinger::Voice&);
    void chooseVocodersFolder (Reply);
    juce::var setVocodersFolder (const juce::File&);
    Clip* findClip (const juce::var& id) const;
    juce::UndoManager& undo() const                   { return project->getEdit().getUndoManager(); }
    void beginEdit (const juce::String& name);
    bool beginGesture (const juce::String& control, const juce::String& gesture, const juce::String& name);

    /** Sets a plugin parameter as an undoable change. Tracktion writes parameter values
        back to the edit asynchronously with undo disabled, so without this, undo would
        skip effect, volume and pan changes. A whole drag is one undo step. */
    void setParameter (te::AutomatableParameter&, float value, const juce::String& control,
                       const juce::String& gesture, const juce::String& undoName);
    struct ParameterChange;
    ParameterChange* openParameterChange = nullptr; // owned by the UndoManager while its gesture is open

    /** Faders moved together (mixing step 4: several selected strips dragged as one), while their
        drag is open: each fader, where it was when the drag began (a fader position), and its
        change in the drag's undo step (owned by the UndoManager). */
    struct GroupFader
    {
        te::AutomatableParameter::Ptr param;
        float start = 0.0f;
        ParameterChange* change = nullptr;
    };
    std::vector<GroupFader> groupFaders;

    /** A parameter a MIDI controller is moving now (daw/MidiControl): several knobs turned together
        are one undo step, which ends when they rest. */
    struct MidiMove
    {
        te::AutomatableParameter::Ptr param;
        ParameterChange* change = nullptr;  // owned by the UndoManager while the gesture is open
        bool writing = false;               // into its automation curve
    };
    std::vector<MidiMove> midiMoves;
    juce::String learningKey;               // the parameter the next controller moved will move
    void useControllers();
    void moveByMidi (te::AutomatableParameter&, float value);
    void endMidiMoves();
    /** Runs something on the message thread, asked for from another one. */
    struct Later final : juce::AsyncUpdater
    {
        std::function<void()> run;
        ~Later() override { cancelPendingUpdate(); }
        void handleAsyncUpdate() override { if (run) run(); }
    };
    struct After final : juce::Timer
    {
        std::function<void()> run;
        void timerCallback() override { stopTimer(); if (run) run(); }
    };
    Later controllersMoved;
    After controllersRest;
    /** The fader of a track, bus or folder (a VCA folder's VCA), or null. */
    te::AutomatableParameter* faderFor (const juce::var& id) const;
    /** mixer.moveFaders: the dragged fader goes where it's dragged, the others by as many dB. */
    juce::var moveFaders (const juce::var& command);
    /** { values: [{ param, value }], gesture }: several of a plugin's parameters as one undo step
        (a point of the EQ's curve has two). */
    juce::var setParameters (te::Plugin&, const juce::var& command, const juce::String& undoName);

    /** An effect's whole settings changed in one undoable step: a preset loaded, or A/B switched. */
    struct SettingsChange;
    struct Compare;
    /** Applies settings as one named undo step. With compareAfter: an A/B switch, whose side
        undo and redo put back too. */
    void changeSettings (te::Plugin&, const juce::ValueTree& settings, const juce::String& undoName,
                         std::optional<Compare> compareAfter = std::nullopt);
    /** effects::describe, plus the effect's A/B side. */
    juce::var describePlugin (te::Plugin&);
    /** A plugin's parameters with what each reads now (plugin.params): those whose names have every word of "find". */
    juce::var parametersOf (te::Plugin&, const juce::var& command);
    /** plugin.setKit, setPad, loadPads and resetPad: the drum sampler's pads. False for any other command. */
    bool padCommand (DrumSampler&, const juce::String& type, const juce::var& command, Reply);
    /** Copies files into the song and puts them on the pads from `note` up (one undo step). */
    void loadPads (DrumSampler&, int note, const juce::Array<juce::File>&, Reply);
    /** plugin.setSound and loadSound: the sampler's recording. False for any other command. */
    bool soundCommand (Sampler&, const juce::String& type, const juce::var& command, Reply);
    void loadSound (Sampler&, const juce::Array<juce::File>&, Reply);

    /** A/B compare per effect (mixing step 2b): the side not playing now, and which side plays.
        Kept for this song only, while it's open. */
    struct Compare
    {
        juce::ValueTree other;
        bool onB = false;
    };
    std::map<te::EditItemID, Compare> compares;

    /** A control held while playing on a track that writes automation: Tracktion records its
        moves into the curve between these (touch mode punches out at the end). */
    te::AutomatableParameter::Ptr writingParameter;
    void endAutomationGesture();
    /** Keeps the curve after each recorded pass as it was (the song's; goes before it). */
    std::unique_ptr<automation::PassKeeper> passKeeper;

    // State broadcasting + autosave
    void valueTreeChanged();
    /** An edit made in a third-party plugin's own window. */
    void pluginEdited();
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) override
    {
        // A clip or track come back (undo, redo) plays what its pitch edits say (pasted ones too).
        if (child.hasType (te::IDs::AUDIOCLIP) || child.hasType (te::IDs::TRACK) || child.hasType (te::IDs::FOLDERTRACK))
            pitchEditsChanged = true;
        noteChangeAtRest (parent, child);
        noteTouched (parent, {}, child);
        valueTreeChanged();
    }
    void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int) override { noteChangeAtRest (parent, child); noteTouched (parent, {}, child); valueTreeChanged(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
    void handleAsyncUpdate() override;

    // What the next refresh describes again. A change to the edit's tree inside a track touches
    // that track (noteTouched); every other reason for a refresh describes every track: this
    // hides AsyncUpdater's triggerAsyncUpdate, so each call in Session (and any new one) does.
    void triggerAsyncUpdate() { refreshAllTracks = true; juce::AsyncUpdater::triggerAsyncUpdate(); }
    /** A refresh for the song's own fields only ("Edited", canPaste): no track is described again. */
    void refreshSongFields() { juce::AsyncUpdater::triggerAsyncUpdate(); }
    /** A refresh that describes this track again (state of its kept outside the edit's tree). */
    void refreshTrack (te::EditItemID id) { touchedTracks.insert (id.toString()); juce::AsyncUpdater::triggerAsyncUpdate(); }
    void noteTouched (const juce::ValueTree& where, const juce::Identifier& property = {}, const juce::ValueTree& child = {});
    /** The tracks the next refresh can take as last sent (by id), or nothing when it describes all. */
    std::optional<std::map<juce::String, juce::var>> takeRefreshScope();
    /** LABEL_REFRESH_CHECK_FILE (the e2e tests): describes every track as well and writes each
        one a partial refresh got wrong to that file. */
    void checkRefresh (const juce::var& state, const std::map<juce::String, juce::var>& kept);
    bool refreshAllTracks = true;
    std::set<juce::String> touchedTracks;
    /** Tracks whose controls followed their automation while playing (no refresh of their own):
        the next refresh describes them, without settling or describing the rest. */
    std::set<juce::String> playedTracks;
    /** Tracks an edit touched, described once more a moment later (and in any refresh before
        then): Tracktion finishes some of an edit's effects on its own a moment after it, out of
        the edit's tree (a clip's crossfades when a neighbour moves). */
    std::set<juce::String> settlingTracks;
    bool settlingNow = false;
    juce::TimedCallback settleRefresh { [this]
    {
        settleRefresh.stopTimer();
        settlingNow = true;
        juce::AsyncUpdater::triggerAsyncUpdate();
    } };
    /** Whether a track as last sent shows something that can change outside the edit's tree, so
        it's described again in every refresh (judged from what was sent, nothing else). */
    static bool changesOnItsOwn (const juce::var& description);
    /** A clip's or take's file that went missing or came back outside Label: its track is
        described again (every 2 s, from the main timer). */
    void noticeFilesComingAndGoing();
    int fileCheckTicks = 0;
    juce::File refreshCheckFile;
    struct RefreshCounts { juce::int64 refreshes = 0, partial = 0, tracksDescribed = 0, mismatches = 0; } refreshCounts;

    /** One track as the window gets it (snapshot's "tracks"); void for a kind it doesn't show. */
    juce::var describeTrack (te::Track&);
    void timerCallback() override;

    // "Edited" in each refresh (dirtyForRefresh), and the check that runs just after one in a big
    // song (checkDirtyLater).
    std::optional<bool> dirtyForRefresh();
    void sendState (juce::var state);
    void forgetSentState();
    bool checkDirty();
    void checkDirtyLater();
    /** Writes the recovery snapshot if the song has unsaved changes (or always, with force:
        a take being recorded must be recoverable even in a song saved a moment ago). */
    void writeRecoveryIfNeeded (bool force = false);
    void playbackContextChanged() override;

    // Recording
    juce::var record();
    void restartLoudnessAtTop (double from);
    juce::var armTrack (te::AudioTrack&, bool on);
    void recordingAboutToStart (te::InputDeviceInstance&, te::EditItemID) override;
    void recordingFinished (te::InputDeviceInstance&, te::EditItemID, const juce::ReferenceCountedArray<te::Clip>&) override;
    /** Takes in progress for the UI: where each starts, and its waveform since the last tick. */
    juce::var liveTakes();
    void writeTakesJournal();
    /** Stops the transport; a recording's takes land in their own undo step ("Record"). */
    void stopTransport();
    /** Takes just recorded become take folders where they overlap audio (takes::addRecording).
        Done after Tracktion's recording callback returns, not inside it. */
    void foldRecordings();
    std::vector<std::pair<te::EditItemID, te::EditItemID>> recordedClips; // track, clip
    std::vector<te::EditItemID> recordedMidiTakes; // MIDI clips recorded in takes mode
    /** This recording loops with "loop passes are takes" on: MIDI records in takes mode. */
    bool midiTakesThisRecording = false;

    struct LiveTake
    {
        te::EditItemID track;
        juce::File file;
        te::RecordingThumbnailManager::Thumbnail::Ptr thumbnail;
        int peaksSent = 0;
    };
    std::vector<LiveTake> recordingTakes;
    bool openedInputForArming = false; // closed again when nothing is armed

    /** MIDI input (daw/MidiInput.h). Instrument tracks the user armed, and the track the user is
        on (the UI's current track): with the "selected track plays MIDI" setting on (the
        default), that one plays the MIDI inputs and records without being armed, as in Logic.
        Neither is saved with the song. */
    juce::Array<te::EditItemID> midiArmed;
    te::EditItemID midiCurrent;
    bool midiFollowsSelection() const;
    /** The MIDI inputs for Settings (a reply): keyboards (physical inputs) with whether each is on. */
    juce::var describeMidiDevices();
    void noticeKeyboards();          // says when another program has a keyboard, and when it's free again
    midiinput::PortWatch midiPorts;
    /** Recording over a MIDI clip: "merge" (the default) or "replace" (daw/MidiInput.h). */
    juce::String midiRecordingMode() const;
    /** project.new with a template: a built-in's tracks, or a copy of the user's template. */
    juce::var newFromTemplate (const juce::String& id);
    /** A song just made from a built-in template: its undo history is cleared once it settles. */
    bool clearHistoryWhenSettled = false;
    /** Loop-recording MIDI keeps each pass as a take of one clip (on by default; off: passes
        merge or replace as midiRecordingMode says). A Settings choice, not saved with the song. */
    bool midiLoopTakes() const;
    /** Sets the MIDI recorder's mode: takes while a loop recording with midiLoopTakes runs,
        otherwise midiRecordingMode. */
    void applyMidiRecordingMode();
    /** Arranging behaviour (Settings, saved with the app, not the song): auto crossfade and
        anti-click edge fades, both on by default (daw/ClipEdits.h). */
    clipedits::Behaviour clipBehaviour() const;
    /** Normalize's target peak (dBFS, -1 by default). */
    double normalizeTargetDb() const;
    /** Applies the behaviour to every audio clip outside take folders (what Tracktion plays
        follows the user's fades). Cheap when nothing changed. */
    void syncClipEdits();
    void sungClipsPlayOnce();
    /** Quantize on input: a grid name from midiinput::grids() ("off" by default). */
    juce::String midiQuantise() const;
    midiinput::Touch midiTouch() const;
    /** Connects the MIDI inputs to exactly the armed tracks and the current one (if it follows). */
    void syncMidiInput (bool evenWhileRecording = false);
    /** What was played on the MIDI inputs, recording or not (daw/MidiCapture.h). */
    midicapture::Recorder midiCapture;
    /** Edit → Capture MIDI: the latest take as a MIDI clip on each track that plays MIDI. */
    juce::var captureMidi();
    /** Tracktion's device list changed (its MIDI inputs arrive a moment after start, keyboards
        come and go): the merged input may be new, so connect it again. */
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    /** The status bar's MIDI light: a meter client on the merged input (attached when it appears). */
    te::LevelMeasurer::Client midiActivity;
    juce::WeakReference<te::LevelMeasurer> midiActivityMeter;
    void watchMidiActivity();
    void attachMeter();
    void detachMeter();

    DawEngine& daw;
    Emit emit;
    EmitJson emitJson;
    PeakCache peaks;
    std::unique_ptr<Project> project;
    std::optional<recovery::Snapshot> pendingRecovery;
    std::unique_ptr<juce::FileChooser> chooser;
    Exporter exporter;
    bool dirtyBeforeStems = false; // what "unsaved changes" was when a stem render started
    bool bouncing = false;         // a bounce in place from its start (waiting for vocals) to its reply
    /** The track a freeze is rendering: locked as a frozen track is until it ends (frozenTargetOf). */
    std::optional<te::EditItemID> freezing;
    PluginLibrary pluginLibrary { daw.getEngine() };
    PluginWindows pluginWindows;
    /** Copied clips, earliest first. Times and tracks are relative to the group, so a
        paste keeps the clips' spacing and their arrangement across tracks. */
    struct ClipboardItem
    {
        std::optional<te::ClipCopy> copy; // a clip, or
        juce::ValueTree folder;           // a take folder (takes::toState)
        juce::var trackId;   // where it came from (the default paste target)
        int trackOffset = 0; // tracks below the group's top track
        double offset = 0;   // beats after the group's start
        double length = 0;   // seconds
        std::optional<clipmove::Size> size; // in beats, for clips that keep them
    };
    std::vector<ClipboardItem> clipboard;
    /** Where a cut group started: a paste back there with ripple on reopens exactly the gaps the
        cut closed (ripple::openGaps), so cut then paste puts the song back. */
    std::optional<double> clipboardCutFrom;

    /** Repeated pastes without moving the playhead go end to end instead of piling up
        on one spot: pasteNext is where that next paste goes, pasteMarker the playhead
        position it applies to. */
    std::optional<double> pasteNext;
    double pasteMarker = 0;

    /** The clips a command names, by "ids" (array) or "id". Missing ones are skipped. */
    juce::Array<Clip*> clipsIn (const juce::var& command) const;
    /** The take folders a command names (the same way). */
    juce::StringArray foldersIn (const juce::var& command) const;
    /** Tracks that can hold clips (not buses), top to bottom. */
    juce::Array<te::AudioTrack*> clipTracks() const;
    void copyToClipboard (const juce::Array<Clip*>&, const juce::StringArray& folders, bool cut);
    /** A take folder's recordings copied into this song's audio folder, if they are elsewhere. */
    void adoptFolderAudio (takes::Folder&);

    te::MPESourceID auditionSource = te::createUniqueMPESourceID();
    std::shared_ptr<SungPhrases> sungPhrases;   // null when the user has them not kept
    void keepSungPhrases (bool);
    /** Keeps the sound of tracks with third-party plugins once a saved song is left alone a while. */
    keptsound::Keeper keeper;
    int keptAtSave = -1;                         // the save (Project::getSavedCount) it last went over
    juce::uint32 lastBusyTime = 0;               // when it last had to wait
    void keepTrackSounds();

    /** Resting (daw/KeptSound): a track whose plugins take a large share of the time a block has plays
        its kept sound while the song is stopped and saved, until something touches it. */
    std::map<juce::String, float> trackLoads;    // by track id: its plugins' share, smoothed, while it played live
    std::set<juce::String> heavyTracks;
    std::set<juce::String> restAsked;            // Rest Now: heavy or not, steady or not, until something wakes it
    std::set<juce::String> keptLive;             // the user woke it: not put to rest again until they ask
    juce::var restNow (te::AudioTrack&);
    int loadsOfSong = -1;                        // the song (songSerial) they are about
    juce::uint32 lastPlayedTime = 0, lastWokenTime = 0;
    juce::var savedSong;                         // project.json as saved, for the save (restSaved) of the song (restSong)
    int restSaved = -1, restSong = -1;
    static constexpr double defaultRestAbove = 10.0;
    bool changingRest = false;                   // a track is put to rest or woken: not a change to the song
    std::set<juce::String> toWake;               // changed; woken in the next update
    void noteTrackLoads();
    void restHeavyTracks();
    /** What on the track itself keeps it from resting now ("armed", "selected", "automation", "window",
        "crashed"), or empty. asked: the user had it rest, so being selected doesn't count. */
    juce::String inUse (te::AudioTrack&, bool asked);
    /** Whether a track that plays can change to its kept sound now without that being heard: neither has
        made or will make a sound for a moment. */
    bool canRestUnheard (te::AudioTrack&, const keptsound::Kept&);
    /** Why a heavy track plays live (AwakeReason in protocol.ts), for the load panel. */
    juce::String whyAwake (te::AudioTrack&);
    void wake (te::AudioTrack&, bool forNow = false); // forNow: one the user had rest does so again after
    void wakeAll();
    void wakeFor (te::AutomatableParameter&);
    void noteChangeAtRest (const juce::ValueTree& where, const juce::ValueTree& child = {});
    /** Undo and redo set plugins' controls with no change to the song's tree: wakes the resting tracks
        whose controls `change` moved. */
    void wakeWhereControlsMove (const std::function<void()>& change);
    void stopKeepingSounds();
    juce::SharedResourcePointer<vocal::VocalEngine> vocalEngine; // render threads + voice caches
    std::map<juce::String, std::map<juce::String, juce::String>> voiceErrors; // track id -> voice path -> why it can't sing
    std::vector<juce::File> bundlesToDeleteOnExit;
    /** An untitled song's folder that nothing needs any more. Clips copied from it still do: it then goes
        when Label closes (or at the next start). */
    void deleteUntitled (const juce::File& bundle);

    juce::String lastRecoveryText;

    // What the window was last sent (sendState): the song's own fields as text, each track (id,
    // JSON text, and the description it was made from, which a refresh reuses for a track it
    // didn't touch), and the send's number.
    juce::String sentTop;
    struct SentTrack { juce::String id, text; juce::var description; };
    std::vector<SentTrack> sentTracks;
    int sentSeq = 0;

    // Whether the song has unsaved changes, as last worked out (checkDirty), for the saved copy
    // it was compared with (Project::getSavedCount), and how long that took.
    std::optional<bool> knownDirty;
    int knownDirtySaves = -1;
    double dirtyCheckMs = 0.0;
    double inlineDirtyCheckMs = 20.0; // slower than this: after the refresh (LABEL_DIRTY_CHECK_INLINE_MS)
    juce::uint64 songChanges = 0, songChangesChecked = 0; // changes to the Edit's tree, and as of the last check
    bool refreshForDirtyCheck = false;                    // the next refresh was asked for by checkDirtyLater
    juce::uint32 dirtyCheckWaitingSince = 0;              // when the pending check was first asked for
    juce::TimedCallback dirtyCheck { [this] { checkDirtyLater(); } };
    juce::uint32 lastChangeTime = 0, lastAutosavedChange = 0;
    juce::String activeGesture; // the control whose continuous change is one open undo step

    // An AI turn (beginTurn): its one undo step, and Tracktion kept from starting others.
    std::unique_ptr<te::Edit::UndoTransactionInhibitor> turnInhibitor;
    juce::String turnName;
    bool inTurn = false, turnStepOpen = false;
    /** Starts an undo step called `name`, or in an AI turn joins the turn's one step. */
    void newUndoStep (const juce::String& name);
    void runTools (const juce::var& command, Reply);
    /** project.measure: renders the song, or each track of it, to files nobody keeps and answers with
        what they measure (the assistant's measure_sound). */
    void measureSound (const juce::var& command, Reply);
    /** The answer to "What's causing this?" (project.measure "causes"), from the render that just ended. */
    juce::var causesFound (double startsAt) const;
    bool measuring = false;

    // The AI's open turn (ai.beginTurn ... ai.endTurn): its runner, and when it last did
    // something (a turn left open by a client that went away ends itself after a minute).
    std::unique_ptr<ai::Commands> aiCommands;
    std::unique_ptr<ai::ToolRunner> aiRunner;
    juce::uint32 lastAiCall = 0;
    // Longer than LabelMCP's own pause (2 minutes), which ends an agent's turn first.
    static constexpr juce::uint32 aiTurnIdleMs = 150000;
    // True while one of the AI's own calls runs: its changes join the turn's step; any other
    // change while an outside agent's turn is open is the user's, and ends that turn first.
    bool inAiCall = false;
    bool endsAgentTurn() const;
    juce::String startAiTurn (const juce::var& command);
    void endAiTurn();

    // The chat panel's assistant (step 3): its settings live in Label's preferences, its key in
    // the system's credential store (ai/Keys), never here.
    ai::ProviderSettings aiSettings();
    static juce::String aiKeyName (const ai::ProviderSettings&);
    juce::var describeAiSettings();
    void handleAssistant (const juce::String& type, const juce::var& command, Reply);
    // Last of the AI members: destroyed first, so its worker stops before the runner goes.
    std::unique_ptr<ai::Agent> agent;
    /** Keeps the assistant's chat with the song (app data, ai/Chat.h). */
    void saveChat();
    void chatFollowsSaveAs (const juce::File& before, bool wasUntitled);
    // LabelMCP's door (open only while the user lets agents in); destroyed before the agent.
    std::unique_ptr<ai::AgentPipe> agentPipe;
    static juce::File mcpHelper();
    bool wasPlaying = false;
    bool lastTickShowedLoudness = false; // momentary or short-term had a value at the last tick
    /** The position the last tick showed: a stopped playhead moved by anyone but the UI (the AI,
        LabelMCP) gets one tick, so the UI shows it there. */
    double lastTickPosition = -1.0;

    te::LevelMeasurer::Client meterClient;
    juce::WeakReference<te::LevelMeasurer> meteredLevels;

    /** One meter client per track, keyed by track id (weak: tracks come and go). */
    struct TrackMeter
    {
        te::LevelMeasurer::Client client;
        juce::WeakReference<te::LevelMeasurer> measurer;
        juce::uint32 lastHeard = 0; // when it last made a sound
        ~TrackMeter()   { if (auto* m = measurer.get()) m->removeClient (client); }
    };
    std::map<juce::String, std::unique_ptr<TrackMeter>> trackMeters;
    juce::var trackLevels();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
};

} // namespace label
