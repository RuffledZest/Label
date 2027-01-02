#include "daw/SafeWrite.h"
#include "daw/Session.h"
#include "bridge/JsonText.h"
#include "ai/Chat.h"
#include "ai/Keys.h"
#include "ai/Tools.h"
#include "isolation/IsolatedPlugin.h"
#include "daw/Instruments.h"
#include "daw/BuiltInPresets.h"
#include "daw/Presets.h"
#include "daw/Outputs.h"
#include "daw/Sends.h"
#include "daw/Sidechain.h"
#include "daw/Slices.h"
#include "daw/SongPackage.h"
#include "daw/SongEnd.h"
#include "daw/SungPhrases.h"
#include "daw/SongKey.h"
#include "daw/SynthSound.h"
#include "daw/MidiControl.h"
#include "daw/Bounce.h"
#include "daw/Browser.h"
#include "daw/SongNotes.h"
#include "daw/SongVersions.h"
#include "daw/Channel.h"
#include "daw/ClipEdits.h"
#include "daw/ClipJoin.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/TempoDetection.h"
#include "daw/Transients.h"
#include "daw/ClipTempo.h"
#include "daw/Controllers.h"
#include "daw/Tempo.h"
#include "daw/Markers.h"
#include "daw/DrumHits.h"
#include "daw/Melody.h"
#include "daw/TrackCopy.h"
#include "daw/TrackOrder.h"
#include "daw/VoiceZip.h"
#include "daw/UnusedAudio.h"
#include "daw/DemoSong.h"
#include "daw/Folders.h"
#include "daw/Freeze.h"
#include "daw/Harmony.h"
#include "daw/DawProject.h"
#include "daw/DawProjectImport.h"
#include "daw/DrumFiles.h"
#include "dsp/DrumSampler.h"
#include "dsp/Sampler.h"
#include "dsp/Spectrum.h"
#include "dsp/DrumSounds.h"
#include "daw/Ripple.h"
#include "daw/Sections.h"
#include "daw/Log.h"
#include "daw/AppFolders.h"
#include "daw/AudioQuantize.h"
#include "vocal/core/VocalPlugin.h"
#include "vocal/core/VocalScore.h"
#include "vocal/core/VoicePicture.h"
#include "vocal/core/VoiceTerms.h"
#include "vocal/core/ScoreImport.h"
#include "daw/MidiInput.h"
#include "daw/Templates.h"
#include "daw/MidiTakes.h"
#include "daw/MissingFiles.h"
#include "daw/LatencyProbe.h"
#include "vocal/core/LiveTone.h"
#include "daw/MidiExport.h"
#include "daw/WarpMarkers.h"
#include "daw/YourVoices.h"
#include "daw/RecentSongs.h"
#include "daw/UiLanguage.h"
#include "daw/ValueSearch.h"
#include "daw/UiSize.h"
#include "vocal/english/English.h"
#include "vocal/utau/Kana.h"

#include <numeric>

namespace label
{

using namespace tracktion::literals;

namespace
{
    /** A clip's pitch edits for the window: [start, end, semitones] in seconds of its recording,
        with the drift flattened (0-1) as a fourth value when there is some. */
    juce::var pitchEditsOf (const tracktion::engine::WaveAudioClip& clip)
    {
        juce::Array<juce::var> list;
        for (const auto& e : label::pitchedits::editsOf (clip))
            list.add (e.drift > 0.0 ? juce::Array<juce::var> { e.start, e.end, e.semitones, e.drift }
                                    : juce::Array<juce::var> { e.start, e.end, e.semitones });
        return list;
    }

    /** A clip's warp markers for the window: { source, at } in seconds, in order. */
    juce::var warpMarkersOf (const tracktion::engine::WaveAudioClip& clip)
    {
        juce::Array<juce::var> list;
        for (const auto& marker : label::warp::markersOf (clip))
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("source", marker.source);
            o->setProperty ("at", marker.at);
            list.add (juce::var (o));
        }
        return list;
    }

    /** The undo history panel's list: the steps that can be undone, oldest first (the newest
        historyLimit), and those that can be redone, next first. Unnamed steps read "Edit". */
    constexpr int historyLimit = 100;

    juce::var describeHistory (const juce::UndoManager& um)
    {
        const auto named = [] (const juce::String& name) { return juce::var (name.isEmpty() ? juce::String ("Edit") : name); };

        juce::Array<juce::var> done, undone;
        const auto undos = um.getUndoDescriptions(); // newest first
        for (int i = juce::jmin (undos.size(), historyLimit); --i >= 0;)
            done.add (named (undos[i]));
        for (const auto& name : um.getRedoDescriptions())
            undone.add (named (name));

        auto* history = new juce::DynamicObject();
        history->setProperty ("undo", done);
        history->setProperty ("redo", undone);
        history->setProperty ("earlier", juce::jmax (0, undos.size() - historyLimit)); // steps not listed
        return juce::var (history);
    }
}

namespace
{
    constexpr int tickRateHz = 30;
    constexpr juce::uint32 autosaveDelayMs = 1500;   // after the last edit
    constexpr float meterFloorDb = -100.0f;

    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> fields)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [key, value] : fields)
            o->setProperty (key, value);
        return juce::var (o);
    }

    juce::var ok (std::initializer_list<std::pair<const char*, juce::var>> fields = {})
    {
        auto result = object (fields);
        result.getDynamicObject()->setProperty ("ok", true);
        return result;
    }

    juce::var fail (const juce::String& message, const juce::String& code = {})
    {
        auto result = object ({ { "ok", false }, { "error", message } });
        if (code.isNotEmpty())
            result.getDynamicObject()->setProperty ("code", code);
        return result;
    }

    double number (const juce::var& v, double fallback)
    {
        return (v.isDouble() || v.isInt() || v.isInt64()) ? (double) v : fallback;
    }

    tracktion::TimePosition seconds (const juce::var& v, double fallback = 0.0)
    {
        return tracktion::TimePosition::fromSeconds (juce::jmax (0.0, number (v, fallback)));
    }

    juce::String idOf (const te::EditItem& item)    { return item.itemID.toString(); }

    bool forgetsPanels()    { return juce::SystemStats::getEnvironmentVariable ("LABEL_FORGET_PANELS", {}).isNotEmpty(); }

    juce::Array<juce::File> filesFrom (const juce::var& paths)
    {
        juce::Array<juce::File> files;

        if (auto* array = paths.getArray())
            for (const auto& p : *array)
                if (juce::File::isAbsolutePath (p.toString()))
                    files.add (juce::File (p.toString()));

        return files;
    }

    /** Leaves only the newest untitled bundle the recovery file points to; untitled
        songs from earlier sessions that weren't kept are just clutter. */
    /** Where songs' assistant chats are kept (ai/Chat.h): app data, never the song's folder. */
    juce::File chatsFolder()    { return localDataFolder().getChildFile ("Chats"); }

    juce::File chatFileOf (const juce::File& bundle)    { return ai::chat::fileFor (chatsFolder(), bundle); }

    /** A key as the page's KeyboardEvent names it. */
    juce::var describeKey (const juce::KeyPress& pressed)
    {
        const auto code = pressed.getKeyCode();
        const auto mods = pressed.getModifiers();
        juce::String key;

        for (const auto& [named, name] : { std::pair { juce::KeyPress::homeKey, "Home" }, std::pair { juce::KeyPress::endKey, "End" },
                                           std::pair { juce::KeyPress::returnKey, "Enter" }, std::pair { juce::KeyPress::deleteKey, "Delete" },
                                           std::pair { juce::KeyPress::backspaceKey, "Backspace" }, std::pair { juce::KeyPress::insertKey, "Insert" },
                                           std::pair { juce::KeyPress::pageUpKey, "PageUp" }, std::pair { juce::KeyPress::pageDownKey, "PageDown" },
                                           std::pair { juce::KeyPress::escapeKey, "Escape" }, std::pair { juce::KeyPress::tabKey, "Tab" } })
            if (code == named)
                key = name;

        for (int f = 0; f < 12; ++f)
            if (code == juce::KeyPress::F1Key + f)
                key = "F" + juce::String (f + 1);

        // With Ctrl held the character is a control code: the key's own letter then.
        const auto character = pressed.getTextCharacter();
        if (key.isEmpty())
            key = juce::String::charToString (character > 32 ? character : (juce::juce_wchar) code).toLowerCase();

        return object ({ { "key", key }, { "ctrlKey", mods.isCtrlDown() }, { "metaKey", mods.isCommandDown() && ! mods.isCtrlDown() },
                         { "altKey", mods.isAltDown() }, { "shiftKey", mods.isShiftDown() } });
    }

    void cleanUpUntitledBundles (const std::optional<recovery::Snapshot>& keep)
    {
        // An untitled song's name comes round again: its chat goes with it.
        for (const auto& dir : Project::untitledFolder().findChildFiles (juce::File::findDirectories, false, "*." LABEL_PROJECT_EXTENSION))
            if (! keep.has_value() || dir != keep->bundle)
            {
                chatFileOf (dir).deleteFile();
                dir.deleteRecursively();
            }
    }
}

//==============================================================================
Session::Session (DawEngine& d, Emit e, EmitJson j)
    : daw (d),
      emit (std::move (e)),
      emitJson (std::move (j)),
      peaks (d.getEngine().getAudioFileFormatManager().readFormatManager),
      preview (d.getDeviceManager(), d.getEngine().getAudioFileFormatManager().readFormatManager),
      versionSound (d.getEngine()),
      keeper (d.getEngine())
{
    preview.onEnded = [this] { emit ("browser.previewEnded", object ({ { "path", previewPath } })); };

    // Knobs and faders of a MIDI keyboard (daw/MidiControl): heard on the MIDI thread, used here.
    controllersMoved.run = [this] { if (project != nullptr) useControllers(); };
    controllersRest.run = [this] { endMidiMoves(); };
    midiCapture.controllerMoved = [this] { controllersMoved.triggerAsyncUpdate(); };

    pendingRecovery = recovery::find();
    cleanUpUntitledBundles (pendingRecovery);

    uiSize = uisize::get (daw.getSettings());

    // Tests set this to 0 to see a big song's way of showing "Edited" in a small one.
    if (const auto ms = juce::SystemStats::getEnvironmentVariable ("LABEL_DIRTY_CHECK_INLINE_MS", {}); ms.containsOnly ("0123456789.") && ms.isNotEmpty())
        inlineDirtyCheckMs = ms.getDoubleValue();

    // The e2e tests set this: each refresh that describes only the touched tracks is checked
    // against describing them all, and any difference is written to this file.
    if (const auto path = juce::SystemStats::getEnvironmentVariable ("LABEL_REFRESH_CHECK_FILE", {}); juce::File::isAbsolutePath (path))
        refreshCheckFile = juce::File (path);

    // MIDI keyboards: Tracktion lists its MIDI inputs only after a rescan (daw/MidiInput.h).
    midiinput::prepare (d.getEngine());
    applyMidiRecordingMode();
    midiinput::setQuantise (d.getEngine(), midiQuantise());
    midiinput::setTouch (midiTouch());
    vocal::LiveTone::setLiveSources (midiinput::liveSources (d.getEngine()));
    d.getEngine().getDeviceManager().addChangeListener (this);

    // The chat panel's assistant: tools run through the same runner as ai.beginTurn/ai.call.
    agent = std::make_unique<ai::Agent> (ai::Agent::Host {
        [this] (const juce::String& asked, const juce::var& focus)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("turn", asked);
            o->setProperty ("focus", focus);
            return startAiTurn (juce::var (o));
        },
        [this] (const juce::var& focus)
        {
            auto song = snapshot();
            if (auto* d = song.getDynamicObject())
                d->setProperty ("position", project->getEdit().getTransport().getPosition().inSeconds());
            return ai::describeContext (song, ai::focusFrom (focus));
        },
        [this] (const juce::String& tool, const juce::var& args, bool confirmed, std::function<void (juce::var)> done)
        {
            if (aiRunner == nullptr)
                return done (fail ("No AI turn is open."));

            lastAiCall = juce::Time::getMillisecondCounter();
            // The user said yes in the chat panel to this one call.
            if (confirmed)
                aiRunner->confirmDelete = [] (const juce::String&) { return true; };
            const juce::ScopedValueSetter<bool> calling (inAiCall, true);
            aiRunner->start (tool, args, std::move (done));
            aiRunner->confirmDelete = nullptr;
        },
        [this] { if (measuring) cancelExport(); },
        [this] { endAiTurn(); },
        [this] (const juce::Identifier& event, const juce::var& payload)
        {
            if (event == juce::Identifier ("ai.done"))
                saveChat();
            emit (event, payload);
        } });

    // The user's own agents (LabelMCP), only if they let them in.
    agentPipe = std::make_unique<ai::AgentPipe> ([this] (const juce::String& type, const juce::var& command, std::function<void (juce::var)> reply)
    {
        handle (type, command, std::move (reply));
    });
    if (daw.getSettings().getBoolValue ("aiAgents", false))
        agentPipe->start();

    // Where DiffSinger voices find their vocoders (vocal.setVocodersFolder).
    if (const juce::File vocoders (daw.getSettings().getValue ("vocodersFolder")); juce::File::isAbsolutePath (vocoders.getFullPathName()))
        vocalEngine->setVocodersFolder (vocoders);

    // What DiffSinger voices sang is kept, so a song opens with it.
    if (daw.getSettings().getBoolValue ("keepSung", true))
        keepSungPhrases (true);

    // Takes cut off by a crash are repaired first, whatever happens to the song: an unrepaired
    // take can crash anything that opens it (see Recording.h).
    if (! pendingRecovery.has_value())
    {
        for (const auto& take : recording::readJournal())
        {
            juce::int64 frames = 0;
            (void) recording::repairWav (take.file, frames);
        }

        recording::clearJournal();
    }

    peaks.onReady = [this] (const juce::String&) { triggerAsyncUpdate(); };

    // A third-party plugin crashed in its helper: Label carries on, the plugin is silent.
    isolation::setCrashListener ([this] (isolation::IsolatedPlugin& crashed)
    {
        if (versionSound.owns (crashed))
            return logLine (crashed.getName() + " crashed while an earlier version was being rendered");
        if (keeper.owns (crashed))
            return logLine (crashed.getName() + " crashed while its track's sound was being kept");

        // In the log too (#66): a tester's log then says what went silent, and when.
        logLine (crashed.getName() + " crashed in its plugin helper; it is silent until reloaded");
        emit ("app.notice", object ({ { "message", crashed.getName() + " crashed. Label kept going; the plugin is silent until "
                                                   "you reload it (click its name in the mixer)." } }));
        triggerAsyncUpdate();
    });

    // A control moved in a plugin's own window: its lane can be added (mixing step 7).
    isolation::setTouchListener ([this] (isolation::IsolatedPlugin& p) { if (! keeper.owns (p) && ! versionSound.owns (p)) triggerAsyncUpdate(); });

    // Edits made there change nothing in the song's tree until it is next written.
    isolation::setEditListener ([this] (isolation::IsolatedPlugin& p) { if (! keeper.owns (p) && ! versionSound.owns (p)) pluginEdited(); });
    pluginWindows.onEdit = [this] { pluginEdited(); };

    // Keys a plugin had no use for: the page acts on the few that make sense from its window.
    const auto keyPressed = [this] (const juce::KeyPress& key) { emit ("plugin.key", describeKey (key)); };
    isolation::setKeyListener (keyPressed);
    pluginWindows.onKey = keyPressed;

    openProject (Project::createUntitled (daw.getEngine()));
    startTimer (500);
}

Session::~Session()
{
    *alive = false;
    isolation::setCrashListener (nullptr);
    isolation::setTouchListener (nullptr);
    isolation::setEditListener (nullptr);
    isolation::setKeyListener (nullptr);
    daw.getEngine().getDeviceManager().removeChangeListener (this);
    if (auto* meter = midiActivityMeter.get())
        meter->removeClient (midiActivity);
    stopLooking->store (true);                 // a search for files stops at the next one
    lookThread.removeAllJobs (true, -1);
    importThread.removeAllJobs (false, 30000); // let a copy in progress finish (no half-copied files)
    stopDetecting->store (true);               // a tempo detection or search for hits stops at its next block
    tempoThread.removeAllJobs (true, -1);
    transientThread.removeAllJobs (true, -1);
    pitchThread.removeAllJobs (true, -1);
    dawProjectThread.removeAllJobs (true, -1);
    ++*listGeneration;                         // a listing stops at its next entry
    browserThread.removeAllJobs (true, -1);
    stopTimer();
    cancelPendingUpdate();

    forgetVersionSounds();
    keeper.stop();
    exporter.stop(); // an export, bounce or freeze reads the song from a thread of its own
    if (project != nullptr)
    {
        writingParameter = nullptr; // before its song goes
        passKeeper.reset();
        endMidiMoves();
        midiCapture.detach();
        detachMeter();
        project->getEdit().getTransport().removeListener (this);
        project->getEdit().state.removeListener (this);
        project.reset();
    }

    for (const auto& bundle : bundlesToDeleteOnExit)
        bundle.deleteRecursively();
}

void Session::deleteUntitled (const juce::File& bundle)
{
    if (clipboard.empty())
        bundle.deleteRecursively();
    else
        bundlesToDeleteOnExit.push_back (bundle);
}

//==============================================================================
juce::var Session::openProject (std::unique_ptr<Project> newProject)
{
    endAutomationGesture(); // a control held in the previous song
    endAiTurn();            // an AI turn belongs to the song it started in
    passKeeper.reset();
    exporter.stop(); // (the commands refuse while one runs)
    stopKeepingSounds();

    if (project != nullptr)
    {
        if (project->getEdit().getTransport().isRecording())
            project->getEdit().getTransport().stop (false, true);

        detachMeter();
        endMidiMoves();
        learningKey.clear();
        midiCapture.detach();
        midiCapture.clear(); // another song's playing isn't this one's take
        project->getEdit().getTransport().removeListener (this);
        project->getEdit().state.removeListener (this);

        if (project->isUntitled() && project->getBundle() != newProject->getBundle())
        {
            const auto oldBundle = project->getBundle();
            project.reset();
            chatFileOf (oldBundle).deleteFile();
            deleteUntitled (oldBundle);
        }
    }

    project = std::move (newProject);
    ++songSerial;
    currentSong->store (songSerial); // a search for an earlier song's hits stops
    renderingPitchCopies.clear();     // (those renders stop too)
    comparingPitch.clear();
    pitchEditsChanged = true;         // its clips find their corrected copies, or have them made
    knownDirty.reset(); // worked out afresh for this song (dirtyForRefresh)
    dirtyCheck.stopTimer();
    compares.clear();
    pasteNext.reset();        // the clipboard comes along, but where its next paste goes was a place in the last song
    clipboardCutFrom.reset(); // (and so were the gaps a cut closed there)
    midiArmed.clear();
    midiCurrent = {};

    auto& edit = project->getEdit();

    // Curves always play; tracks whose mode isn't "read" write them (Tracktion checks the mode).
    edit.getAutomationRecordManager().setReadingAutomation (true);
    edit.getAutomationRecordManager().setWritingAutomation (true);
    passKeeper = std::make_unique<automation::PassKeeper> (edit);
    edit.state.addListener (this);
    edit.getTransport().addListener (this);
    edit.playInStopEnabled = true; // keep the graph running when stopped, so notes can be auditioned
    edit.getTransport().ensureContextAllocated();
    attachMeter();
    syncMidiInput();

    // The assistant's chat about this song (a request still running for the last one stops).
    if (agent != nullptr)
    {
        agent->loadChat (ai::chat::read (chatFileOf (project->getBundle()), project->getBundle()));
        emit ("ai.chat", object ({}));
    }

    forgetSentState();
    lastRecoveryText.clear();
    triggerAsyncUpdate();
    return ok();
}

juce::var Session::describeRecovery() const
{
    if (! pendingRecovery.has_value())
        return {};

    return object ({ { "name", pendingRecovery->untitled ? juce::String ("Untitled")
                                                          : pendingRecovery->bundle.getFileNameWithoutExtension() },
                     { "savedAt", pendingRecovery->savedAt.toISO8601 (true) } });
}

void Session::clearRecovery()
{
    // Work from before a crash stays until the user restores or discards it, also when they close
    // Label at the question, or Label was started by opening a song.
    if (! pendingRecovery.has_value())
        recovery::clear();
}

juce::var Session::recover (bool restore)
{
    if (! pendingRecovery.has_value())
        return fail ("There's nothing to recover.");

    const auto snapshot = *pendingRecovery;
    const auto takes = recording::readJournal();

    for (const auto& take : takes)
    {
        juce::int64 frames = 0;
        (void) recording::repairWav (take.file, frames);
    }

    if (! restore)
    {
        pendingRecovery.reset();
        clearRecovery();
        recording::clearJournal();

        if (snapshot.untitled)
            snapshot.bundle.deleteRecursively();

        triggerAsyncUpdate();
        return ok();
    }

    juce::String error;
    juce::StringArray warnings;
    auto recovered = Project::open (daw.getEngine(), snapshot.bundle, error, warnings, &snapshot.project);

    if (recovered == nullptr)
        return fail ("Couldn't recover the project: " + error); // still there to try again

    pendingRecovery.reset();
    openProject (std::move (recovered));

    // Takes that were still recording when Label stopped go back on their tracks.
    if (! takes.empty())
    {
        beginEdit ("Recover Recording");

        for (const auto& take : takes)
        {
            juce::String takeError;

            if (recording::restoreTake (project->getEdit(), take, takeError) == nullptr)
                warnings.add (takeError);
        }
    }

    recording::clearJournal();
    return ok ({ { "warnings", warnings } });
}

//==============================================================================
te::AudioTrack* Session::findTrack (const juce::var& id) const
{
    return dynamic_cast<te::AudioTrack*> (te::findTrackForID (project->getEdit(), te::EditItemID::fromVar (id)));
}

te::FolderTrack* Session::findFolder (const juce::var& id) const
{
    return dynamic_cast<te::FolderTrack*> (te::findTrackForID (project->getEdit(), te::EditItemID::fromVar (id)));
}

std::optional<juce::var> Session::folderCommand (const juce::String& type, const juce::var& c)
{
    auto* folder = findFolder (c["id"]);

    if (folder == nullptr || type == "track.setOutput") // the same for a track
        return std::nullopt;

    auto& edit = project->getEdit();

    if (type == "track.delete")
    {
        // The folder and its tracks (Ctrl+Z brings them all back); folder.unpack keeps the tracks.
        beginEdit ("Delete Folder");

        for (auto* inside : folder->getAllAudioSubTracks (true))
            sidechain::forgetSource (*inside);

        edit.deleteTrack (folder);
        return ok();
    }

    if (type == "folder.unpack")
    {
        beginEdit ("Unpack Folder");
        folders::unpack (edit, *folder);
        return ok();
    }

    if (type == "folder.setCollapsed")
    {
        folders::setCollapsed (*folder, (bool) c["on"]);
        return ok();
    }

    if (type == "track.rename")
    {
        if (c["name"].toString().trim().isEmpty())
            return fail ("A folder needs a name.");

        beginEdit ("Rename Folder");
        folders::setName (*folder, c["name"].toString(), &undo());
        return ok();
    }
    if (type == "track.setMute")  { beginEdit ("Mute"); folder->setMute ((bool) c["on"]); return ok(); }
    if (type == "track.setSolo")  { beginEdit ("Solo"); sends::setSolo (*folder, (bool) c["on"]); return ok(); }

    if (type == "folder.setVca")
    {
        if (folders::isVca (*folder) != (bool) c["on"])
        {
            beginEdit ((bool) c["on"] ? "Make Folder a VCA" : "Make Folder Sum Its Tracks");
            folders::setVca (*folder, (bool) c["on"], &undo());
        }
        return ok();
    }

    if (type == "track.setVolume" && folders::isVca (*folder))
    {
        setParameter (*folders::faderOf (*folder), te::decibelsToVolumeFaderPosition ((float) juce::jlimit (-100.0, 12.0, number (c["db"], 0.0))),
                      idOf (*folder) + "/volume", c["gesture"].toString(), "VCA Volume");
        return ok();
    }

    if (type == "track.setPan" && folders::isVca (*folder))
        return fail ("A VCA folder has no pan (its tracks keep their own).");

    if (type == "track.setVolume" || type == "track.setPan")
    {
        if (auto* vp = folders::volumeOf (*folder))
        {
            if (type == "track.setVolume")
                setParameter (*vp->volParam, te::decibelsToVolumeFaderPosition ((float) juce::jlimit (-100.0, 12.0, number (c["db"], 0.0))),
                              idOf (*folder) + "/volume", c["gesture"].toString(), "Folder Volume");
            else
            {
                const auto pan = (float) juce::jlimit (-1.0, 1.0, number (c["pan"], 0.0));
                setParameter (*vp->panParam, std::abs (pan) < 0.005f ? 0.0f : pan, idOf (*folder) + "/pan", c["gesture"].toString(), "Pan");
            }
        }

        return ok();
    }

    if (type == "track.setColour")
    {
        if (! trackorder::parseColour (c["colour"].toString()))
            return fail ("A track colour is #rrggbb.");

        beginEdit ("Change Folder Colour");
        trackorder::setColour (*folder, c["colour"].toString());
        return ok();
    }

    if (type == "track.move")
    {
        te::Track* before = nullptr;

        if (c["before"].toString().isNotEmpty() && (before = te::findTrackForID (edit, te::EditItemID::fromVar (c["before"]))) == nullptr)
            return fail ("That track no longer exists.");

        if (c["into"].toString().isNotEmpty())
            return fail ("A folder can't go inside another folder.");

        if (const auto problem = trackorder::problemWith (edit, *folder, before); problem.isNotEmpty())
            return fail (problem);

        beginEdit ("Move Folder");
        trackorder::move (edit, *folder, before);
        return ok();
    }

    return fail ("Folders don't do that (they hold tracks, and have a fader, mute and solo).");
}

te::Plugin* Session::findPlugin (const juce::var& id) const
{
    // The cache keeps removed plugins alive for undo; only plugins still in the song count.
    auto plugin = project->getEdit().getPluginCache().getPluginFor (te::EditItemID::fromVar (id));
    return plugin != nullptr && plugin->state.getParent().isValid() ? plugin.get() : nullptr;
}

bool Session::isLocked (te::AudioTrack& track)
{
    wake (track); // it only rested: what comes next is heard live
    return freeze::isFrozen (track) || (freezing.has_value() && track.itemID == *freezing);
}

te::AudioTrack* Session::frozenTargetOf (const juce::String& type, const juce::var& c)
{
    // Commands that change a track's clips, notes, voice, input stage or effects. Not listed:
    // its fader, pan, sends, mute, solo, name, colour and lanes (unless the lane's parameter is
    // frozen), and reading (copying a clip, a plugin's presets).
    static const juce::StringArray locked {
        "track.setTrim", "track.setInvert", "track.setArm", "track.setLyricLine", "track.setInstrument",
        "vocal.setVoice", "vocal.setSpeaker", "vocal.setLanguage", "vocal.setExpression",
        "clip.addMidi", "clip.setVoice", "clip.setSpeaker", "clip.setCurve", "clip.setLyrics", "clip.setNotes", "clip.setControllers",
        "clip.selectTake", "clip.deleteTake", "clip.keepTake", "clip.move", "clip.trim", "clip.split",
        "clip.setFades", "clip.setGain", "clip.normalize", "clip.reverse", "clip.setFollowTempo", "clip.setStretch", "clip.warp", "clip.quantize", "clip.paste", "clip.cut",
        "clip.delete", "clip.duplicate", "clip.setMuted", "clip.slice", "clip.toNotes", "clip.join", "clip.loop", "clip.unloop",
        "takes.comp", "takes.removeTake", "takes.flatten",
        "plugin.add", "plugin.openEditor", "plugin.setInside", "plugin.remove", "plugin.setKey", "plugin.move",
        "plugin.loadPreset", "plugin.compare", "plugin.setEnabled", "plugin.setParam", "plugin.setParams", "plugin.setShown",
        "plugin.setKit", "plugin.setPad", "plugin.loadPads", "plugin.resetPad", "plugin.setSound", "plugin.loadSound", "plugin.setSynth",
    };

    const auto frozen = [this] (te::AudioTrack* t)
    {
        return t != nullptr && isLocked (*t) ? t : nullptr;
    };
    // A clip's track, or a take folder's (comps are moved, trimmed and deleted by their folder's id).
    const auto trackOfClip = [this] (const juce::var& id) -> te::AudioTrack*
    {
        if (auto* clip = findClip (id))
            return dynamic_cast<te::AudioTrack*> (clip->getTrack());

        te::AudioTrack* owner = nullptr;
        if (id.isString())
            takes::findFolder (project->getEdit(), id.toString(), &owner);
        return owner;
    };

    // Renaming a take folder makes its clips again; a plain clip's name changes nothing heard.
    if (type == "clip.rename" && findClip (c["id"]) == nullptr)
        return frozen (trackOfClip (c["id"]));

    if (type == "automation.setPoints")
    {
        // A lane of a frozen plugin, or of one being frozen.
        auto* param = automation::find (project->getEdit(), c["key"].toString());
        auto* plugin = param != nullptr ? param->getPlugin() : nullptr;
        auto* owner = plugin != nullptr ? dynamic_cast<te::AudioTrack*> (plugin->getOwnerTrack()) : nullptr;
        return owner != nullptr && freeze::pluginsCovered (*owner).contains (plugin) ? frozen (owner) : nullptr;
    }

    if (! locked.contains (type) || (type == "track.setArm" && ! (bool) c["on"]))
        return nullptr;

    // Every track the command names: by its id (a track, clip, plugin or take folder), the track
    // it targets, the clips it lists and where they move to.
    juce::Array<te::AudioTrack*> named;
    const auto& id = c["id"];

    if (type.startsWith ("plugin."))
    {
        // Copying an effect off a frozen track only reads it.
        if (auto* plugin = findPlugin (id); plugin != nullptr && ! (type == "plugin.move" && (bool) c["copy"]))
            named.add (dynamic_cast<te::AudioTrack*> (plugin->getOwnerTrack()));
        named.add (findTrack (c["target"]));
    }
    else if (type.startsWith ("takes."))
    {
        te::AudioTrack* owner = nullptr;
        takes::findFolder (project->getEdit(), id.toString(), &owner);
        named.add (owner);
    }
    else if (type.startsWith ("track."))
    {
        named.add (findTrack (id));
        named.add (findTrack (c["trackId"]));
    }
    else
    {
        named.add (trackOfClip (id));
        named.add (findTrack (c["trackId"]));

        if (auto* ids = c["ids"].getArray())
            for (const auto& clipId : *ids)
                named.add (trackOfClip (clipId));

        if (auto* loops = c["loops"].getArray())
            for (const auto& loop : *loops)
                named.add (trackOfClip (loop["id"]));

        if (auto* moves = c["moves"].getArray())
        {
            for (const auto& move : *moves)
            {
                named.add (trackOfClip (move["id"]));
                named.add (findTrack (move["trackId"]));
            }
        }
    }

    for (auto* track : named)
        if (auto* t = frozen (track))
            return t;

    return nullptr;
}

te::AudioTrack* Session::findClipTrack (const juce::var& id) const
{
    auto* track = id.isVoid() ? nullptr : findTrack (id);
    return track != nullptr && ! sends::isBus (*track) ? track : nullptr;
}

te::AudioTrack* Session::addBus (const juce::String& effect)
{
    auto& edit = project->getEdit();
    const auto number = sends::nextFreeBus (edit);

    if (number < 0)
        return nullptr;

    int buses = 0;
    for (auto* t : te::getAudioTracks (edit))
        buses += sends::isBus (*t) ? 1 : 0;

    const auto colour = project->nextTrackColour();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);

    if (track == nullptr)
        return nullptr;

    track->setColour (colour);
    track->setName ("Bus " + juce::String (buses + 1));
    sends::makeBus (*track, number);

    if (effect.isNotEmpty())
        if (auto plugin = effects::create (edit, effect))
            instruments::appendUserPlugin (*track, plugin);

    return track.get();
}

te::Clip* Session::findClip (const juce::var& id) const
{
    return te::findClipForID (project->getEdit(), te::EditItemID::fromVar (id));
}

juce::Array<te::Clip*> Session::clipsIn (const juce::var& command) const
{
    juce::Array<Clip*> clips;

    if (auto* ids = command["ids"].getArray())
    {
        for (const auto& id : *ids)
            if (auto* clip = findClip (id))
                clips.addIfNotAlreadyThere (clip);
    }
    else if (auto* clip = findClip (command["id"]))
    {
        clips.add (clip);
    }

    return clips;
}

juce::StringArray Session::foldersIn (const juce::var& command) const
{
    juce::StringArray folders;
    auto& edit = project->getEdit();

    const auto add = [&] (const juce::var& id)
    {
        if (takes::findFolder (edit, id.toString()).has_value())
            folders.addIfNotAlreadyThere (id.toString());
    };

    if (auto* ids = command["ids"].getArray())
        for (const auto& id : *ids)
            add (id);
    else
        add (command["id"]);

    return folders;
}

void Session::adoptFolderAudio (takes::Folder& folder)
{
    const auto bundle = project->getBundle();

    for (auto& take : folder.takes)
    {
        if (! take.file.existsAsFile() || take.file.isAChildOf (bundle))
            continue;

        const auto copy = project->getAudioFolder().getNonexistentChildFile (take.file.getFileNameWithoutExtension(), take.file.getFileExtension(), false);

        if (take.file.copyFileTo (copy))
            take.file = copy;
    }
}

juce::Array<te::AudioTrack*> Session::clipTracks() const
{
    juce::Array<te::AudioTrack*> tracks;

    for (auto* t : te::getAudioTracks (project->getEdit()))
        if (! sends::isBus (*t))
            tracks.add (t);

    return tracks;
}

void Session::copyToClipboard (const juce::Array<Clip*>& clips, const juce::StringArray& folders, bool cut)
{
    auto& edit = project->getEdit();
    const auto tracks = clipTracks();

    // Clips and take folders alike: where each lies, and on which track.
    struct Item { double start, end; te::AudioTrack* track; Clip* clip; std::optional<takes::Folder> folder; };
    std::vector<Item> items;

    for (auto* clip : clips)
        items.push_back ({ clip->getPosition().getStart().inSeconds(), clip->getPosition().getEnd().inSeconds(),
                           dynamic_cast<te::AudioTrack*> (clip->getTrack()), clip, std::nullopt });

    for (const auto& id : folders)
    {
        te::AudioTrack* track = nullptr;

        if (auto folder = takes::findFolder (edit, id, &track))
            items.push_back ({ folder->start, folder->end, track, nullptr, folder });
    }

    if (items.empty())
        return;

    auto from = items.front().start, to = items.front().end;
    int top = std::numeric_limits<int>::max();

    for (const auto& item : items)
    {
        from = std::min (from, item.start);
        to = std::max (to, item.end);

        if (const auto index = tracks.indexOf (item.track); index >= 0)
            top = std::min (top, index);
    }

    // The clipboard holds each clip's whole state, so cut clips can still be pasted.
    clipboard.clear();

    for (const auto& item : items)
    {
        const auto index = tracks.indexOf (item.track);
        ClipboardItem entry;

        if (item.clip != nullptr)
            entry.copy = te::ClipCopy::fromClip (*item.clip);
        else
            entry.folder = takes::toState (*item.folder);

        entry.trackId = item.track != nullptr ? juce::var (idOf (*item.track)) : juce::var();
        entry.trackOffset = index >= 0 && top != std::numeric_limits<int>::max() ? index - top : 0;
        entry.offset = (edit.tempoSequence.toBeats (seconds (item.start)) - edit.tempoSequence.toBeats (seconds (from))).inBeats();
        entry.length = item.end - item.start;
        if (item.clip != nullptr)
            entry.size = clipmove::sizeOf (*item.clip);
        clipboard.push_back (std::move (entry));
    }

    std::stable_sort (clipboard.begin(), clipboard.end(), [] (const auto& a, const auto& b)
                      { return a.trackOffset != b.trackOffset ? a.trackOffset < b.trackOffset : a.offset < b.offset; });

    clipboardCutFrom = cut ? std::optional<double> (from) : std::nullopt;

    // Paste without moving the playhead: a copy goes right after the originals, a cut back in place.
    pasteNext = cut ? from : to;
    pasteMarker = edit.getTransport().getPosition().inSeconds();

    if (cut)
    {
        for (auto* clip : clips)
            clip->removeFromParent();

        for (const auto& id : folders)
            takes::remove (edit, id, &undo());
    }
}

void Session::beginEdit (const juce::String& name)
{
    activeGesture.clear();
    openParameterChange = nullptr;
    groupFaders.clear();
    for (auto& m : midiMoves)
        m.change = nullptr; // the undo manager's, and closed now
    newUndoStep (name);
}

void Session::newUndoStep (const juce::String& name)
{
    // The user's own edit while an outside agent's turn is open: the agent's step ends here, so
    // the edit gets its own step (the agent's next call starts a new one).
    if (inTurn && endsAgentTurn())
        endAiTurn();

    if (! inTurn)
        return undo().beginNewTransaction (name);

    if (! turnStepOpen)
    {
        undo().beginNewTransaction (turnName);
        turnStepOpen = true;
    }
}

bool Session::endsAgentTurn() const
{
    // An outside agent's turn (LabelMCP): open, not the chat panel's request, and the change
    // isn't one of the AI's own calls.
    return aiRunner != nullptr && ! inAiCall && ! (agent != nullptr && agent->isBusy());
}

void Session::beginTurn (const juce::String& name)
{
    jassert (! inTurn); // turns don't nest
    turnName = name;
    inTurn = true;
    turnStepOpen = false;
    turnInhibitor = std::make_unique<te::Edit::UndoTransactionInhibitor> (project->getEdit());
}

void Session::endTurn()
{
    inTurn = false;
    turnStepOpen = false;
    turnInhibitor.reset();
    activeGesture.clear();
    openParameterChange = nullptr;
    groupFaders.clear();
    for (auto& m : midiMoves)
        m.change = nullptr; // the undo manager's, and closed now
}

namespace
{
    /** Session as the AI tools' command handler: a command's reply, when it comes at once. One
        that waits for the user (a file dialog) isn't something a tool asks for; if one did, its
        late reply lands in the shared state, never in a finished call. */
    struct SessionCommands final : ai::Commands
    {
        explicit SessionCommands (Session& s) : session (s) {}

        juce::var send (const juce::var& command) override
        {
            auto box = std::make_shared<std::optional<juce::var>>();
            session.handle (command["type"].toString(), command, [box] (juce::var reply) { *box = std::move (reply); });

            if (box->has_value())
                return **box;

            return makeFailure ("That needs the user (a dialog), so the AI can't do it.");
        }

        void sendSlow (const juce::var& command, std::function<void (juce::var)> reply) override
        {
            session.handle (command["type"].toString(), command, std::move (reply));
        }

        static juce::var makeFailure (const juce::String& message)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("ok", false);
            o->setProperty ("error", message);
            return juce::var (o);
        }

        Session& session;
    };
}

juce::String Session::startAiTurn (const juce::var& command)
{
    if (aiRunner != nullptr)
        return "An AI turn is already open.";

    aiCommands = std::make_unique<SessionCommands> (*this);
    aiRunner = std::make_unique<ai::ToolRunner> (*aiCommands);
    // confirmDeletes: the client already asked the user. Otherwise deleting the user's own work
    // is refused as needing their OK, and the client asks (the chat panel, step 3).
    if ((bool) command["confirmDeletes"])
        aiRunner->confirmDelete = [] (const juce::String&) { return true; };

    aiRunner->focus = ai::focusFrom (command["focus"]);

    const auto asked = command["turn"].toString().trim();
    beginTurn ("AI: " + (asked.isNotEmpty() ? asked.substring (0, 60) : juce::String ("changes")));
    lastAiCall = juce::Time::getMillisecondCounter();
    return {};
}

void Session::endAiTurn()
{
    if (aiRunner == nullptr)
        return;

    endTurn();
    aiRunner.reset();
    aiCommands.reset();
}

ai::ProviderSettings Session::aiSettings()
{
    auto& prefs = daw.getSettings();
    auto settings = ai::defaultsFor (prefs.getValue ("aiProtocol", "anthropic"));

    if (const auto url = prefs.getValue ("aiBaseUrl"); url.isNotEmpty())
        settings.baseUrl = url;
    if (prefs.containsKey ("aiModel"))
        settings.model = prefs.getValue ("aiModel");
    if (prefs.containsKey ("aiEffort"))
        settings.effort = prefs.getValue ("aiEffort");
    settings.fallback = prefs.getBoolValue ("aiFallback", true);
    return settings;
}

juce::File Session::mcpHelper()
{
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    const auto name = juce::String (LABEL_PRODUCT_NAME) + "MCP";
   #if JUCE_WINDOWS
    return exe.getSiblingFile (name + ".exe");
   #elif JUCE_MAC
    return exe.getParentDirectory().getParentDirectory().getChildFile ("Helpers").getChildFile (name);
   #else
    return exe.getSiblingFile (name);
   #endif
}

juce::String Session::aiKeyName (const ai::ProviderSettings& settings)
{
    // Per provider and address (host and port), so a key for one never goes to another.
    const auto host = settings.baseUrl.fromFirstOccurrenceOf ("://", false, false).upToFirstOccurrenceOf ("/", false, false);
    return settings.protocol + "@" + host.toLowerCase();
}

juce::var Session::describeAiSettings()
{
    const auto settings = aiSettings();
    const auto describe = [] (const ai::ProviderSettings& p)
    {
        return ok ({ { "protocol", p.protocol }, { "baseUrl", p.baseUrl }, { "model", p.model }, { "effort", p.effort } });
    };

    auto state = describe (settings);
    auto* o = state.getDynamicObject();
    o->removeProperty ("ok");
    o->setProperty ("fallback", settings.fallback);
    o->setProperty ("hasKey", ai::keys::read (aiKeyName (settings)).isNotEmpty());
    o->setProperty ("keysPersistent", ai::keys::persistent());
    o->setProperty ("busy", agent != nullptr && agent->isBusy());
    o->setProperty ("agents", agentPipe != nullptr && agentPipe->isOpen());
    o->setProperty ("agentHelper", mcpHelper().getFullPathName());
    o->setProperty ("defaults", ok ({ { "anthropic", describe (ai::defaultsFor ("anthropic")) },
                                      { "openai", describe (ai::defaultsFor ("openai")) } }));
    return state;
}

void Session::handleAssistant (const juce::String& type, const juce::var& c, Reply reply)
{
    if (type == "ai.settings")
        return reply (ok ({ { "settings", describeAiSettings() } }));

    if (type == "ai.setSettings")
    {
        const auto protocol = c["protocol"].toString();
        const auto url = c["baseUrl"].toString().trim();

        if (protocol != "anthropic" && protocol != "openai")
            return reply (fail ("Choose Anthropic or an OpenAI-compatible provider."));
        if (! (url.startsWith ("https://") || url.startsWith ("http://")))
            return reply (fail ("The address must start with https:// (or http:// for a model on this computer)."));
        if (agent->isBusy())
            return reply (fail ("Wait for the assistant to finish, or stop it, first."));

        auto& prefs = daw.getSettings();
        prefs.setValue ("aiProtocol", protocol);
        prefs.setValue ("aiBaseUrl", url);
        prefs.setValue ("aiModel", c["model"].toString().trim());
        prefs.setValue ("aiEffort", c["effort"].toString().trim());
        prefs.setValue ("aiFallback", ! c.hasProperty ("fallback") || (bool) c["fallback"]);
        prefs.saveIfNeeded();
        return reply (ok ({ { "settings", describeAiSettings() } }));
    }

    if (type == "ai.setKey")
    {
        // The key goes straight to the credential store; it is never sent back to the page.
        const auto name = aiKeyName (aiSettings());
        const auto key = c["key"].toString().trim();

        if (key.isEmpty())
            ai::keys::forget (name);
        else if (const auto problem = ai::keys::store (name, key); problem.isNotEmpty())
            return reply (fail (problem));

        return reply (ok ({ { "settings", describeAiSettings() } }));
    }

    if (type == "ai.ask")
    {
        const auto settings = aiSettings();
        const auto problem = agent->ask (c["text"].toString(), settings, ai::keys::read (aiKeyName (settings)), c["focus"]);
        return reply (problem.isEmpty() ? ok() : fail (problem));
    }

    if (type == "ai.setAgents")
    {
        // Lets the user's own AI agents (LabelMCP) use Label's tools, or stops them.
        const auto on = (bool) c["on"];
        daw.getSettings().setValue ("aiAgents", on);
        daw.getSettings().saveIfNeeded();
        on ? agentPipe->start() : agentPipe->stop();
        return reply (ok ({ { "settings", describeAiSettings() } }));
    }

    if (type == "ai.stop")       { agent->stop(); return reply (ok()); }
    if (type == "ai.confirm")    { agent->confirm ((int) c["id"], (bool) c["yes"]); return reply (ok()); }
    if (type == "ai.newChat")
    {
        if (agent->isBusy())
            return reply (fail ("Stop the assistant first."));
        agent->newChat();
        saveChat(); // an empty chat removes the song's file
        return reply (ok());
    }

    if (type == "ai.chat")
        return reply (ok ({ { "entries", agent->transcript() } }));

    reply (fail ("Unknown command: " + type));
}

void Session::saveChat()
{
    if (project != nullptr && agent != nullptr
        && ! ai::chat::write (chatFileOf (project->getBundle()), project->getBundle(), agent->chat()))
        logLine ("Couldn't save the assistant's chat for " + project->getBundle().getFullPathName());
}

void Session::chatFollowsSaveAs (const juce::File& before, bool wasUntitled)
{
    // The copy has the chat so far; an untitled song's is moved (its folder is gone).
    saveChat();
    if (wasUntitled && before != project->getBundle())
        chatFileOf (before).deleteFile();
}

void Session::runTools (const juce::var& command, Reply reply)
{
    // ai.run { calls: [{ name, args }], turn: "what the user asked", confirmDeletes }: the calls as
    // one AI turn (one undo step). A turn whose calls depend on each other's results is
    // ai.beginTurn, ai.call (one at a time), ai.endTurn: what the chat panel's agent and LabelMCP do.
    auto* calls = command["calls"].getArray();

    if (calls == nullptr)
        return reply (fail ("\"calls\" must be a list of tool calls."));

    if (const auto problem = startAiTurn (command); problem.isNotEmpty())
        return reply (fail (problem));

    juce::Array<juce::var> results;
    {
        const juce::ScopedValueSetter<bool> calling (inAiCall, true);
        for (const auto& c : *calls)
            results.add (aiRunner->run (c["name"].toString(), c["args"]));
    }

    endAiTurn();
    reply (ok ({ { "results", results } }));
}

struct Session::ParameterChange final : juce::UndoableAction
{
    ParameterChange (te::Edit& e, te::AutomatableParameter& p, float from, float to)
        : edit (e), param (&p), pluginId (p.getOwnerID()), paramId (p.paramID), before (from), after (to)
    {
        if (p.getPlugin() == nullptr)
            held = &p; // not a plugin's (nothing to look up by): keep it alive instead
    }

    bool perform() override   { apply (after); return true; }
    bool undo() override      { apply (before); return true; }
    int getSizeInUnits() override { return 1; }

    /** The parameter is looked up each time: undoing and redoing the step that added its plugin
        (an effect, or a track's input stage) brings back a new object for the same plugin, and
        the old one may be gone. */
    void apply (float value)
    {
        if (held != nullptr)
            return held->setParameter (value, juce::sendNotificationSync);

        te::Plugin::Ptr plugin = edit.getMasterVolumePlugin();
        if (plugin == nullptr || plugin->itemID != pluginId)
            plugin = edit.getPluginCache().getPluginFor (pluginId);

        if (plugin == nullptr || (plugin.get() != edit.getMasterVolumePlugin().get() && ! plugin->state.getParent().isValid()))
            return;

        if (auto p = plugin->getAutomatableParameterByID (paramId))
            p->setParameter (value, juce::sendNotificationSync);
    }

    te::Edit& edit;
    te::AutomatableParameter* param; // identity only, while its gesture is open (never read through)
    te::EditItemID pluginId;
    juce::String paramId;
    te::AutomatableParameter::Ptr held;
    float before, after;
};

struct Session::SettingsChange final : juce::UndoableAction
{
    SettingsChange (te::Edit& e, te::Plugin& p, juce::ValueTree from, juce::ValueTree to,
                    std::map<te::EditItemID, Compare>& map, std::optional<Compare> compareFrom, std::optional<Compare> compareTo)
        : edit (e), pluginId (p.itemID), before (std::move (from)), after (std::move (to)),
          compares (map), compareBefore (std::move (compareFrom)), compareAfter (std::move (compareTo)) {}

    bool perform() override   { apply (after, compareAfter); return true; }
    bool undo() override      { apply (before, compareBefore); return true; }
    int getSizeInUnits() override { return 1; }

    /** Looked up each time, as ParameterChange does: undo can bring back a new object for it.
        An A/B switch puts its side back too, so the label and the other side match what plays. */
    void apply (const juce::ValueTree& settings, const std::optional<Compare>& compare)
    {
        if (compareAfter.has_value())
        {
            if (compare.has_value())
                compares[pluginId] = *compare;
            else
                compares.erase (pluginId);
        }

        if (auto plugin = edit.getPluginCache().getPluginFor (pluginId); plugin != nullptr && plugin->state.getParent().isValid())
            presets::apply (*plugin, settings);
    }

    te::Edit& edit;
    te::EditItemID pluginId;
    juce::ValueTree before, after;
    std::map<te::EditItemID, Compare>& compares; // Session's: it outlives every song's undo history
    std::optional<Compare> compareBefore, compareAfter;
};

juce::var Session::describePlugin (te::Plugin& plugin)
{
    auto d = effects::describe (plugin);

    if (auto* sampler = dynamic_cast<Sampler*> (&plugin))
        if (const auto file = sampler::fileOf (sampler->sound(), project->getBundle()); file.existsAsFile())
        {
            bool ready = false;
            const auto key = peaks.request (file, project->getCacheFolder(), ready);
            d["sound"].getDynamicObject()->setProperty ("peaks", object ({ { "key", key }, { "ready", ready } }));
        }

    if (auto* drums = dynamic_cast<DrumSampler*> (&plugin))
    {
        const auto pads = drums->pads();
        for (size_t i = 0; i < pads.size(); ++i)
            if (const auto file = drums::fileOf (pads[i], project->getBundle()); file.existsAsFile())
            {
                bool ready = false;
                const auto key = peaks.request (file, project->getCacheFolder(), ready);
                d["pads"][(int) i].getDynamicObject()->setProperty ("peaks", object ({ { "key", key }, { "ready", ready } }));
            }
    }

    // Which side of an A/B compare plays, once one was started.
    if (const auto found = compares.find (plugin.itemID); found != compares.end())
        d.getDynamicObject()->setProperty ("compare", found->second.onB ? "B" : "A");

    // A third-party plugin with lanes (mixing step 7): the parameters a lane can be offered for
    // without listing hundreds: those with automation or an open lane, and the one last moved in
    // its window. No value text: each would be a round trip to its helper.
    if (dynamic_cast<te::ExternalPlugin*> (&plugin) != nullptr && automation::hasLanes (plugin))
    {
        juce::Array<juce::var> lanes;
        auto* isolated = automation::isolatedOf (plugin);
        const auto touched = isolated != nullptr && isolated->lastTouchedParameter() >= 0 ? juce::String (isolated->lastTouchedParameter()) : juce::String();
        juce::StringArray shown;
        if (auto* track = plugin.getOwnerTrack())
            shown = automation::shownLanes (*track);

        for (auto* p : plugin.getAutomatableParameters())
        {
            const auto isTouched = p->paramID == touched;

            if (! automation::isAutomated (*p) && ! isTouched && ! shown.contains (automation::keyOf (*p)))
                continue;

            const auto range = p->getValueRange();
            lanes.add (object ({ { "id", p->paramID },
                                 { "name", p->getParameterName() },
                                 { "value", p->getCurrentValue() },
                                 { "min", range.getStart() },
                                 { "max", range.getEnd() },
                                 { "text", juce::String() },
                                 { "touched", isTouched } }));
        }

        d.getDynamicObject()->setProperty ("laneParams", lanes);
    }

    return d;
}

namespace
{
    /** How long a third-party plugin may take over its parameters' texts, each a round trip to its
        helper: one that hangs must not hold Label up. */
    constexpr juce::uint32 slowPluginMs = 2000;

    /** What a control reads at a value, with its unit (some plugins keep that apart). */
    juce::String shownAt (te::AutomatableParameter& param, float value)
    {
        const auto shown = param.valueToString (value).trim(), unit = param.getLabel().trim();
        return unit.isEmpty() || shown.endsWithIgnoreCase (unit) ? shown : shown + " " + unit;
    }

    /** How many values a third-party plugin's control has; 0 for a smooth one, or a built-in effect's. */
    int stepsOf (te::Plugin& plugin, te::AutomatableParameter& param)
    {
        auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin);
        auto* instance = external != nullptr ? external->getAudioPluginInstance() : nullptr;
        if (instance == nullptr)
            return 0;

        const auto index = param.paramID.getIntValue();
        const auto& all = instance->getParameters();
        if (param.paramID != juce::String (index) || ! juce::isPositiveAndBelow (index, all.size()))
            return 0;
        return all[index]->isBoolean() ? 2 : all[index]->isDiscrete() ? all[index]->getNumSteps() : 0;
    }
}

juce::var Session::parametersOf (te::Plugin& plugin, const juce::var& c)
{
    if (auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin); external != nullptr && external->getAudioPluginInstance() == nullptr)
        return fail ("That plugin isn't on this computer.");

    juce::StringArray words;
    words.addTokens (c["find"].toString().toLowerCase(), " ", {});
    words.removeEmptyStrings();
    const auto first = juce::jmax (0, (int) number (c["first"], 0.0));
    const auto most = juce::jlimit (1, 200, (int) number (c["most"], 40.0));

    juce::Array<juce::var> params;
    int matching = 0;
    const auto started = juce::Time::getMillisecondCounter();

    for (auto* p : plugin.getAutomatableParameters())
    {
        const auto name = p->getParameterName().toLowerCase();
        if (std::any_of (words.begin(), words.end(), [&] (const juce::String& w) { return ! name.contains (w); }))
            continue;

        const auto place = matching++;
        if (place < first || params.size() >= most)
            continue; // still counted

        const auto range = p->getValueRange();
        const auto value = p->getCurrentValue();
        const auto late = juce::Time::getMillisecondCounter() - started > slowPluginMs;
        params.add (object ({ { "id", p->paramID },
                              { "name", p->getParameterName() },
                              { "value", value },
                              { "min", range.getStart() },
                              { "max", range.getEnd() },
                              { "text", late ? juce::String() : shownAt (*p, value) },
                              { "automated", automation::isAutomated (*p) } }));
    }

    return ok ({ { "params", params }, { "matching", matching } });
}

void Session::changeSettings (te::Plugin& plugin, const juce::ValueTree& settings, const juce::String& undoName,
                              std::optional<Compare> compareAfter)
{
    auto& um = project->getEdit().getUndoManager();
    std::optional<Compare> compareBefore;

    if (const auto found = compares.find (plugin.itemID); found != compares.end())
        compareBefore = found->second;

    um.beginNewTransaction (undoName);
    um.perform (new SettingsChange (project->getEdit(), plugin, presets::settingsOf (plugin), settings,
                                    compares, compareBefore, compareAfter),
                undoName);
    um.beginNewTransaction();
    triggerAsyncUpdate();
}

void Session::endAutomationGesture()
{
    if (auto param = std::exchange (writingParameter, nullptr))
        param->parameterChangeGestureEnd();
}

void Session::setParameter (te::AutomatableParameter& param, float value, const juce::String& control,
                            const juce::String& gesture, const juce::String& undoName)
{
    const auto range = param.getValueRange();
    value = juce::jlimit (range.getStart(), range.getEnd(), value);
    wakeFor (param);

    // Playing, on a track that writes automation: the move goes into the curve (Tracktion
    // records it; undo takes back the written stretch), not into an undoable value change.
    auto* track = dynamic_cast<te::AudioTrack*> (param.getTrack());

    if (track != nullptr && project->getEdit().getTransport().isPlaying()
        && automation::modeOf (*track) != te::AutomationMode::read
        && automation::parametersOf (*track).contains (&param))
    {
        if (! beginGesture (control, gesture, "Write Automation"))
        {
            endAutomationGesture();
            passKeeper->watch();

            // A held control (touch keeps writing until it is let go); a single change without
            // a gesture is written too, and Tracktion lets go of it after a moment.
            if (gesture == "start")
            {
                param.parameterChangeGestureBegin();
                writingParameter = &param;
            }
        }

        param.setParameter (value, juce::sendNotificationSync);

        if (gesture == "end" && writingParameter.get() == &param)
            endAutomationGesture();

        triggerAsyncUpdate();
        return;
    }

    if (beginGesture (control, gesture, undoName) && openParameterChange != nullptr && openParameterChange->param == &param)
    {
        // Continuing a drag: move the open change's end point instead of adding steps.
        openParameterChange->after = value;
        param.setParameter (value, juce::sendNotificationSync);
        triggerAsyncUpdate();
        return;
    }

    auto* change = new ParameterChange (project->getEdit(), param, param.getCurrentValue(), value);
    undo().perform (change);
    openParameterChange = change;
    triggerAsyncUpdate(); // parameter changes don't touch the edit's tree synchronously
}

void Session::useControllers()
{
    for (const auto& moved : midiCapture.takeControllers())
    {
        auto& edit = project->getEdit();

        if (learningKey.isNotEmpty())
        {
            if (! midicontrol::isUsable (moved.channel, moved.number))
                continue;

            // This move only says which one it is.
            const auto key = std::exchange (learningKey, {});
            if (automation::find (edit, key) != nullptr)
            {
                beginEdit ("Learn MIDI Control");
                midicontrol::link (edit, key, std::make_pair (moved.channel, moved.number), &undo());
            }
            triggerAsyncUpdate();
            continue;
        }

        for (const auto& link : midicontrol::linksOf (edit))
            if (link.channel == moved.channel && link.controller == moved.number)
                if (auto* param = automation::find (edit, link.key))
                    moveByMidi (*param, midicontrol::valueFor (*param, moved.value));
    }
}

void Session::moveByMidi (te::AutomatableParameter& param, float value)
{
    auto* track = dynamic_cast<te::AudioTrack*> (param.getTrack());

    // A frozen track's effects are in the file it plays.
    if (auto* plugin = param.getPlugin(); track != nullptr && plugin != nullptr)
        if (freeze::pluginsCovered (*track).contains (plugin) && isLocked (*track))
            return;

    auto move = std::find_if (midiMoves.begin(), midiMoves.end(), [&] (const MidiMove& m) { return m.param.get() == &param; });
    const juce::String gesture (midiMoves.empty() ? "start" : "update");
    controllersRest.startTimer (500);

    // As setParameter: into the curve on a track that writes automation, else an undoable change.
    if ((move != midiMoves.end() && move->writing)
        || (move == midiMoves.end() && track != nullptr && project->getEdit().getTransport().isPlaying()
            && automation::modeOf (*track) != te::AutomationMode::read && automation::parametersOf (*track).contains (&param)))
    {
        if (move == midiMoves.end())
        {
            beginGesture ("midi", gesture, "Write Automation");
            endAutomationGesture();
            passKeeper->watch();
            param.parameterChangeGestureBegin();
            midiMoves.push_back ({ &param, nullptr, true });
        }

        param.setParameter (value, juce::sendNotificationSync);
        triggerAsyncUpdate();
        return;
    }

    beginGesture ("midi", gesture, "MIDI Control"); // forgets the changes if something else came between

    if (move == midiMoves.end())
        move = midiMoves.insert (midiMoves.end(), { &param, nullptr, false });

    if (move->change != nullptr)
    {
        move->change->after = value;
        param.setParameter (value, juce::sendNotificationSync);
    }
    else
    {
        move->change = new ParameterChange (project->getEdit(), param, param.getCurrentValue(), value);
        undo().perform (move->change);
    }

    triggerAsyncUpdate();
}

void Session::endMidiMoves()
{
    controllersRest.stopTimer();
    for (auto& move : std::exchange (midiMoves, {}))
        if (move.writing)
            move.param->parameterChangeGestureEnd();
}

te::AutomatableParameter* Session::faderFor (const juce::var& id) const
{
    if (auto* folder = findFolder (id))
        return folders::faderOf (*folder);

    if (auto* track = findTrack (id))
        if (auto* vp = track->getVolumePlugin())
            return vp->volParam.get();

    return nullptr;
}

juce::var Session::setParameters (te::Plugin& plugin, const juce::var& c, const juce::String& undoName)
{
    auto* values = c["values"].getArray();
    const auto gesture = c["gesture"].toString();
    std::vector<std::pair<te::AutomatableParameter::Ptr, float>> wanted;

    for (const auto& v : values != nullptr ? *values : juce::Array<juce::var>())
    {
        auto param = plugin.getAutomatableParameterByID (v["param"].toString());

        if (param == nullptr)
            return fail ("Unknown parameter: " + v["param"].toString());

        const auto range = param->getValueRange();
        wanted.push_back ({ param, juce::jlimit (range.getStart(), range.getEnd(), (float) number (v["value"], 0.0)) });
    }

    if (wanted.empty())
        return ok();

    // Playing, on a track that writes automation: each goes into its own curve (Tracktion records
    // one held control at a time, so these are written as single changes).
    auto* track = dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack());
    if (track != nullptr && project->getEdit().getTransport().isPlaying() && automation::modeOf (*track) != te::AutomationMode::read)
    {
        for (auto& [param, value] : wanted)
            setParameter (*param, value, plugin.itemID.toString() + "/" + param->paramID, {}, undoName);
        return ok();
    }

    // A change for each in one undo step; a drag's updates move their end points.
    beginGesture (plugin.itemID.toString() + "/several", gesture, undoName);

    for (auto& [param, value] : wanted)
    {
        const auto* p = param.get();
        auto open = std::find_if (groupFaders.begin(), groupFaders.end(), [p] (const GroupFader& f) { return f.param.get() == p; });

        if (open == groupFaders.end())
        {
            auto* change = new ParameterChange (project->getEdit(), *param, param->getCurrentValue(), value);
            undo().perform (change);
            groupFaders.push_back ({ param, 0.0f, change });
            continue;
        }

        open->change->after = value;
        param->setParameter (value, juce::sendNotificationSync);
    }

    triggerAsyncUpdate();
    return ok();
}

juce::var Session::moveFaders (const juce::var& c)
{
    auto* ids = c["ids"].getArray();
    auto* dragged = faderFor (c["id"]);

    if (ids == nullptr || dragged == nullptr)
        return fail ("That track no longer exists.");

    const auto gesture = c["gesture"].toString();
    const auto to = te::decibelsToVolumeFaderPosition ((float) juce::jlimit (-100.0, 12.0, number (c["db"], 0.0)));
    auto& edit = project->getEdit();

    // While playing, a track that writes automation records the move into its curve: then only
    // the dragged fader moves (as one fader's drag; Tracktion records one control at a time).
    if (edit.getTransport().isPlaying())
    {
        for (const auto& id : *ids)
        {
            auto* track = findTrack (id);
            if (track != nullptr && automation::modeOf (*track) != te::AutomationMode::read)
            {
                setParameter (*dragged, to, c["id"].toString() + "/volume", gesture, "Volume");
                return ok();
            }
        }
    }

    const auto continues = beginGesture ("faders:" + c["id"].toString(), gesture, "Move Faders");

    if (! continues || groupFaders.empty())
    {
        groupFaders.clear();

        auto add = [&] (te::AutomatableParameter* p)
        {
            if (p == nullptr || std::any_of (groupFaders.begin(), groupFaders.end(), [p] (const GroupFader& f) { return f.param.get() == p; }))
                return;

            // A change per fader in this one undo step; each drag update moves their end points.
            auto* change = new ParameterChange (edit, *p, p->getCurrentValue(), p->getCurrentValue());
            undo().perform (change);
            groupFaders.push_back ({ p, p->getCurrentValue(), change });
        };

        add (dragged);
        for (const auto& id : *ids)
            add (faderFor (id));
    }

    // The others move by as many dB as the dragged one (so they keep their levels relative to
    // each other, as a VCA moves its tracks), stopping at +12 dB and at the bottom. A fader at the
    // bottom stays there; one dragged up from the bottom counts from -60 dB (where the mixer's
    // faders show -inf), so the others don't jump.
    const auto db = [] (float position) { return te::volumeFaderPositionToDB (position); };
    const auto delta = db (to) - juce::jmax (-60.0f, db (groupFaders.front().start));

    for (auto& f : groupFaders)
    {
        auto value = to;

        if (f.param.get() != dragged)
        {
            const auto moved = db (f.start) <= -96.0f ? -100.0f : db (f.start) + delta;
            value = moved <= -96.0f ? 0.0f : te::decibelsToVolumeFaderPosition (juce::jmin (12.0f, moved));
        }

        f.change->after = value;
        f.param->setParameter (value, juce::sendNotificationSync);
    }

    triggerAsyncUpdate();
    return ok();
}

bool Session::beginGesture (const juce::String& control, const juce::String& gesture, const juce::String& name)
{
    // Only an "update" (or "end") of the control whose gesture is open joins it. Anything else
    // starts a new undo step, so a stray update can never fold into an unrelated action.
    // The gesture stays open after "end" until another action: browsers send one last
    // change event after the pointer is released, and it belongs to the same drag.
    const auto continues = (gesture == "update" || gesture == "end") && control == activeGesture;

    if (! continues)
    {
        newUndoStep (name);
        activeGesture = control;
        openParameterChange = nullptr;
        groupFaders.clear();
        for (auto& m : midiMoves)
            m.change = nullptr;
    }

    return continues;
}

void Session::handle (const juce::String& type, const juce::var& c, Reply reply)
{
    auto& edit = project->getEdit();
    auto& transport = edit.getTransport();

    // ---- Project -----------------------------------------------------------
    if (type == "project.state")      return reply (ok ({ { "state", snapshot() } }));

    // The window missed a send (or has none yet): the whole song goes to it again as a numbered
    // "project.state" event, which the patches after it follow (sendState). Not in the reply: a
    // reply's snapshot could hold changes the next patch wouldn't carry.
    if (type == "project.resend")
    {
        forgetSentState();
        sendState (snapshot (dirtyForRefresh()));
        return reply (ok());
    }
    if (type == "project.recent")     return reply (ok ({ { "songs", recentsongs::list (daw.getSettings()) } }));
    if (type == "project.recover")    return reply (recover ((bool) c["restore"]));

    if (type == "project.recordings")
        return reply (ok ({ { "count", unusedaudio::countRecordings (project->getBundle(), project->toJson()) + (int) recordingTakes.size() } }));

    // Audio nothing in the song plays any more (daw/UnusedAudio): what there is, and to the bin with it.
    if (type == "project.unusedAudio" || type == "project.removeUnusedAudio")
    {
        if (importThread.getNumJobs() > 0) // a copy no clip plays yet looks unused
            return reply (fail (whyNotSaveAs()));
        if (project->isUntitled())
            return reply (fail ("Save the song first."));
        if (edit.getTransport().isRecording())
            return reply (fail ("Stop recording first."));
        if (bouncing || isExporting() || dawProjectThread.getNumJobs() > 0)
            return reply (fail ("Another file is still being written. Try again once it's done."));

        return findUnusedAudio (type == "project.removeUnusedAudio", (bool) c["versions"], reply);
    }

    if (type == "project.versions")
    {
        juce::Array<juce::var> versions;
        if (! project->isUntitled())
            for (const auto& v : songversions::list (project->getBundle()))
                versions.add (object ({ { "id", v.id }, { "savedAt", v.savedAt.toISO8601 (true) } }));
        return reply (ok ({ { "versions", versions } }));
    }

    // Saving, or packing the song into a ZIP, mustn't meet a kept sound half written.
    if (type.startsWith ("project.save") || type == "project.exportZip")
        stopKeepingSounds();

    // Hearing an earlier version, or ("now") the song as it is, without opening it (daw/VersionSound).
    if (type == "project.hearVersion")
        return hearVersion (c["id"].toString(), number (c["from"], 0.0), std::move (reply));

    if (type == "project.stopVersions")
    {
        forgetVersionSounds();
        return reply (ok());
    }

    if (type == "project.new" || type == "project.open" || type == "project.openVersion")
        forgetVersionSounds();

    if (type == "project.new" || type == "project.open" || type == "project.openVersion")
    {
        // A bounce renders this song in the background, and its new track goes into it.
        if (bouncing)
            return reply (fail ("A bounce is still running: wait for it to finish."));
        if (isExporting())
            return reply (fail ("The song is still being exported: wait for it to finish, or cancel it."));

        if (wouldLoseWork() && ! (bool) c["discardChanges"])
            return reply (fail ("The current song has unsaved changes.", "unsaved"));

        // An earlier version of this song (daw/SongVersions), as unsaved work: the saved song stays
        // as it is until the user saves.
        if (type == "project.openVersion")
        {
            juce::var json;
            if (const auto result = songversions::read (project->getBundle(), c["id"].toString(), json); result.failed())
                return reply (fail (result.getErrorMessage()));

            juce::String error;
            juce::StringArray warnings;
            auto opened = Project::open (daw.getEngine(), project->getBundle(), error, warnings, &json);
            if (opened == nullptr)
                return reply (fail (error));

            clearRecovery();
            openProject (std::move (opened));
            return reply (ok ({ { "warnings", juce::var (warnings) } }));
        }

        if (type == "project.new" && c["template"].isString())
            return reply (newFromTemplate (c["template"].toString()));

        if (type == "project.new")
        {
            clearRecovery();
            return reply (openProject (Project::createUntitled (daw.getEngine())));
        }

        if (c["path"].isString() && juce::File::isAbsolutePath (c["path"].toString()))
        {
            const juce::File path (c["path"].toString());
            return songpackage::isPackage (path) ? openZip (path, (bool) c["discardChanges"], reply) : reply (openSong (path));
        }
        if ((bool) c["zip"])
            return chooseZipToOpen ((bool) c["discardChanges"], reply);

        return chooseAndOpen (std::move (reply));
    }

    // A frozen track's sound is locked until it is unfrozen (mixing step 8, daw/Freeze).
    // Tempo, time-signature and section edits move every track's clips in time: a frozen track's
    // file wouldn't follow.
    if (type.startsWith ("tempo.") || type.startsWith ("timeSignature.") || type.startsWith ("section."))
    {
        juce::StringArray frozenNames;
        for (auto* t : te::getAudioTracks (edit))
            if (isLocked (*t))
                frozenNames.add (t->getName());

        if (! frozenNames.isEmpty())
            return reply (fail ("Unfreeze " + frozenNames.joinIntoString (", ") + " first: this moves "
                                + (frozenNames.size() == 1 ? "its" : "their") + " clips, and a frozen sound can't follow."));
    }

    // While a freeze renders, undo could change the sound it is rendering, and Save As would move
    // the song away from the file it is writing.
    if (freezing.has_value() && (type == "edit.undo" || type == "edit.redo" || type == "project.saveAs" || type == "project.saveVersion"))
        return reply (fail ("Wait for the freeze to finish."));

    if (auto* locked = frozenTargetOf (type, c))
        return reply (fail (freeze::isFrozen (*locked) ? freeze::lockedMessage (*locked)
                                                        : locked->getName() + " is being frozen: wait for it to finish."));

    // ---- Keyboard shortcuts (arranging step 7c) -------------------------------
    // The UI owns the commands and their default keys (ui/src/keys/keymap.ts); Label's settings
    // keep only the user's changes, { commandId: ["Ctrl+K", ...] }, with the app, not the song.
    if (type == "keys.get")
    {
        auto bindings = juce::JSON::parse (daw.getSettings().getValue ("keyBindings", "{}"));
        return reply (ok ({ { "bindings", bindings.isObject() ? bindings : juce::var (new juce::DynamicObject()) },
                            { "messages", daw.getSettings().getBoolValue ("keyMessages", true) } }));
    }

    if (type == "keys.set")
    {
        // `bindings`, `messages` (whether a short message says what a key did), or both.
        if (! c["bindings"].isObject() && ! c["messages"].isBool())
            return reply (fail ("Shortcuts are { command: [keys] }."));

        if (c["bindings"].isObject())
            daw.getSettings().setValue ("keyBindings", juce::JSON::toString (c["bindings"], true));

        if (c["messages"].isBool())
            daw.getSettings().setValue ("keyMessages", (bool) c["messages"]);

        daw.getSettings().saveIfNeeded();
        return reply (ok());
    }

    // ---- The interface's language (ui/src/i18n) --------------------------------
    // The UI has the languages and their texts. Label keeps the choice, and Bridge::addTo gives it
    // to the page as it loads, so the first thing drawn is in it.
    if (type == "ui.setLanguage")
    {
        if (! uilanguage::set (daw.getSettings(), c["language"].toString()))
            return reply (fail ("A language is a code such as \"en\" or \"ja\"."));

        return reply (ok());
    }

    // ---- How large the window's contents are (daw/UiSize.h) ----------------------
    if (type == "ui.setSize" || type == "ui.getSize")
    {
        if (type == "ui.setSize")
        {
            const auto percent = (int) c["percent"];

            if (percent < uisize::smallest || percent > uisize::largest)
                return reply (fail ("The size is from 75 to 200 percent."));

            uisize::set (daw.getSettings(), percent);
            uiSize = percent;
        }

        const auto shown = onUiSize != nullptr ? onUiSize() : uiSize;
        return reply (object ({ { "ok", true }, { "percent", uiSize }, { "shown", shown } }));
    }

    // ---- The browser panel (daw/Browser, daw/FilePreview) ----------------------
    // What the panel remembers (open, tab, folder) is the UI's: kept here as it sends it.
    if (type == "ui.getPanels")
        return reply (ok ({ { "sizes", forgetsPanels() ? juce::var() : juce::JSON::parse (daw.getSettings().getValue ("panelSizes")) } }));

    if (type == "ui.setPanels")
    {
        if (! c["sizes"].isObject())
            return reply (fail ("The panels' sizes are an object."));

        if (! forgetsPanels())
        {
            daw.getSettings().setValue ("panelSizes", juce::JSON::toString (c["sizes"], true));
            daw.getSettings().saveIfNeeded();
        }
        return reply (ok());
    }

    if (type == "ui.getTrackHeight")
        return reply (ok ({ { "size", forgetsPanels() ? juce::String() : daw.getSettings().getValue ("trackHeight") } }));

    if (type == "ui.setTrackHeight")
    {
        if (! forgetsPanels())
        {
            daw.getSettings().setValue ("trackHeight", c["size"].toString());
            daw.getSettings().saveIfNeeded();
        }
        return reply (ok());
    }

    if (type == "browser.get")
    {
        // The e2e tests set LABEL_FORGET_PANELS: they start with the panel closed, and leave how
        // the user has it alone.
        const auto state = forgetsPanels() ? juce::var() : juce::JSON::parse (daw.getSettings().getValue ("browserState", "{}"));
        return replyPlaces ([reply, state] (juce::var result)
        {
            result.getDynamicObject()->setProperty ("state", state.isObject() ? state : juce::var (new juce::DynamicObject()));
            reply (result);
        });
    }

    if (type == "browser.setState")
    {
        if (! c["state"].isObject())
            return reply (fail ("The browser's state is an object."));

        if (forgetsPanels())
            return reply (ok());

        daw.getSettings().setValue ("browserState", juce::JSON::toString (c["state"], true));
        daw.getSettings().saveIfNeeded();
        return reply (ok());
    }

    if (type == "browser.list")
        return listFolder (c["path"].toString(), std::move (reply));

    if (type == "browser.lengths")
    {
        juce::StringArray paths;
        if (const auto* asked = c["paths"].getArray())
            for (const auto& p : *asked)
                if (juce::File::isAbsolutePath (p.toString()) && paths.size() < 200)
                    paths.add (p.toString());
        return readLengths (paths, std::move (reply));
    }

    if (type == "browser.addFolder")
    {
        if (const auto path = c["path"].toString(); path.isNotEmpty())
        {
            if (! juce::File::isAbsolutePath (path))
                return reply (fail ("There's no folder at " + path + "."));

            auto added = addedFolders();
            added.addIfNotAlreadyThere (juce::File (path).getFullPathName());
            setAddedFolders (added);
            return replyPlaces (std::move (reply), juce::File (path).getFullPathName());
        }

        chooser = std::make_unique<juce::FileChooser> ("Add a folder to the browser", juce::File::getSpecialLocation (juce::File::userMusicDirectory));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this, reply] (const juce::FileChooser& fc)
        {
            const auto folder = fc.getResult();

            if (folder == juce::File())
                return reply (ok ({ { "cancelled", true } }));

            auto added = addedFolders();
            added.addIfNotAlreadyThere (folder.getFullPathName());
            setAddedFolders (added);
            replyPlaces (reply, folder.getFullPathName());
        });
        return;
    }

    // Only takes it off the browser's list; the folder and its files stay.
    if (type == "browser.removeFolder")
    {
        auto added = addedFolders();
        added.removeString (c["path"].toString());
        setAddedFolders (added);
        return replyPlaces (std::move (reply));
    }

    if (type == "browser.preview")
    {
        const auto path = c["path"].toString();

        if (! juce::File::isAbsolutePath (path))
            return reply (fail ("There's no file to play."));

        if (project != nullptr && project->getEdit().getTransport().isRecording())
            return reply (fail ("Previews are off while recording."));

        // Another preview or a stop before this one starts: it never does, and its reply is lost
        // (the panel only waits for the latest).
        previewPath = path;
        return preview.play (juce::File (path), [reply] (juce::Result result, double length)
        {
            reply (result.wasOk() ? ok ({ { "seconds", length } }) : fail (result.getErrorMessage()));
        });
    }

    if (type == "browser.stopPreview")
    {
        versionSound.stop(); // one still being rendered won't play either
        preview.stop();
        return reply (ok());
    }

    // ---- Templates (arranging step 7b, daw/Templates) --------------------------
    if (type == "template.list")
    {
        juce::Array<juce::var> list;
        for (const auto& t : templates::builtIns())
            list.add (object ({ { "id", t.id }, { "name", t.name }, { "description", t.description }, { "builtIn", true } }));
        for (const auto& bundle : templates::userTemplates())
            list.add (object ({ { "id", "user:" + bundle.getFileNameWithoutExtension() }, { "name", bundle.getFileNameWithoutExtension() },
                                { "description", juce::String() }, { "builtIn", false } }));
        return reply (ok ({ { "templates", list } }));
    }

    if (type == "template.save")
    {
        const auto name = templates::cleanName (c["name"].toString());
        if (name.isEmpty())
            return reply (fail ("Give the template a name."));

        const auto bundle = templates::bundleFor ("user:" + name);
        if (bundle.exists() && ! (bool) c["overwrite"])
            return reply (fail ("A template named " + name + " already exists.", "exists"));

        // Written aside and swapped in: a failed save keeps the template it was replacing.
        templates::folder().createDirectory();
        if (auto result = templates::replaceBundle (bundle, [this] (const juce::File& f) { return project->saveAsTemplate (f); }); result.failed())
            return reply (fail (result.getErrorMessage()));

        return reply (ok ({ { "id", "user:" + name } }));
    }

    if (type == "template.delete")
    {
        const auto bundle = templates::bundleFor (c["id"].toString());
        if (! bundle.isDirectory())
            return reply (fail ("That template no longer exists."));
        if (! bundle.deleteRecursively())
            return reply (fail ("Couldn't delete the template."));
        return reply (ok());
    }

    // While a stem render or a bounce has tracks muted or faders bypassed for a while, a save would
    // keep them so.
    if ((type == "project.save" || type == "project.saveAs" || type == "project.saveVersion") && exporter.isRenderingStems())
        return reply (fail ("Wait for the export or bounce to finish, then save."));

    if (type == "project.save")
    {
        // Before the song goes: what is being recorded is part of it, whatever the window knows of it.
        if ((bool) c["endRecording"])
            landRecording();

        if (project->isUntitled())
            return chooseAndSaveAs (std::move (reply));

        if (auto result = project->save(); result.failed())
            return reply (fail (result.getErrorMessage()));

        clearRecovery();
        lastRecoveryText.clear();
        triggerAsyncUpdate();
        return reply (ok());
    }

    // A new version: the song as it is now under the next number, which stays open. The one before is
    // left as it was last saved. An untitled song has no version yet, so it gets a name first.
    if (type == "project.saveAs" || type == "project.saveVersion")
    {
        const auto version = type == "project.saveVersion";
        if (version ? project->isUntitled() : ! c["path"].isString() || ! juce::File::isAbsolutePath (c["path"].toString()))
            return chooseAndSaveAs (std::move (reply));

        if (const auto why = whyNotSaveAs(); why.isNotEmpty())
            return reply (fail (why));

        const auto before = project->getBundle();
        const auto wasUntitled = project->isUntitled();
        if (auto result = project->saveAs (version ? Project::nextVersionOf (before) : juce::File (c["path"].toString()), ! clipboard.empty()); result.failed())
            return reply (fail (result.getErrorMessage()));

        if (wasUntitled)
            deleteUntitled (before);
        chatFollowsSaveAs (before, wasUntitled);
        rememberFolder (project->getBundle());
        clearRecovery();
        lastRecoveryText.clear();
        triggerAsyncUpdate();
        return reply (ok());
    }

    if (type == "project.exportTags")
        return reply (ok ({ { "title", project->isUntitled() ? juce::String() : project->getName() },
                            { "artist", daw.getSettings().getValue ("exportArtist") },
                            { "last", juce::JSON::parse (daw.getSettings().getValue ("exportOptions")) } }));

    if (type == "project.export")
    {
        if (isExporting())
            return reply (fail ("An export is already running."));

        Exporter::Settings settings;
        settings.endSeconds = songend::manualEnd (edit);
        settings.format = c["format"].isString() ? c["format"].toString() : juce::String ("wav");
        settings.bitDepth = (int) number (c["bitDepth"], 24.0);
        settings.mp3Kbps = (int) number (c["mp3Kbps"], 320.0);
        settings.sampleRate = number (c["sampleRate"], 48000.0);
        settings.mono = (bool) c["mono"];
        settings.tailSeconds = juce::jlimit (0.0, 60.0, number (c["tail"], 3.0));

        // What: the song, the ruler range, a file per section, or a file per track and bus (or per folder).
        const auto what = c["what"].toString();
        settings.stems = what == "stems" || what == "folderStems";
        settings.stemsByFolder = what == "folderStems";

        if (what == "range")
        {
            const auto range = songend::rangeOf (edit);

            if (! range.has_value())
                return reply (fail ("Set a range first: drag along the top of the ruler.", "noRange"));

            settings.range = *range;
        }

        if (what == "sections")
        {
            settings.parts = Exporter::sectionsOf (edit, settings);

            if (settings.parts.empty())
                return reply (fail ("Place markers first: a section goes from one marker to the next.", "noSections"));
        }

        if (auto* ids = c["trackIds"].getArray(); ids != nullptr && settings.stems)
        {
            for (auto* track : Exporter::stemTracks (edit))
                if (ids->contains (idOf (*track)))
                    settings.onlyTracks.insert (track->itemID);

            if (settings.onlyTracks.empty())
                return reply (fail ("Choose at least one track that has clips and isn't muted."));
        }

        // The artist is remembered for the next song (with the app, not the song).
        if (const auto& tags = c["tags"]; tags.isObject())
        {
            settings.tags = { tags["title"].toString().trim(), tags["artist"].toString().trim(), tags["album"].toString().trim() };
            daw.getSettings().setValue ("exportArtist", settings.tags.artist);
        }

        // Stems keep the mix's levels: normalised one by one they wouldn't add up to the song.
        if ((c["loudness"].isDouble() || c["loudness"].isInt()) && ! settings.stems)
            settings.loudnessTarget = number (c["loudness"], -14.0);

        settings.truePeakCeilingDb = number (c["truePeak"], -1.0);

        if (const auto problem = Exporter::validate (settings); problem.isNotEmpty())
            return reply (fail (problem));

        // A range says how long the file is, even in a song without clips: an instrument that
        // plays by itself (Label Vocal, a drum machine following the transport) still sounds there.
        if (te::getAudioTracks (edit).isEmpty() || (edit.getLength() <= tracktion::TimeDuration() && ! settings.range.has_value()))
            return reply (fail ("There's nothing to export yet."));

        if (settings.stems && Exporter::stemTracks (edit).isEmpty())
            return reply (fail ("There's nothing to export: every track is empty or muted."));

        // What the Export window starts with next time (with the app, not the song).
        if (c["remember"].isObject())
            daw.getSettings().setValue ("exportOptions", juce::JSON::toString (c["remember"], true));

        // Only how loud it would come out: rendered to a file nobody keeps. 32-bit float, so peaks
        // over 0 dB are measured rather than cut off.
        if ((bool) c["measure"])
        {
            if (settings.stems || ! settings.parts.empty())
                return reply (fail ("Measure the song or the range: stems and sections are measured as they are exported."));

            settings.format = "wav";
            settings.bitDepth = 32;
            settings.loudnessTarget.reset();
            const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                  .getChildFile ("Label loudness " + juce::Uuid().toString() + ".wav");
            return startExport (settings, file, [reply, file] (const juce::var& result)
            {
                file.deleteFile();

                if (auto* files = result["files"].getArray())
                    for (auto& f : *files)
                        f.getDynamicObject()->setProperty ("path", juce::String());

                if (auto* o = result.getDynamicObject(); o != nullptr && o->hasProperty ("path"))
                    o->setProperty ("path", juce::String());

                reply (result);
            });
        }

        if (c["path"].isString() && juce::File::isAbsolutePath (c["path"].toString()))
            return startExport (settings, juce::File (c["path"].toString()), std::move (reply));

        if (settings.stems || ! settings.parts.empty())
        {
            // They go in a new folder, "<song> Stems" or "<song> Sections", inside the folder the user picks.
            const auto folder = project->isUntitled() ? lastFolder() : project->getBundle().getParentDirectory();
            chooser = std::make_unique<juce::FileChooser> (settings.stems ? "Choose where to put the stems" : "Choose where to put the sections", folder);

            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this, settings, reply] (const juce::FileChooser& fc)
            {
                const auto parent = fc.getResult();

                if (parent == juce::File())
                    return reply (ok ({ { "cancelled", true } }));

                startExport (settings, parent.getNonexistentChildFile (project->getName() + (settings.stems ? " Stems" : " Sections"), {}, false), reply);
            });
            return;
        }

        const auto folder = project->isUntitled() ? lastFolder() : project->getBundle().getParentDirectory();
        const auto extension = "." + settings.format;
        chooser = std::make_unique<juce::FileChooser> ("Export song", folder.getChildFile (project->getName() + extension), "*" + extension);

        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, settings, extension, reply] (const juce::FileChooser& fc)
        {
            const auto target = fc.getResult();

            if (target == juce::File())
                return reply (ok ({ { "cancelled", true } }));

            startExport (settings, target.withFileExtension (extension), reply);
        });
        return;
    }

    if (type == "project.measure")
        return measureSound (c, std::move (reply));

    if (type == "project.cancelExport")
    {
        cancelExport();
        return reply (ok());
    }

    // Musical typing and the on-screen keyboard: a note on the merged MIDI input, as if played
    // on a keyboard (daw/MidiInput.h). Armed instrument tracks play it and record it.
    if (type == "midi.note")
    {
        midiinput::playNote (daw.getEngine(), (int) number (c["note"], -1.0), (float) number (c["velocity"], 0.0));
        return reply (ok());
    }

    if (type == "midi.releaseAll")
    {
        midiinput::releaseAll (daw.getEngine());
        return reply (ok());
    }

    if (type == "midi.controller")
    {
        // Musical typing's sustain pedal (Tab), on the merged input like a keyboard's pedal.
        midiinput::sendController (daw.getEngine(), (int) number (c["controller"], -1.0), (int) number (c["value"], 0.0));
        return reply (ok());
    }

    if (type == "midi.panic")
    {
        midiinput::panic (daw.getEngine(), project->getEdit());
        return reply (ok());
    }

    if (type == "midi.setCurrentTrack")
    {
        // The track the user is on (its header or one of its clips clicked): it plays the MIDI
        // inputs if the setting is on. Not an edit, nothing to undo.
        if (const auto chosen = te::EditItemID::fromVar (c["id"]); chosen != midiCurrent)
        {
            midiCurrent = chosen;
            restAsked.erase (chosen.toString()); // gone to, it is to be played
        }
        syncMidiInput();
        triggerAsyncUpdate();
        return reply (ok());
    }

    if (type == "midi.capture")
        return reply (captureMidi());

    if (type == "midi.measureLatency")
    {
        // Key-to-sound latency through the track that plays MIDI now (daw/LatencyProbe.h).
        if (project->getEdit().getTransport().isPlaying())
            return reply (fail ("Stop the song first: the measurement needs quiet."));

        juce::String trackName;
        int pitch = 72; // C5: quick to speak on most instruments
        for (auto* track : te::getAudioTracks (project->getEdit()))
            if (trackName.isEmpty() && midiinput::takesMidi (*track) && midiinput::isArmed (*track))
            {
                trackName = track->getName();
                if (track->pluginList.findFirstPluginOfType<DrumSampler>() != nullptr)
                    pitch = 36; // a kit has pads from C2 to D#3 only: its kick
            }

        if (trackName.isEmpty())
            return reply (fail ("Select or arm an instrument track to measure through.", "noTrack"));

        const auto outputMs = (double) daw.describeOutputDevice()["outputLatencyMs"];
        latency::measure (daw.getEngine(), [this] { return meteredLevels.get(); }, outputMs, pitch, 5, alive,
                          [this, reply, trackName] (latency::Result r)
        {
            // Its notes went through the MIDI input like a player's: not a take to capture.
            midiCapture.clear();

            if (r.error.isNotEmpty())
                return reply (fail (r.error));

            juce::Array<juce::var> each;
            for (auto ms : r.engineMs)
                each.add (ms);

            reply (ok ({ { "track", trackName }, { "engineMs", r.median() }, { "worstMs", r.worst() },
                         { "outputMs", r.outputMs }, { "totalMs", r.median() + r.outputMs }, { "notes", each } }));
        });
        return;
    }

    if (type == "editing.settings" || type == "editing.set")
    {
        auto& settings = daw.getSettings();

        if (type == "editing.set")
        {
            if (c.hasProperty ("normalizeDb"))
            {
                const auto db = number (c["normalizeDb"], 1.0);
                if (! (db >= -60.0 && db <= 0.0))
                    return reply (fail ("Normalize to a peak between -60 and 0 dB."));
                settings.setValue ("normalizeDb", db);
            }

            if (c.hasProperty ("autoCrossfade")) settings.setValue ("autoCrossfade", (bool) c["autoCrossfade"]);
            if (c.hasProperty ("offerTempo"))    settings.setValue ("offerDetectedTempo", (bool) c["offerTempo"]);
            if (c.hasProperty ("edgeFades"))     settings.setValue ("edgeFades", (bool) c["edgeFades"]);

            if (c.hasProperty ("keepSung"))
            {
                settings.setValue ("keepSung", (bool) c["keepSung"]);
                keepSungPhrases ((bool) c["keepSung"]);
            }

            if (c.hasProperty ("keepTracks"))
            {
                settings.setValue ("keepTrackSounds", (bool) c["keepTracks"]);
                if (! (bool) c["keepTracks"])
                {
                    stopKeepingSounds();
                    wakeAll();
                }
            }

            // How much of a block's time a track's plugins take before it may rest, in percent.
            if (c.hasProperty ("restAbove"))
            {
                settings.setValue ("restTracksAbove", juce::jlimit (0.0, 100.0, number (c["restAbove"], defaultRestAbove)));
                heavyTracks.clear();
            }

            settings.saveIfNeeded();
            syncClipEdits();
            triggerAsyncUpdate();
        }

        const auto behaviour = clipBehaviour();
        return reply (ok ({ { "autoCrossfade", behaviour.autoCrossfade }, { "edgeFades", behaviour.edgeFades },
                            { "normalizeDb", normalizeTargetDb() }, { "offerTempo", offerDetectedTempo() },
                            { "keepTracks", daw.getSettings().getBoolValue ("keepTrackSounds", true) },
                            { "restAbove", daw.getSettings().getDoubleValue ("restTracksAbove", defaultRestAbove) },
                            { "keepSung", sungPhrases != nullptr }, { "sungBytes", sungPhrases != nullptr ? sungPhrases->size() : (juce::int64) 0 } }));
    }

    if (type == "midi.settings" || type == "midi.set")
    {
        if (type == "midi.set" && c.hasProperty ("followSelection"))
        {
            daw.getSettings().setValue ("midiFollowsSelection", (bool) c["followSelection"]);
            daw.getSettings().saveIfNeeded();
            syncMidiInput();
            triggerAsyncUpdate();
        }

        if (type == "midi.set" && c.hasProperty ("recording"))
        {
            const auto mode = c["recording"].toString();
            if (mode != "merge" && mode != "replace")
                return reply (fail ("Recording over a clip either merges notes or replaces them."));

            daw.getSettings().setValue ("midiRecording", mode);
            daw.getSettings().saveIfNeeded();
            applyMidiRecordingMode();
        }

        if (type == "midi.set" && c.hasProperty ("loopTakes"))
        {
            daw.getSettings().setValue ("midiLoopTakes", (bool) c["loopTakes"]);
            daw.getSettings().saveIfNeeded();
            applyMidiRecordingMode();
        }

        if (type == "midi.set" && c.hasProperty ("quantise"))
        {
            const auto name = c["quantise"].toString();
            if (juce::String (midiinput::gridFor (name).name) != name)
                return reply (fail ("Quantize to off, 1/4, 1/8, 1/8t, 1/16 or 1/32."));

            daw.getSettings().setValue ("midiQuantise", name);
            daw.getSettings().saveIfNeeded();
            midiinput::setQuantise (daw.getEngine(), name);
        }

        if (type == "midi.set" && (c.hasProperty ("touch") || c.hasProperty ("fixedVelocity")))
        {
            auto touch = midiTouch();
            if (c.hasProperty ("touch"))
                touch.curve = c["touch"].toString();
            if (c.hasProperty ("fixedVelocity"))
                touch.fixed = (int) number (c["fixedVelocity"], 0.0);

            if (const auto use = midiinput::checked (touch); use.curve != touch.curve || use.fixed != touch.fixed)
                return reply (fail ("Key touch is as played, lighter, heavier, or one velocity from 1 to 127."));

            daw.getSettings().setValue ("midiTouch", touch.curve);
            daw.getSettings().setValue ("midiFixedVelocity", touch.fixed);
            daw.getSettings().saveIfNeeded();
            midiinput::setTouch (touch);
        }

        return reply (ok ({ { "followSelection", midiFollowsSelection() }, { "recording", midiRecordingMode() },
                            { "loopTakes", midiLoopTakes() }, { "quantise", midiQuantise() },
                            { "touch", midiTouch().curve }, { "fixedVelocity", midiTouch().fixed } }));
    }

    if (type == "midi.devices")
    {
        // Every MIDI input Tracktion has (the merged one too), for diagnosis and settings.
        if ((bool) c["rescan"])
            daw.getEngine().getDeviceManager().rescanMidiDeviceList();

        return reply (describeMidiDevices());
    }

    if (type == "midi.setDeviceEnabled")
    {
        // A keyboard turned off in Settings is closed: it plays nothing until turned on.
        // Tracktion keeps the choice with its device settings.
        for (auto& d : daw.getEngine().getDeviceManager().getMidiInDevices())
        {
            if (d != nullptr && d->getDeviceType() == te::InputDevice::physicalMidiDevice && d->getDeviceID() == c["id"].toString())
            {
                d->setEnabled ((bool) c["enabled"]);
                return reply (describeMidiDevices());
            }
        }
        return reply (fail ("That MIDI keyboard isn't connected any more."));
    }

    if (type == "app.reveal")
    {
        if (const juce::File f (c["path"].toString()); juce::File::isAbsolutePath (c["path"].toString()) && f.exists())
            f.revealToUser();

        return reply (ok());
    }

    // A voice's own readme, terms, licence and credits files, and its vocoder's
    // (vocal/core/VoiceTerms.h). "read" says the user has seen this version of them on this PC.
    if (type == "voice.picture")
    {
        const auto path = c["path"].toString();
        const auto url = juce::File::isAbsolutePath (path) ? vocal::voicePictureUrl (juce::File (path)) : juce::String();
        return reply (ok ({ { "picture", url.isNotEmpty() ? juce::var (url) : juce::var() } }));
    }

    if (type == "voice.terms")
    {
        const auto path = c["path"].toString();
        if (! juce::File::isAbsolutePath (path) || ! juce::File (path).isDirectory())
            return reply (fail ("That voice folder isn't on this computer."));

        const auto terms = vocal::readVoiceTerms (juce::File (path), juce::File (daw.getSettings().getValue ("vocodersFolder")));
        const auto brief = (bool) c["brief"];

        const auto documents = [brief] (const std::vector<vocal::VoiceDocument>& list)
        {
            juce::Array<juce::var> out;
            for (const auto& d : list)
            {
                auto* o = new juce::DynamicObject();
                o->setProperty ("name", d.name);
                o->setProperty ("path", d.path);
                if (! brief)
                {
                    o->setProperty ("text", d.text);
                    o->setProperty ("truncated", d.truncated);
                }
                out.add (juce::var (o));
            }
            return out;
        };

        juce::var vocoder;
        if (terms.hasVocoder)
            vocoder = ok ({ { "name", terms.vocoder.name }, { "installed", terms.vocoder.folder != juce::File() },
                            { "folder", terms.vocoder.folder.getFullPathName() }, { "bundled", terms.vocoder.bundled },
                            { "documents", documents (terms.vocoder.documents) }, { "nonCommercial", terms.vocoder.nonCommercial },
                            { "nonCommercialLine", terms.vocoder.nonCommercialLine } });
        if (auto* o = vocoder.getDynamicObject())
            o->removeProperty ("ok");

        const auto read = juce::JSON::parse (daw.getSettings().getValue ("voiceTermsRead"))[juce::Identifier (path)].toString();

        return reply (ok ({ { "path", path }, { "name", terms.name }, { "author", terms.author }, { "web", terms.web },
                            { "kind", terms.diffSinger ? "diffsinger" : "utau" }, { "documents", documents (terms.documents) },
                            { "vocoder", vocoder }, { "credits", terms.credits }, { "read", read.isNotEmpty() && read == terms.fingerprint } }));
    }

    if (type == "voice.markTermsRead")
    {
        const auto path = c["path"].toString();
        if (! juce::File::isAbsolutePath (path) || ! juce::File (path).isDirectory())
            return reply (fail ("That voice folder isn't on this computer."));

        const auto terms = vocal::readVoiceTerms (juce::File (path), juce::File (daw.getSettings().getValue ("vocodersFolder")));
        auto read = juce::JSON::parse (daw.getSettings().getValue ("voiceTermsRead"));
        if (! read.isObject())
            read = juce::var (new juce::DynamicObject());
        read.getDynamicObject()->setProperty (juce::Identifier (path), terms.fingerprint);
        daw.getSettings().setValue ("voiceTermsRead", juce::JSON::toString (read, true));
        return reply (ok());
    }

    // The song's credits: every voice it sings with (tracks' and clips' own), in track order.
    if (type == "project.credits")
    {
        std::vector<vocal::VoiceTerms> voices;
        juce::StringArray seen;
        const juce::File vocoders (daw.getSettings().getValue ("vocodersFolder"));

        const auto add = [&] (const juce::String& path)
        {
            if (const auto folder = vocals::folderOfVoicePath (path); folder.isDirectory() && ! seen.contains (folder.getFullPathName()))
            {
                seen.add (folder.getFullPathName());
                voices.push_back (vocal::readVoiceTerms (folder, vocoders));
            }
        };

        for (auto* t : te::getAudioTracks (edit))
            if (auto* plugin = vocals::pluginOf (*t))
            {
                add (plugin->getVoicePath());
                for (auto* clip : t->getClips())
                    if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                        add (vocals::voicePathOf (*midi));
            }

        return reply (ok ({ { "voices", (int) voices.size() }, { "text", vocal::songCredits (voices, LABEL_PRODUCT_NAME) } }));
    }

    // The song's notes as a MIDI file (daw/MidiExport.h), where the user picks; `path` skips the
    // dialog (tests).
    if (type.startsWith ("project.") && missingFilesCommand (type, c, reply))
        return;

    if (type == "project.exportMidi")
    {
        juce::String why;
        if (! midiexport::songToMidi (edit, why))
            return reply (fail (why));

        if (c["path"].isString() && juce::File::isAbsolutePath (c["path"].toString()))
        {
            const juce::File target (c["path"].toString());
            const auto result = midiexport::write (edit, target);
            return reply (result.wasOk() ? ok ({ { "path", target.getFullPathName() } }) : fail (result.getErrorMessage()));
        }

        const auto folder = project->isUntitled() ? lastFolder() : project->getBundle().getParentDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Export MIDI", folder.getChildFile (project->getName() + ".mid"), "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, reply] (const juce::FileChooser& fc)
        {
            auto target = fc.getResult();
            if (target == juce::File())
                return reply (ok ({ { "cancelled", true } }));
            if (! target.hasFileExtension ("mid;midi"))
                target = target.withFileExtension ("mid");
            if (project == nullptr)
                return reply (fail ("The song was closed."));
            const auto result = midiexport::write (project->getEdit(), target);
            reply (result.wasOk() ? ok ({ { "path", target.getFullPathName() } }) : fail (result.getErrorMessage()));
        });
        return;
    }

    // The song for another DAW (daw/DawProject.h), the same way.
    if (type == "project.exportDawProject")
    {
        if (c["path"].isString() && juce::File::isAbsolutePath (c["path"].toString()))
            return exportDawProject (juce::File (c["path"].toString()), reply);

        const auto folder = project->isUntitled() ? lastFolder() : project->getBundle().getParentDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Export DAWproject", folder.getChildFile (project->getName() + ".dawproject"), "*.dawproject");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, reply] (const juce::FileChooser& fc)
        {
            auto target = fc.getResult();
            if (target == juce::File())
                return reply (ok ({ { "cancelled", true } }));
            if (! target.hasFileExtension ("dawproject"))
                target = target.withFileExtension ("dawproject");
            if (project == nullptr)
                return reply (fail ("The song was closed."));
            exportDawProject (target, reply);
        });
        return;
    }

    // The whole song in one ZIP, to send to somebody.
    if (type == "project.exportZip")
    {
        if (c["path"].isString() && juce::File::isAbsolutePath (c["path"].toString()))
            return exportZip (juce::File (c["path"].toString()), reply);

        const auto folder = project->isUntitled() ? lastFolder() : project->getBundle().getParentDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Export Song as ZIP", folder.getChildFile (project->getName() + ".zip"), "*.zip");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, reply] (const juce::FileChooser& fc)
        {
            const auto target = fc.getResult();
            if (target == juce::File())
                return reply (ok ({ { "cancelled", true } }));
            if (project == nullptr)
                return reply (fail ("The song was closed."));
            exportZip (target.withFileExtension ("zip"), reply);
        });
        return;
    }

    // Saves text the page made (a song's credits) to a file the user picks.
    if (type == "app.saveText")
    {
        const auto text = c["text"].toString();
        auto name = juce::File::createLegalFileName (c["name"].toString().isNotEmpty() ? c["name"].toString() : juce::String ("Untitled.txt"));
        if (! name.endsWithIgnoreCase (".txt"))
            name << ".txt";

        if (c["path"].isString() && juce::File::isAbsolutePath (c["path"].toString()))   // scripted (tests)
        {
            const juce::File target (c["path"].toString());
            return reply (safewrite::text (target, text) ? ok ({ { "path", target.getFullPathName() } })
                                                                             : fail ("Couldn't write " + target.getFullPathName() + "."));
        }

        const auto folder = project->isUntitled() ? lastFolder() : project->getBundle().getParentDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Save", folder.getChildFile (name), "*.txt");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                              [text, reply] (const juce::FileChooser& fc)
        {
            const auto target = fc.getResult();
            if (target == juce::File())
                return reply (ok ({ { "cancelled", true } }));
            return reply (safewrite::text (target, text) ? ok ({ { "path", target.getFullPathName() } })
                                                                             : fail ("Couldn't write " + target.getFullPathName() + "."));
        });
        return;
    }

    if (type == "project.import")
    {
        const auto start = seconds (c["start"], transport.getPosition().inSeconds());
        auto* track = findClipTrack (c["trackId"]);
        const auto files = filesFrom (c["paths"]);

        if (files.isEmpty())
            return chooseAndImport (track, start, std::move (reply));

        return importFiles (files, track, start, std::move (reply));
    }

    // ---- Transport ---------------------------------------------------------
    // Play from where the playhead is; from the start if it is at or past the song's end.
    const auto play = [&]
    {
        songend::sync (edit);

        if (transport.getPosition().inSeconds() >= songend::effectiveEnd (edit) - 0.01)
            transport.setPosition (tracktion::TimePosition());

        restartLoudnessAtTop (transport.getPosition().inSeconds());
        daw.getOutputGuard().turnOn(); // playing again asks for sound; it goes off again if it must

        passKeeper->watch(); // write mode starts its pass as playback starts
        transport.play (false);
    };

    if (type == "transport.play")     { play(); return reply (ok()); }
    if (type == "transport.stop")     { stopTransport(); return reply (ok()); }
    if (type == "loudness.reset")     { daw.getLoudnessMeter().reset(); return reply (ok()); }

    // What an effect puts out now, by frequency (the drawing behind the EQ's curve): polled while its
    // panel is open and the song plays. Empty when nothing has played since the last time.
    if (type == "plugin.spectrum")
    {
        juce::Array<juce::var> levels;

        auto* seen = findPlugin (c["id"]);
        if (auto* owner = seen != nullptr ? dynamic_cast<te::AudioTrack*> (seen->getOwnerTrack()) : nullptr)
            wake (*owner); // it is being watched, and at rest there is nothing to see

        if (auto* shows = dynamic_cast<ShowsSpectrum*> (seen))
            if (const auto bands = shows->spectrum.take (edit.engine.getDeviceManager().getSampleRate()))
                for (const auto db : *bands)
                    levels.add (std::round (db * 10.0f) / 10.0f);

        return reply (ok ({ { "levels", levels } }));
    }

    // How hard the audio works, since the last { reset: true } (mixing step 9: the figures of a
    // big session, tools/perf). Plugins in helpers count the blocks they didn't finish in time.
    // A reset replies with the figures up to it, then starts them again.
    if (type == "audio.stats")
    {
        std::vector<std::pair<te::Plugin*, isolation::IsolatedPlugin*>> helpers;
        for (auto* p : te::getAllPlugins (edit, false))
            if (auto* external = dynamic_cast<te::ExternalPlugin*> (p))
                if (auto* isolated = dynamic_cast<isolation::IsolatedPlugin*> (external->getAudioPluginInstance()))
                    helpers.emplace_back (p, isolated);

        int late = 0;
        juce::Array<juce::var> lateHelpers;
        for (auto& [p, isolated] : helpers)
            if (const auto n = isolated->lateBlocks(); n > 0)
            {
                late += n;
                auto* track = p->getOwnerTrack();
                lateHelpers.add (object ({ { "track", track != nullptr ? track->getName() : juce::String ("Master") },
                                           { "plugin", p->getName() }, { "lateBlocks", n } }));
            }

        const auto load = daw.measureLoad();

        if ((bool) c["reset"])
        {
            daw.resetLoad();
            for (auto& [p, isolated] : helpers)
                isolated->resetLateBlocks();
        }

        return reply (ok ({ { "seconds", load.seconds },
                            { "device", daw.describeOutputDevice() },
                            { "blockMs", load.blockMs },
                            { "blocks", (juce::int64) load.blocks },
                            { "meanMs", load.meanMs },
                            { "maxMs", load.maxMs },
                            { "cpu", load.cpu },
                            { "slowBlocks", load.slowBlocks },
                            { "driverDropouts", load.driverDropouts >= 0 ? juce::var (load.driverDropouts) : juce::var() },
                            { "tracks", te::getAudioTracks (edit).size() },
                            { "helpers", (int) helpers.size() },
                            { "helperLateBlocks", late },
                            // Window refreshes: how many, how many described only the tracks
                            // touched since the last one, the tracks described, and (in the e2e
                            // tests' check) partial ones that differed from describing them all.
                            { "refresh", object ({ { "count", refreshCounts.refreshes }, { "partial", refreshCounts.partial },
                                                   { "tracksDescribed", refreshCounts.tracksDescribed },
                                                   { "mismatches", refreshCounts.mismatches } }) },
                            { "lateHelpers", lateHelpers } }));
    }

    // What each instrument and effect that is on costs (the status bar's audio load, opened): its
    // share of the time a block has, as Tracktion measures it, and the delay it adds.
    if (type == "audio.plugins")
    {
        juce::Array<juce::var> list;
        for (auto* p : te::getAllPlugins (edit, false))
        {
            // Not Label's own workings: faders, meters, sends, a folder's level, a vocal track's voice.
            if (! p->isEnabled() || ! p->shouldMeasureCpuUsage() || p->isFrozen() || freeze::isFrozen (*p)
                || dynamic_cast<te::AuxSendPlugin*> (p) != nullptr || dynamic_cast<te::AuxReturnPlugin*> (p) != nullptr
                || dynamic_cast<te::VCAPlugin*> (p) != nullptr)
                continue;

            auto* track = p->getOwnerTrack();
            if (track != nullptr && track->isMasterTrack())
                track = nullptr; // no track the window could select
            if (auto* audio = dynamic_cast<te::AudioTrack*> (track); audio != nullptr && vocals::pluginOf (*audio) == p)
                continue;

            // One in a helper: Tracktion sees only the hand-over, so the helper's own figure too.
            auto load = p->getCpuUsage();
            if (auto* external = dynamic_cast<te::ExternalPlugin*> (p))
                if (auto* isolated = dynamic_cast<isolation::IsolatedPlugin*> (external->getAudioPluginInstance()))
                    load += isolated->load();

            list.add (object ({ { "id", p->itemID.toString() }, { "name", effects::nameOf (*p) },
                                { "trackId", track != nullptr ? juce::var (track->itemID.toString()) : juce::var() },
                                { "track", track != nullptr ? track->getName() : juce::String() },
                                { "load", load },
                                { "latencyMs", p->getLatencySeconds() * 1000.0 } }));
        }
        juce::Array<juce::var> resting;
        for (auto* t : te::getAudioTracks (edit))
            if (keptsound::isResting (*t))
                resting.add (object ({ { "trackId", idOf (*t) }, { "track", t->getName() } }));
        juce::Array<juce::var> awake;
        for (auto* t : te::getAudioTracks (edit))
            if (heavyTracks.count (idOf (*t)) > 0 && ! freeze::isFrozen (*t))
                awake.add (object ({ { "trackId", idOf (*t) }, { "track", t->getName() }, { "why", whyAwake (*t) } }));
        return reply (ok ({ { "plugins", list }, { "resting", resting }, { "awake", awake } }));
    }

    if (type == "transport.toggle")
    {
        if (transport.isPlaying())
        {
            // `heard`: where the song was for the ear, behind where it is on an output with a
            // measured delay. The playhead stays there, not where the sound hadn't come yet.
            const auto recording = transport.isRecording();
            stopTransport();
            if (! c["heard"].isVoid() && ! recording)
                transport.setPosition (seconds (c["heard"]));
        }
        else
        {
            play();
        }

        return reply (ok ({ { "playing", transport.isPlaying() } }));
    }

    if (type == "transport.seek")
    {
        transport.setPosition (seconds (c["time"]));
        return reply (ok());
    }

    if (type == "transport.setLoop")
    {
        songend::setLooping (edit, (bool) c["on"]);
        songend::sync (edit);
        return reply (ok());
    }

    if (type == "transport.record")
        return reply (record());

    if (type == "transport.setRange")
    {
        // { start, end } in seconds; without them the range goes.
        if (c.hasProperty ("start") && c.hasProperty ("end"))
        {
            const auto from = juce::jmax (0.0, number (c["start"], 0.0)), to = number (c["end"], 0.0);

            if (to - from < songend::minimumRange)
                return reply (fail ("A range needs to be longer than that."));

            beginEdit (songend::rangeOf (edit).has_value() ? "Change Range" : "Set Range");
            songend::setRange (edit, juce::Range<double> (from, to), &undo());
        }
        else
        {
            if (! songend::rangeOf (edit).has_value())
                return reply (ok()); // nothing to remove: no empty undo step

            beginEdit ("Remove Range");
            songend::setRange (edit, std::nullopt, &undo());
        }

        songend::sync (edit);
        triggerAsyncUpdate();
        return reply (ok());
    }

    if (type == "transport.setPunch")
    {
        songend::setPunch (edit, (bool) c["on"]);
        songend::sync (edit);
        triggerAsyncUpdate();
        return reply (ok());
    }

    if (type == "transport.setCountIn")
    {
        songend::setCountIn (edit, (bool) c["on"]);
        triggerAsyncUpdate();
        return reply (ok());
    }

    if (type == "metronome.set")
    {
        songend::setMetronome (edit, (bool) c["on"]);
        return reply (ok());
    }

    // Ripple editing (arranging step 5): a mode, not an undo step; saved with the song.
    if (type == "edit.setRipple")
    {
        ripple::setOn (edit, (bool) c["on"]);
        triggerAsyncUpdate();
        return reply (ok());
    }

    // The end marker: a time in seconds, or null to make it automatic again. A drag sends
    // a gesture (one undo step).
    if (type == "song.setEnd")
    {
        const auto gesture = c["gesture"].toString();

        if (gesture.isEmpty())
            beginEdit (c["time"].isVoid() ? "Reset Song End" : "Move Song End");
        else
            beginGesture ("song/end", gesture, "Move Song End");

        if (c["time"].isVoid() || c["time"].isUndefined())
            songend::setManualEnd (edit, std::nullopt, &undo());
        else
            songend::setManualEnd (edit, number (c["time"], 0.0), &undo());

        songend::sync (edit);
        return reply (ok());
    }

    // The song's key: { root: 0-11, scale } (songkey::scales()), or { scale: "Chromatic" } / no
    // scale for none. One undo step; what the pitch view tunes to (daw/SongKey).
    if (type == "song.setKey")
    {
        const auto scale = c["scale"].toString();
        std::optional<songkey::Key> key;
        if (scale.isNotEmpty() && scale != "Chromatic")
        {
            key = songkey::Key { (int) number (c["root"], -1.0), scale };
            if (const auto error = songkey::check (*key); error.isNotEmpty())
                return reply (fail (error));
        }
        if (songkey::keyOf (edit) == key)
            return reply (ok ({ { "key", songkey::describe (edit) } })); // as it was: no undo step
        beginEdit (key.has_value() ? "Set Key" : "Clear Key");
        songkey::setKey (edit, key, &undo());
        return reply (ok ({ { "key", songkey::describe (edit) } }));
    }

    // The song's notes (daw/SongNotes), sent while the user types: one undo step from "start" on.
    if (type == "song.setNotes")
    {
        if (c["text"].toString() != songnotes::textOf (edit))
        {
            beginGesture ("notes", c["gesture"].toString(), "Edit Song Notes");
            songnotes::setText (edit, c["text"].toString(), &undo());
        }
        return reply (ok());
    }

    // ---- Markers -----------------------------------------------------------
    // Named, coloured points along the song (arranging step 3), by "id", at a "beat"
    // (daw/Markers.h). Each edit is one undo step; a refused one changes nothing.
    if (type == "marker.add" || type == "marker.set" || type == "marker.move" || type == "marker.remove")
    {
        const auto id = c["id"].toString();
        const auto beat = number (c["beat"], -1.0);
        juce::String made;

        if (type == "marker.add")
        {
            beginEdit ("Add Marker");
            if (const auto problem = markers::add (edit, beat, c["name"].toString(), c["colour"].toString(), &made); problem.isNotEmpty())
                return reply (fail (problem));
            return reply (ok ({ { "id", made }, { "markers", markers::describe (edit) } }));
        }

        if (type == "marker.set")
        {
            const auto renaming = c.hasProperty ("name"), recolouring = c.hasProperty ("colour");
            // Checked first, so a refused half never leaves the other half done.
            if (recolouring && c["colour"].toString().isNotEmpty() && ! markers::colours().contains (c["colour"].toString()))
                return reply (fail ("Unknown marker colour."));
            if (renaming && c["name"].toString().trim().isEmpty())
                return reply (fail ("A marker needs a name."));
            beginEdit (renaming && ! recolouring ? "Rename Marker" : recolouring && ! renaming ? "Change Marker Colour" : "Change Marker");

            if (renaming)
                if (const auto problem = markers::rename (edit, id, c["name"].toString()); problem.isNotEmpty())
                    return reply (fail (problem));
            if (recolouring)
                if (const auto problem = markers::recolour (edit, id, c["colour"].toString()); problem.isNotEmpty())
                    return reply (fail (problem));
            return reply (ok ({ { "markers", markers::describe (edit) } }));
        }

        beginEdit (type == "marker.move" ? "Move Marker" : "Delete Marker");
        const auto problem = type == "marker.move" ? markers::move (edit, id, beat) : markers::remove (edit, id);
        if (problem.isNotEmpty())
            return reply (fail (problem));
        return reply (ok ({ { "markers", markers::describe (edit) } }));
    }

    // ---- Sections ----------------------------------------------------------
    // The stretch from a marker to the next one (arranging step 3b, daw/Sections.h): duplicated
    // right after itself, deleted (what follows moves up), or moved before another marker ("before",
    // absent = to the end). Every track's clips, automation, tempo, time signatures and markers in
    // it go along, in one undo step.
    if (type == "section.duplicate" || type == "section.delete" || type == "section.move")
    {
        const auto id = c["id"].toString();
        beginEdit (type == "section.duplicate" ? "Duplicate Section" : type == "section.delete" ? "Delete Section" : "Move Section");

        const auto problem = type == "section.duplicate" ? sections::duplicate (edit, id)
                           : type == "section.delete"    ? sections::remove (edit, id)
                                                         : sections::move (edit, id, c["before"].toString());
        if (problem.isNotEmpty())
            return reply (fail (problem));
        return reply (ok ({ { "markers", markers::describe (edit) } }));
    }

    // ---- Tempo -------------------------------------------------------------
    // Time signatures (arranging step 2): the song's own ("index" 0, the default) and changes
    // along it, at bars. A change sets how many beats its bars have; the beat (the bottom
    // number) is the song's, so nothing moves in time, only the bar lines (daw/Tempo.h).
    if (type == "timeSignature.set" || type == "timeSignature.add" || type == "timeSignature.move" || type == "timeSignature.remove")
    {
        const auto index = (int) number (c["index"], 0.0);
        const auto numerator = (int) number (c["numerator"], 0.0);
        const auto bar = (int) number (c["bar"], 0.0);
        const auto song = tempo::denominatorOf (edit);
        const auto denominator = c.hasProperty ("denominator") ? (int) number (c["denominator"], 0.0) : song;

        if (type == "timeSignature.set" && index == 0
            && (numerator < 1 || numerator > tempo::maxNumerator || ! tempo::isDenominator (denominator)))
            return reply (fail ("Time signatures go from 1 to 16 beats of a half, quarter, eighth or sixteenth note."));

        const auto exists = index >= 0 && index < (int) tempo::metersOf (edit).size();

        if (type != "timeSignature.add" && ! exists)
            return reply (fail ("That time signature change no longer exists."));

        // A refused edit changes nothing, and JUCE keeps no empty undo step.
        beginEdit (type == "timeSignature.set" ? "Change Time Signature" : type == "timeSignature.add" ? "Add Time Signature Change"
                   : type == "timeSignature.move" ? "Move Time Signature Change" : "Remove Time Signature Change");

        const auto problem = type == "timeSignature.set"  ? tempo::setMeter (edit, index, numerator, denominator)
                           : type == "timeSignature.add"  ? tempo::addMeter (edit, bar, numerator > 0 ? numerator : tempo::metersOf (edit).front().numerator)
                           : type == "timeSignature.move" ? tempo::moveMeter (edit, index, bar)
                                                          : tempo::removeMeter (edit, index);

        if (problem.isNotEmpty()) // refused before anything changed: no undo step is left
            return reply (fail (problem));

        return reply (ok ({ { "timeSignatures", tempo::describeMeters (edit) } }));
    }

    // Tempo map (Vocal Pro step 6): the song's first tempo ("index" 0, the default) and changes
    // along it, by beat. Each edit keeps the song's clips and automation on their beats.
    if (type == "tempo.set" || type == "tempo.add" || type == "tempo.move" || type == "tempo.remove" || type == "tempo.ramp")
    {
        const auto index = (int) number (c["index"], 0.0);
        const auto bpm = number (c["bpm"], 0.0);
        const auto beat = number (c["beat"], -1.0);

        // (A refused edit changes nothing, and JUCE keeps no empty undo step.)
        const auto changes = tempo::changesOf (edit);
        const auto exists = index >= 0 && index < (int) changes.size();

        if (type == "tempo.set" && (bpm < tempo::minBpm || bpm > tempo::maxBpm))
            return reply (fail ("Tempo must be between 20 and 999 BPM."));

        if (type != "tempo.add" && ! exists)
            return reply (fail ("That tempo change no longer exists."));

        beginEdit (type == "tempo.set" ? "Change Tempo" : type == "tempo.add" ? "Add Tempo Change"
                   : type == "tempo.move" ? "Move Tempo Change" : type == "tempo.remove" ? "Remove Tempo Change"
                   : (bool) c["ramp"] ? "Glide Between Tempos" : "Stop Tempo Glide");

        const auto problem = type == "tempo.set"  ? tempo::setBpm (edit, index, bpm)
                           : type == "tempo.add"  ? tempo::add (edit, beat, c.hasProperty ("bpm") ? bpm
                                                        : tempo::bpmAt (changes, juce::jmax (0.0, beat)))
                           : type == "tempo.move" ? tempo::move (edit, index, beat)
                           : type == "tempo.ramp" ? tempo::setRamp (edit, index, (bool) c["ramp"])
                                                  : tempo::remove (edit, index);

        if (problem.isNotEmpty())
            return reply (fail (problem));

        return reply (ok ({ { "tempos", tempo::describe (edit) } }));
    }

    // ---- Tracks ------------------------------------------------------------
    // ---- Track templates (arranging step 7b, daw/Templates) --------------------
    if (type == "trackTemplate.list")
    {
        juce::Array<juce::var> names;
        for (const auto& name : templates::trackTemplates())
            names.add (name);
        return reply (ok ({ { "templates", names } }));
    }

    if (type == "trackTemplate.save")
    {
        auto* track = findTrack (c["id"]);
        if (track == nullptr)
            return reply (fail ("That track no longer exists."));
        if (sends::isBus (*track))
            return reply (fail ("A bus can't be a track template (each bus has its own number in the song)."));

        const auto result = templates::saveTrack (*track, c["name"].toString(), (bool) c["overwrite"]);
        if (result.failed())
        {
            const auto message = result.getErrorMessage();
            return reply (message.startsWith ("exists:") ? fail (message.fromFirstOccurrenceOf ("exists:", false, false), "exists") : fail (message));
        }
        return reply (ok ({ { "name", templates::cleanName (c["name"].toString()) } }));
    }

    if (type == "trackTemplate.delete")
    {
        if (! templates::deleteTrack (c["name"].toString()))
            return reply (fail ("That track template no longer exists."));
        return reply (ok());
    }

    if (type == "track.add" && c["template"].isString())
    {
        beginEdit ("Add Track");
        juce::String error;
        auto* track = templates::addTrack (edit, c["template"].toString(), error);
        if (track == nullptr)
            return reply (fail (error));
        return reply (ok ({ { "id", idOf (*track) } }));
    }

    if (type == "track.add" && c["kind"].toString() == "bus")
    {
        beginEdit ("Add Bus");
        auto* bus = addBus (c["effect"].toString());

        if (bus == nullptr)
            return reply (fail ("Label supports up to " + juce::String (sends::maxBuses) + " buses."));

        return reply (ok ({ { "id", idOf (*bus) } }));
    }

    // ---- Sends -------------------------------------------------------------
    if (type == "send.add")
    {
        // { trackId, busId } sends to an existing bus; { trackId, newBus: true, effect? } makes one first.
        auto* track = findTrack (c["trackId"]);

        if (track == nullptr)
            return reply (fail ("That track no longer exists."));

        if (sends::isBus (*track))
            return reply (fail ("Buses can't send to other buses."));

        beginEdit ("Add Send");
        te::AudioTrack* bus = nullptr;

        if ((bool) c["newBus"])
        {
            bus = addBus (c["effect"].toString());

            if (bus == nullptr)
                return reply (fail ("Label supports up to " + juce::String (sends::maxBuses) + " buses."));
        }
        else
        {
            bus = findTrack (c["busId"]);

            if (bus == nullptr || ! sends::isBus (*bus))
                return reply (fail ("That bus no longer exists."));
        }

        const auto busNumber = sends::busNumberOf (*bus);

        if (sends::findSend (*track, busNumber) != nullptr)
            return reply (fail (track->getName() + " already sends to " + bus->getName() + "."));

        // A send closes a loop when the bus's sound already reaches the track (through a key).
        if (sidechain::reaches (*bus, *track))
            return reply (fail (track->getName() + " can't send to " + bus->getName() + ": " + bus->getName()
                                + "'s sound already reaches it through a sidechain key."));

        auto* send = sends::addSend (*track, busNumber, (float) juce::jlimit (-100.0, 6.0, number (c["db"], -6.0)));

        if (send == nullptr)
            return reply (fail ("Couldn't add the send."));

        return reply (ok ({ { "id", send->itemID.toString() }, { "busId", idOf (*bus) } }));
    }

    // Where the track plays: a bus (a new one with newBus), or the master again without one.
    if (type == "track.setOutput")
    {
        te::Track* track = findFolder (c["id"]);
        if (track == nullptr)
            track = findTrack (c["id"]);
        if (track == nullptr)
            return reply (fail ("That track no longer exists."));
        if (auto* folder = findFolder (c["id"]); folder != nullptr && folders::isVca (*folder))
            return reply (fail ("A VCA folder's tracks play where they are set to: no sound goes through it."));

        auto* bus = c["busId"].toString().isNotEmpty() ? findTrack (c["busId"]) : nullptr;
        if (c["busId"].toString().isNotEmpty() && (bus == nullptr || ! sends::isBus (*bus)))
            return reply (fail ("That bus no longer exists."));
        if (bus != nullptr)
            if (const auto why = outputs::check (*track, *bus); why.isNotEmpty())
                return reply (fail (why));
        if ((bool) c["newBus"])
            if (auto* folder = folders::folderOf (*track); folder != nullptr && ! folders::isVca (*folder))
                return reply (fail ("A track in a folder plays into the folder: take it out first."));

        beginEdit ("Change Track Output");
        if ((bool) c["newBus"] && (bus = addBus ({})) == nullptr)
            return reply (fail ("Label supports up to " + juce::String (sends::maxBuses) + " buses."));
        outputs::set (*track, bus);
        return reply (ok ({ { "busId", bus != nullptr ? juce::var (idOf (*bus)) : juce::var() } }));
    }

    if (type == "send.setLevel" || type == "send.remove" || type == "send.setPre")
    {
        auto* send = dynamic_cast<te::AuxSendPlugin*> (findPlugin (c["id"]));

        if (send == nullptr)
            return reply (fail ("That send no longer exists."));

        if (type == "send.remove")
        {
            beginEdit ("Remove Send");
            send->deleteFromParent();
            return reply (ok());
        }

        if (type == "send.setPre")
        {
            const auto pre = (bool) c["on"];
            beginEdit (pre ? "Pre-Fader Send" : "Post-Fader Send");
            channel::setPreFader (*send, pre, &undo());
            return reply (ok());
        }

        setParameter (*send->gain, te::decibelsToVolumeFaderPosition ((float) juce::jlimit (-100.0, 6.0, number (c["db"], 0.0))),
                      send->itemID.toString() + "/level", c["gesture"].toString(),
                      "Send Level");
        return reply (ok());
    }

    if (type == "track.add" && c["kind"].toString() == "vocal")
    {
        beginEdit ("Add Vocal Track");
        auto* track = newVocalTrack (te::TrackInsertPoint::getEndOfTracks (edit));
        if (track == nullptr)
            return reply (fail ("Couldn't add a vocal track."));

        return reply (ok ({ { "id", idOf (*track) } }));
    }

    if (type == "vocal.setExpression")
    {
        // Auto-pitch strength; a slider drag is one undo step.
        auto* track = findTrack (c["trackId"]);
        auto* vocal = track != nullptr ? vocals::pluginOf (*track) : nullptr;

        if (vocal == nullptr)
            return reply (fail ("That vocal track no longer exists."));

        beginGesture ("expression:" + idOf (*track), c["gesture"].toString(), "Change Auto Pitch");
        vocal->setExpressionStrength ((float) number (c["strength"], 1.0), &undo());
        return reply (ok());
    }

    if (type == "track.setLyricLine")
    {
        // A line of the Lyrics panel onto one phrase's notes (they may be in several clips): each
        // note the next syllable, notes left over hold the last one, syllables left over split the
        // last note. One undo step.
        auto* track = findTrack (c["trackId"]);
        auto* vocal = track != nullptr ? vocals::pluginOf (*track) : nullptr;

        if (vocal == nullptr)
            return reply (fail ("That vocal track no longer exists."));

        struct Target { te::MidiClip* clip; te::MidiNote* note; double time; };
        std::vector<Target> targets;

        if (auto* refs = c["notes"].getArray())
        {
            for (const auto& r : *refs)
            {
                auto* midi = dynamic_cast<te::MidiClip*> (findClip (r["clipId"]));

                if (midi == nullptr || midi->getTrack() != track)
                    continue;

                if (auto* n = midi->getSequence().getNotes()[(int) r["index"]])
                    if (std::none_of (targets.begin(), targets.end(), [n] (const Target& t) { return t.note == n; }))
                        targets.push_back ({ midi, n, n->getEditTimeRange (*midi).getStart().inSeconds() });
            }
        }

        if (targets.empty())
            return reply (fail ("Those notes no longer exist."));

        std::stable_sort (targets.begin(), targets.end(), [] (const auto& a, const auto& b) { return a.time < b.time; });

        const auto syllables = vocal::splitLyrics (c["text"].toString(), vocal->getLanguage());

        if (syllables.isEmpty())
            return reply (fail ("Type some lyrics first."));

        const auto plan = vocal::planLyricLine (syllables, (int) targets.size());
        auto* last = targets.back().note;
        const auto parts = plan.split.size() + 1;
        const auto partLength = last->getLengthBeats().inBeats() / parts;

        if (! plan.split.isEmpty() && partLength < 1.0 / 16.0)
            return reply (fail ("The phrase's last note is too short for " + juce::String (plan.split.size())
                                + " more syllable" + (plan.split.size() > 1 ? "s" : "") + ": make it longer or add notes."));

        beginEdit ("Edit Lyrics Line");

        for (size_t i = 0; i < targets.size(); ++i)
            if (vocals::lyricOf (*targets[i].note) != plan.lyrics[(int) i])
                vocals::setLyric (*targets[i].note, plan.lyrics[(int) i], &undo());

        if (! plan.split.isEmpty())
        {
            const auto start = last->getStartBeat();
            const auto length = tracktion::BeatDuration::fromBeats (partLength);
            const auto pitch = last->getNoteNumber(), velocity = last->getVelocity();
            auto& sequence = targets.back().clip->getSequence();
            last->setStartAndLength (start, length, &undo());

            for (int k = 0; k < plan.split.size(); ++k)
                if (auto* added = sequence.addNote (pitch, start + tracktion::BeatDuration::fromBeats (partLength * (k + 1)), length, velocity, 0, &undo()))
                    vocals::setLyric (*added, plan.split[k], &undo());
        }

        return reply (ok ({ { "assigned", juce::jmin ((int) targets.size(), syllables.size()) },
                            { "held", juce::jmax (0, (int) targets.size() - syllables.size()) },
                            { "created", plan.split.size() } }));
    }

    if (type == "vocal.sounds")
    {
        // The track's voice's sounds, for the Vocal Editor's sound picker.
        auto* track = findTrack (c["trackId"]);
        auto* vocal = track != nullptr ? vocals::pluginOf (*track) : nullptr;

        if (vocal == nullptr)
            return reply (fail ("That vocal track no longer exists."));

        // A clip with its own voice: that voice's sounds.
        auto folder = vocal->getVoiceFolder();

        if (auto* midi = dynamic_cast<te::MidiClip*> (findClip (c["clipId"])); midi != nullptr && midi->getTrack() == track)
            folder = vocals::folderOfVoicePath (vocals::sungVoicePathOf (*midi, *vocal));

        const auto sounds = vocalEngine->describeSounds (folder, vocal->getLanguage());
        return reply (ok ({ { "kind", sounds["kind"] }, { "sounds", sounds["sounds"] } }));
    }

    if (type == "vocal.setLanguage")
    {
        auto* track = findTrack (c["trackId"]);
        auto* vocal = track != nullptr ? vocals::pluginOf (*track) : nullptr;

        if (vocal == nullptr)
            return reply (fail ("That vocal track no longer exists."));

        const auto language = vocal::languageCode (c["language"].toString());
        beginEdit (language == "en" ? "Sing in English" : language == "ja" ? "Sing in Japanese" : "Sing in Another Language");
        vocal->setLanguage (language, &undo());
        return reply (ok());
    }

    if (type == "vocal.setSpeaker")
    {
        auto* track = findTrack (c["trackId"]);
        auto* vocal = track != nullptr ? vocals::pluginOf (*track) : nullptr;

        if (vocal == nullptr)
            return reply (fail ("That vocal track no longer exists."));

        juce::String speaker;
        if (const auto why = vocalEngine->chooseColour (vocal->getVoiceFolder(), vocal->getLanguage(), c["speaker"].toString(), speaker); why.isNotEmpty())
            return reply (fail (why));

        beginEdit ("Choose Voice Colour");
        vocal->setSpeaker (speaker, &undo());
        return reply (ok());
    }

    if (type == "clip.setSpeaker")
    {
        // A clip in another colour than its track's gets a voice of its own: the same one.
        auto* clip = dynamic_cast<te::MidiClip*> (findClip (c["id"]));
        auto* track = clip != nullptr ? dynamic_cast<te::AudioTrack*> (clip->getTrack()) : nullptr;
        auto* vocal = track != nullptr ? vocals::pluginOf (*track) : nullptr;

        if (vocal == nullptr)
            return reply (fail ("That vocal clip no longer exists."));

        const auto path = vocals::sungVoicePathOf (*clip, *vocal);
        juce::String speaker;
        if (const auto why = vocalEngine->chooseColour (vocals::folderOfVoicePath (path), vocal->getLanguage(), c["speaker"].toString(), speaker); why.isNotEmpty())
            return reply (fail (why));

        beginEdit ("Choose Clip Voice Colour");
        vocals::setVoicePath (*clip, path, &undo());
        vocals::setSpeaker (*clip, speaker, &undo());
        return reply (ok());
    }

    if (type == "vocal.setVocodersFolder")
    {
        // The folder DiffSinger voices find their vocoders in (a Preferences setting).
        if (c["path"].isString() && juce::File::isAbsolutePath (c["path"].toString()))
            return reply (setVocodersFolder (juce::File (c["path"].toString()))); // scripted (tests)

        if (c["path"].isString() && c["path"].toString().isEmpty())
        {
            // Back to "not set" (tests put back what they found).
            daw.getSettings().removeValue ("vocodersFolder");
            vocalEngine->setVocodersFolder ({});
            triggerAsyncUpdate();
            return reply (ok ({ { "folder", juce::String() } }));
        }

        return chooseVocodersFolder (std::move (reply));
    }

    if (type == "vocal.vocodersFolder")
        return reply (ok ({ { "folder", daw.getSettings().getValue ("vocodersFolder") } }));

    if (type == "vocal.voices")
    {
        auto voices = listVoices();
        // Only those whose folder is still there (the page shows the others too, to find them again).
        if ((bool) c["usable"])
            voices.getArray()->removeIf ([] (const juce::var& v) { return ! juce::File (v["path"].toString()).isDirectory(); });
        return reply (ok ({ { "voices", voices } }));
    }

    if (type == "vocal.setVoice")
    {
        auto* track = findTrack (c["trackId"]);

        if (track == nullptr || vocals::pluginOf (*track) == nullptr)
            return reply (fail ("That vocal track no longer exists."));

        // The track may have been deleted while the dialog was open.
        return voiceFor (c, [this, trackId = c["trackId"]] (const juce::File& folder, bool picked)
        {
            auto* t = findTrack (trackId);
            return t != nullptr && vocals::pluginOf (*t) != nullptr ? setVoice (*t, folder, picked)
                                                                    : fail ("That vocal track no longer exists.");
        }, std::move (reply));
    }

    if (type == "clip.setVoice")
    {
        // A clip's own voice (a duet on one track), or (trackVoice) back to the track's.
        const auto findVocalClip = [this] (const juce::var& id) -> te::MidiClip*
        {
            auto* midi = dynamic_cast<te::MidiClip*> (findClip (id));
            auto* t = midi != nullptr ? dynamic_cast<te::AudioTrack*> (midi->getTrack()) : nullptr;
            return t != nullptr && vocals::pluginOf (*t) != nullptr ? midi : nullptr;
        };

        auto* clip = findVocalClip (c["id"]);

        if (clip == nullptr)
            return reply (fail ("That vocal clip no longer exists."));

        if ((bool) c["trackVoice"])
        {
            if (vocals::voicePathOf (*clip).isNotEmpty())
            {
                beginEdit ("Use Track's Voice");
                vocals::setVoicePath (*clip, {}, &undo());
            }

            return reply (ok());
        }

        return voiceFor (c, [this, findVocalClip, id = c["id"]] (const juce::File& folder, bool picked)
        {
            auto* midi = findVocalClip (id);
            return midi != nullptr ? setClipVoice (*midi, folder, picked) : fail ("That vocal clip no longer exists.");
        }, std::move (reply));
    }

    if (type == "track.add" && c["kind"].toString() == "folder")
    {
        // A new folder at the end, or holding "tracks" (ids, in the order they're listed), where
        // the first of them was.
        juce::Array<te::AudioTrack*> into;

        if (auto* ids = c["tracks"].getArray())
        {
            for (const auto& id : *ids)
            {
                auto* track = findTrack (id);

                if (track == nullptr)
                    return reply (fail ("That track no longer exists."));

                if (sends::isBus (*track))
                    return reply (fail ("Buses stay outside folders (a bus already gathers what's sent to it)."));

                into.addIfNotAlreadyThere (track);
            }
        }

        beginEdit ("Add Folder");
        const auto where = into.isEmpty() ? te::TrackInsertPoint::getEndOfTracks (edit)
                         : folders::folderOf (*into.getFirst()) != nullptr ? te::TrackInsertPoint (*folders::folderOf (*into.getFirst()), true)
                                                                           : te::TrackInsertPoint (*into.getFirst(), true);
        auto* folder = folders::create (edit, folders::nextName (edit), project->nextTrackColour(), where);

        if (folder == nullptr)
            return reply (fail ("Couldn't add a folder."));

        // Tracks that all play into one bus go on doing so, now through the folder.
        if (! into.isEmpty())
            if (const auto bus = outputs::savedBusOf (*into.getFirst()); std::all_of (into.begin(), into.end(), [&] (te::AudioTrack* t) { return outputs::busOf (*t) != nullptr && outputs::savedBusOf (*t) == bus; }))
                outputs::setSavedBus (*folder, bus, &edit.getUndoManager());

        for (auto* track : into)
            trackorder::move (edit, *track, nullptr, folder);

        return reply (ok ({ { "id", idOf (*folder) } }));
    }

    if (type == "track.add")
    {
        const auto instrument = c["kind"].toString() == "instrument";
        beginEdit (instrument ? "Add Instrument Track" : "Add Track");
        const auto colour = project->nextTrackColour();
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);

        if (track == nullptr)
            return reply (fail ("Couldn't add a track."));

        track->setColour (colour);

        if (instrument)
        {
            const auto presetId = c["preset"].toString();
            te::Plugin::Ptr plugin;
            juce::String externalName;

            if (c["plugin"].isString())
            {
                juce::String error;
                plugin = pluginLibrary.create (edit, c["plugin"].toString(), error);

                if (plugin == nullptr)
                {
                    edit.deleteTrack (track.get());
                    return reply (fail (error));
                }

                externalName = plugin->getName();
            }
            else
            {
                plugin = instruments::create (edit, presetId);
            }

            if (plugin == nullptr)
                return reply (fail ("Couldn't create the instrument."));

            instruments::setKind (*track, "instrument");
            instruments::appendUserPlugin (*track, plugin);

            juce::String name = externalName.isNotEmpty() ? externalName : juce::String ("Instrument");
            for (const auto& p : instruments::presets())
                if (presetId == p.id)
                    name = p.name;

            track->setName (name);
        }
        else
        {
            // The first number no audio track has: a name used twice would name two tracks' takes and stems alike.
            juce::StringArray taken;
            for (auto* other : te::getAudioTracks (edit))
                taken.add (other->getName().trim());

            int number = 1;
            while (taken.contains ("Audio " + juce::String (number), true))
                ++number;
            track->setName ("Audio " + juce::String (number));
        }

        return reply (ok ({ { "id", idOf (*track) } }));
    }

    // ---- Effects and the master channel --------------------------------------
    if (type == "plugins.list")
        return reply (ok ({ { "plugins", pluginLibrary.describeAll() }, { "scanning", pluginLibrary.isScanning() },
                            { "skipped", pluginLibrary.describeSkipped() } }));

    if (type == "plugins.addFolder")
    {
        chooser = std::make_unique<juce::FileChooser> ("Add a plugin folder", juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory));

        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this, reply] (const juce::FileChooser& fc)
        {
            const auto folder = fc.getResult();

            if (folder == juce::File())
                return reply (ok ({ { "cancelled", true } }));

            auto saved = juce::StringArray::fromTokens (daw.getSettings().getValue ("pluginFolders"), ";", {});
            saved.addIfNotAlreadyThere (folder.getFullPathName());
            daw.getSettings().setValue ("pluginFolders", saved.joinIntoString (";"));
            reply (ok ({ { "folder", folder.getFullPathName() } }));
        });
        return;
    }

    if (type == "plugins.forget")
    {
        // Removes a plugin from the list (e.g. one that was uninstalled); songs using it are untouched.
        if (const auto d = pluginLibrary.find (c["id"].toString()))
            daw.getEngine().getPluginManager().knownPluginList.removeType (*d);

        return reply (ok ({ { "plugins", pluginLibrary.describeAll() } }));
    }

    if (type == "plugins.folders")
    {
        juce::Array<juce::var> list;
        const auto defaults = PluginLibrary::defaultFolders();
        for (int i = 0; i < defaults.getNumPaths(); ++i)
            list.add (defaults[i].getFullPathName());
        for (const auto& f : juce::StringArray::fromTokens (daw.getSettings().getValue ("pluginFolders"), ";", {}))
            list.add (f);
        return reply (ok ({ { "folders", list } }));
    }

    if (type == "plugins.scan")
    {
        if (pluginLibrary.isScanning())
            return reply (fail ("A scan is already running."));

        auto folders = PluginLibrary::defaultFolders();

        // Folders the user added in the Plugins dialog.
        for (const auto& f : juce::StringArray::fromTokens (daw.getSettings().getValue ("pluginFolders"), ";", {}))
            if (juce::File::isAbsolutePath (f))
                folders.add (juce::File (f));

        if (auto* extra = c["folders"].getArray())
            for (const auto& f : *extra)
                if (juce::File::isAbsolutePath (f.toString()))
                    folders.add (juce::File (f.toString()));

        pluginLibrary.scan (folders,
                            [this] (const juce::String& name, float progress)
                            {
                                emit ("plugins.scanProgress", object ({ { "name", name }, { "progress", progress } }));
                            },
                            [this, reply] (int count, const std::vector<PluginLibrary::Skipped>& skippedNow)
                            {
                                // Files this scan gave up on (crashed or hung while being checked).
                                juce::Array<juce::var> newlySkipped;
                                for (const auto& skip : skippedNow)
                                    newlySkipped.add (object ({ { "file", skip.file },
                                                                { "name", juce::File::isAbsolutePath (skip.file) ? juce::File (skip.file).getFileNameWithoutExtension() : skip.file }, // an AU has an identifier
                                                                { "reason", skip.reason } }));

                                reply (ok ({ { "count", count }, { "plugins", pluginLibrary.describeAll() },
                                             { "skipped", pluginLibrary.describeSkipped() },
                                             { "newlySkipped", newlySkipped } }));
                            },
                            (bool) c["retrySkipped"]);
        return;
    }

    if (type == "plugins.unskip")
    {
        // Takes a file off the skipped list without checking it (tests clean up with this).
        daw.getEngine().getPluginManager().knownPluginList.removeFromBlacklist (c["file"].toString());
        return reply (ok ({ { "skipped", pluginLibrary.describeSkipped() } }));
    }

    if (type == "plugins.cancelScan")
    {
        pluginLibrary.cancelScan();
        return reply (ok());
    }

    if (type == "plugin.add")
    {
        te::Plugin::Ptr plugin;

        if (c["plugin"].isString())
        {
            juce::String error;
            plugin = pluginLibrary.create (edit, c["plugin"].toString(), error);

            if (plugin == nullptr)
                return reply (fail (error));
        }
        else
        {
            plugin = effects::create (edit, c["effect"].toString());

            if (plugin == nullptr)
                return reply (fail ("Unknown effect: " + c["effect"].toString()));
        }

        if (effects::isMidi (*plugin))
        {
            auto* track = c["target"].toString() == "master" ? nullptr : findTrack (c["target"]);
            const auto has = track != nullptr ? instruments::userPlugins (*track) : juce::Array<te::Plugin*>();
            if (std::none_of (has.begin(), has.end(), [] (te::Plugin* p) { return p->isSynth(); }))
                return reply (fail (effects::nameOf (*plugin) + " works on an instrument's notes. Add it to an instrument track."));
        }

        beginEdit ("Add " + effects::nameOf (*plugin));

        if (c["target"].toString() == "master")
        {
            auto& list = edit.getMasterPluginList();
            list.insertPlugin (plugin, list.size(), nullptr);
        }
        else if (auto* track = findTrack (c["target"]))
        {
            instruments::appendUserPlugin (*track, plugin);
            if (effects::isMidi (*plugin))
                effects::letGoOfNotes (*track);
        }
        else
        {
            return reply (fail ("That track no longer exists."));
        }

        return reply (ok ({ { "id", plugin->itemID.toString() } }));
    }

    if (type.startsWith ("plugin."))
    {
        auto* plugin = findPlugin (c["id"]);

        if (plugin == nullptr)
            return reply (fail ("That effect no longer exists."));

        const auto name = effects::nameOf (*plugin);

        if (auto* drums = dynamic_cast<DrumSampler*> (plugin); drums != nullptr && padCommand (*drums, type, c, reply))
            return;
        if (auto* sampler = dynamic_cast<Sampler*> (plugin); sampler != nullptr && soundCommand (*sampler, type, c, reply))
            return;

        if (type == "plugin.openEditor")
        {
            if (! pluginWindows.open (*plugin))
                return reply (fail (name + " has no window of its own."));

            return reply (ok());
        }

        if (type == "plugin.reload")
        {
            auto* external = dynamic_cast<te::ExternalPlugin*> (plugin);
            auto* isolated = external != nullptr ? dynamic_cast<isolation::IsolatedPlugin*> (external->getAudioPluginInstance()) : nullptr;

            if (isolated == nullptr || ! isolated->hasCrashed())
                return reply (ok());

            if (const auto result = isolated->restart(); result.failed())
                return reply (fail (result.getErrorMessage()));

            edit.restartPlayback();
            triggerAsyncUpdate();
            return reply (ok());
        }

        if (type == "plugin.setInside")
        {
            // The "Run inside Label" switch: for every copy of this plugin, in every song.
            auto* external = dynamic_cast<te::ExternalPlugin*> (plugin);

            if (external == nullptr)
                return reply (fail (name + " is part of Label."));

            const auto pluginId = isolation::switchKey (external->desc);
            daw.setRunsInsideLabel (pluginId, (bool) c["inside"]);

            // Reloaded the new way, keeping their settings: switching a plugin's processing off
            // and on again makes Tracktion delete its instance and create a new one (through
            // isolation::install's hook, which now decides the other way). Not an undo step.
            // processingChanged() is called after each change because Tracktion's own call can
            // run before its cached flag has caught up (then it deleted the instance for good).
            for (auto* p : te::getAllPlugins (edit, false))
            {
                if (auto* e = dynamic_cast<te::ExternalPlugin*> (p); e != nullptr && isolation::switchKey (e->desc) == pluginId)
                {
                    e->flushPluginStateToValueTree();
                    e->state.setProperty (te::IDs::process, false, nullptr);
                    e->processingChanged();
                    e->state.setProperty (te::IDs::process, true, nullptr);
                    e->processingChanged();
                }
            }

            edit.restartPlayback();

            triggerAsyncUpdate();
            return reply (ok());
        }

        if (type == "plugin.remove")
        {
            beginEdit ("Remove " + name);
            auto* owner = effects::isMidi (*plugin) ? dynamic_cast<te::AudioTrack*> (plugin->getOwnerTrack()) : nullptr;
            plugin->deleteFromParent();
            if (owner != nullptr)
                effects::letGoOfNotes (*owner);
            return reply (ok());
        }

        if (type == "plugin.setKey")
        {
            // { id, source: a track's or bus's id, or null }: the track that drives it.
            if (! sidechain::hasKey (*plugin))
                return reply (fail (name + " has no sidechain input."));

            te::AudioTrack* source = nullptr;

            if (! c["source"].isVoid() && ! c["source"].toString().isEmpty())
                if ((source = findTrack (c["source"])) == nullptr)
                    return reply (fail ("Only a track or bus can be a sidechain key."));

            beginEdit (source != nullptr ? name + " Key: " + source->getName() : name + " Key: None");

            if (! sidechain::setKey (*plugin, source))
                return reply (fail (source->getName() + " can't drive " + name + ": its sound reaches this track's effects."));

            return reply (ok());
        }

        if (type == "plugin.move")
        {
            // { id, target (a track or bus id), index (among its effects slots, as listed),
            //   copy? }: a drag in the mixer, within a strip or onto another (Alt: a copy).
            auto* dest = findTrack (c["target"]);

            if (dest == nullptr)
                return reply (fail ("That track no longer exists."));

            if (plugin->isSynth() || dynamic_cast<VocalPlugin*> (plugin) != nullptr)
                return reply (fail (name + " is the track's sound: it stays first."));

            if (! instruments::isMovableEffect (*plugin))
                return reply (fail ("Only a track's or bus's effects can be moved."));

            const auto copy = (bool) c["copy"];
            beginEdit ((copy ? "Copy " : "Move ") + name);
            auto* placed = instruments::placeUserPlugin (*plugin, *dest, (int) number (c["index"], 0.0), copy);

            if (placed == nullptr)
                return reply (fail ("Label couldn't copy " + name + "."));

            return reply (ok ({ { "id", placed->itemID.toString() } }));
        }

        // Presets (mixing step 2b): { id } lists them; savePreset { id, name, overwrite? };
        // loadPreset { id, name, builtIn? } (one undo step; builtIn: Label's own, daw/BuiltInPresets);
        // deletePreset { id, name }.
        if (type == "plugin.presets")
            return reply (ok ({ { "presets", juce::var (presets::list (*plugin)) }, { "builtIn", juce::var (presets::builtInNames (*plugin)) } }));

        if (type == "plugin.savePreset")
        {
            const auto result = presets::save (*plugin, c["name"].toString(), (bool) c["overwrite"]);
            return reply (result.wasOk() ? ok() : fail (result.getErrorMessage()));
        }

        if (type == "plugin.deletePreset")
        {
            const auto result = presets::remove (*plugin, c["name"].toString());
            return reply (result.wasOk() ? ok() : fail (result.getErrorMessage()));
        }

        if (type == "plugin.loadPreset")
        {
            // One that comes with Label: its values, set as several knobs turned at once.
            if ((bool) c["builtIn"])
            {
                juce::Array<juce::var> values;
                for (const auto& [param, value] : presets::builtInValues (*plugin, c["name"].toString()))
                    values.add (object ({ { "param", param }, { "value", value } }));

                if (values.isEmpty())
                    return reply (fail ("There's no preset named " + c["name"].toString() + " for " + name + "."));

                return reply (setParameters (*plugin, object ({ { "values", values } }), "Load Preset " + c["name"].toString()));
            }

            const auto settings = presets::load (*plugin, c["name"].toString());

            if (! settings.isValid())
                return reply (fail ("There's no preset named " + c["name"].toString() + " for " + name + "."));

            if (! presets::hasSettings (*plugin, settings))
                return reply (fail ("The preset " + c["name"].toString() + " holds no settings for " + name + "."));

            changeSettings (*plugin, settings, "Load Preset " + c["name"].toString());
            return reply (ok());
        }

        // A/B compare { id }: the first switch makes B a copy of A; then each switch swaps
        // them (one undo step each). Editing changes the side that's playing.
        if (type == "plugin.compare")
        {
            const auto now = presets::settingsOf (*plugin);

            if (! presets::hasSettings (*plugin, now))
                return reply (fail (name + " has no settings of its own to compare."));

            const auto found = compares.find (plugin->itemID);
            Compare next;
            const auto other = found != compares.end() && found->second.other.isValid() ? found->second.other : now.createCopy();
            next.other = now;
            next.onB = found == compares.end() || ! found->second.onB;
            changeSettings (*plugin, other, next.onB ? "Compare B" : "Compare A", next);
            return reply (ok ({ { "compare", next.onB ? "B" : "A" } }));
        }

        if (type == "plugin.setEnabled")
        {
            beginEdit ((bool) c["on"] ? "Turn On " + name : "Bypass " + name);
            plugin->setEnabled ((bool) c["on"]);
            if (auto* owner = dynamic_cast<te::AudioTrack*> (plugin->getOwnerTrack()); owner != nullptr && effects::isMidi (*plugin))
                effects::letGoOfNotes (*owner);
            return reply (ok());
        }

        if (type == "plugin.setSynth")
        {
            // { id, key, value }: a choice of the built-in synth's (daw/SynthSound).
            beginEdit ("Change " + name);
            if (const auto problem = synth::set (*plugin, c["key"].toString(), c["value"]); problem.isNotEmpty())
                return reply (fail (problem));

            triggerAsyncUpdate();
            return reply (ok());
        }

        if (type == "plugin.setParam")
        {
            // A knob drag sends "start", then "update"s, then "end": one undo step for the gesture.
            auto param = plugin->getAutomatableParameterByID (c["param"].toString());

            if (param == nullptr)
                return reply (fail ("Unknown parameter: " + c["param"].toString()));

            setParameter (*param, (float) number (c["value"], 0.0), plugin->itemID.toString() + "/" + param->paramID,
                          c["gesture"].toString(), "Change " + name);
            return reply (ok());
        }

        if (type == "plugin.setParams")
            return reply (setParameters (*plugin, c, "Change " + name));

        if (type == "plugin.params")
            return reply (parametersOf (*plugin, c));

        if (type == "plugin.setShown")
        {
            auto param = plugin->getAutomatableParameterByID (c["param"].toString());
            if (param == nullptr)
                return reply (fail ("Unknown parameter: " + c["param"].toString()));

            const auto range = param->getValueRange();
            const auto toValue = [range] (float along) { return range.getStart() + along * range.getLength(); };
            const auto started = juce::Time::getMillisecondCounter();
            const auto found = valuesearch::find ([&] (float along) { return shownAt (*param, toValue (along)); }, c["shown"].toString(),
                                                  stepsOf (*plugin, *param),
                                                  [started] { return juce::Time::getMillisecondCounter() - started > slowPluginMs; });
            if (! found.ok)
                return reply (fail (found.error));

            setParameter (*param, toValue (found.value), plugin->itemID.toString() + "/" + param->paramID, {}, "Change " + name);
            return reply (ok ({ { "value", toValue (found.value) }, { "shown", found.shown }, { "automated", automation::isAutomated (*param) } }));
        }
    }

    if (type == "master.setVolume")
    {
        if (auto mv = edit.getMasterVolumePlugin())
        {
            setParameter (*mv->volParam, te::decibelsToVolumeFaderPosition ((float) juce::jlimit (-100.0, 12.0, number (c["db"], 0.0))),
                          "master/volume", c["gesture"].toString(), "Master Volume");
        }

        return reply (ok());
    }

    // Several selected faders dragged as one (mixing step 4): one undo step for the drag.
    if (type == "mixer.moveFaders")
        return reply (moveFaders (c));

    if (type.startsWith ("track.") || type.startsWith ("folder."))
        if (auto result = folderCommand (type, c))
            return reply (*result);

    if (type.startsWith ("folder."))
        return reply (fail ("That folder no longer exists."));

    if (type == "track.setPan")
    {
        auto* track = findTrack (c["id"]);

        if (track == nullptr)
            return reply (fail ("That track no longer exists."));

        if (auto* vp = track->getVolumePlugin())
        {
            auto pan = (float) juce::jlimit (-1.0, 1.0, number (c["pan"], 0.0));
            setParameter (*vp->panParam, std::abs (pan) < 0.005f ? 0.0f : pan, idOf (*track) + "/pan", c["gesture"].toString(), "Pan");
        }

        return reply (ok());
    }

    // ---- MIDI control (daw/MidiControl) ----------------------------------------
    // learn: { key }: the next knob or fader moved on a keyboard moves this parameter from then on;
    // no key: never mind. forget: { key }: nothing moves it any more.
    if (type == "midiControl.learn" || type == "midiControl.forget")
    {
        const auto key = c["key"].toString();
        const auto learn = type == "midiControl.learn";

        if ((key.isNotEmpty() || ! learn) && automation::find (edit, key) == nullptr)
            return reply (fail ("A MIDI control can't move that."));

        if (learn)
        {
            midiCapture.takeControllers(); // moved before asking: not the answer
            learningKey = key;
            triggerAsyncUpdate();
            return reply (ok());
        }

        beginEdit ("Forget MIDI Control");
        midicontrol::link (edit, key, std::nullopt, &undo());
        return reply (ok());
    }

    // ---- Automation ----------------------------------------------------------
    if (type == "automation.setPoints")
    {
        auto* param = automation::find (edit, c["key"].toString());

        if (param == nullptr)
            return reply (fail ("That parameter no longer exists."));

        beginEdit (c["action"].isString() ? c["action"].toString() : juce::String ("Edit Automation"));

        if (! automation::setPoints (*param, c["points"], &undo()))
            return reply (fail ("Those automation points aren't valid."));

        return reply (ok());
    }

    if (type == "automation.show")
    {
        auto* param = automation::find (edit, c["key"].toString());

        // The master's lanes (trackId "master").
        if (c["trackId"].toString() == "master")
        {
            if (param == nullptr || ! automation::isMasterParameter (edit, *param))
                return reply (fail ("That parameter no longer exists."));

            automation::setMasterShown (edit, c["key"].toString(), (bool) c["on"], c["replace"].toString());
            return reply (ok());
        }

        // A folder's lanes (its volume and pan).
        if (auto* folder = findFolder (c["trackId"]))
        {
            if (param == nullptr || ! automation::folderParameters (*folder).contains (param))
                return reply (fail ("That parameter no longer exists."));

            automation::setShown (*folder, c["key"].toString(), (bool) c["on"], c["replace"].toString());
            return reply (ok());
        }

        auto* track = findTrack (c["trackId"]);
        auto key = c["key"].toString();

        // "<track id>/trim": the Trim lane of a track that has no input stage yet; opening it makes
        // one (at 0 dB, its own undo step) so the lane has a parameter to draw.
        if (track != nullptr && param == nullptr && (bool) c["on"] && key == idOf (*track) + "/trim")
        {
            beginEdit ("Add Trim Lane");
            if (auto* input = channel::ensureInput (*track))
            {
                param = input->trimParam.get();
                key = automation::keyOf (*param);
            }
        }

        if (track == nullptr || param == nullptr || param->getTrack() != track)
            return reply (fail ("That parameter no longer exists."));

        automation::setShown (*track, key, (bool) c["on"], c["replace"].toString());
        return reply (ok());
    }

    if (type == "automation.setMode")
    {
        auto* track = findTrack (c["trackId"]);
        const auto mode = automation::modeFromString (c["mode"].toString());

        if (track == nullptr)
            return reply (fail ("That track no longer exists."));

        if (! mode.has_value())
            return reply (fail ("Unknown automation mode: " + c["mode"].toString()));

        automation::setMode (*track, *mode);
        return reply (ok());
    }

    if (type == "track.audition")
    {
        // Plays a note through the track's instrument (piano-roll feedback). Not an edit: no undo.
        auto* track = findTrack (c["id"]);

        if (track == nullptr)
            return reply (fail ("That track no longer exists."));

        const auto pitch = juce::jlimit (0, 127, (int) c["pitch"]);
        const auto velocity = (juce::uint8) juce::jlimit (1, 127, (int) number (c["velocity"], 100.0));
        const auto durationMs = juce::jlimit (30, 2000, (int) number (c["durationMs"], 250.0));

        // A vocal track sings the note (its lyric) instead.
        if (auto* vocal = vocals::pluginOf (*track))
        {
            // The clip being edited may have its own voice.
            auto folder = vocal->getVoiceFolder();
            auto speaker = vocal->getSpeaker();

            if (auto* midi = dynamic_cast<te::MidiClip*> (findClip (c["clipId"])); midi != nullptr && midi->getTrack() == track)
            {
                folder = vocals::folderOfVoicePath (vocals::sungVoicePathOf (*midi, *vocal));
                speaker = vocals::sungSpeakerOf (*midi, *vocal);
            }

            if (folder == juce::File())
                return reply (fail ("Choose a voice for this track first."));

            // The note as the track sings it: English on a UTAU bank becomes its sounds, a
            // DiffSinger voice sings it in the voice helper (a tone stands in while it does:
            // TrackRenderer::audition, Vocal Pro step 5).
            const auto lyric = c["lyric"].toString().trim();
            auto notes = vocal::auditionPhrase (pitch, lyric.isNotEmpty() ? lyric : juce::String (vocals::defaultLyric), durationMs / 1000.0);
            juce::String error;
            auto singer = vocal::singerFor (*vocalEngine, folder, vocal->getLanguage(), notes, error, speaker);

            if (singer == nullptr)
                return reply (fail (error.isNotEmpty() ? error : juce::String ("Choose a voice for this track first.")));

            vocal->getRenderer().audition (std::move (singer), std::move (notes));
            return reply (ok());
        }

        track->injectLiveMidiMessage (juce::MidiMessage::noteOn (1, pitch, velocity), auditionSource);

        // Weak reference (Tracktion supports them via Selectable): the track may be deleted meanwhile.
        juce::Timer::callAfterDelay (durationMs, [safe = juce::WeakReference<te::Selectable> (track), pitch, source = auditionSource]
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (safe.get()))
                t->injectLiveMidiMessage (juce::MidiMessage::noteOff (1, pitch), source);
        });

        return reply (ok());
    }

    if (type == "clip.addMidi")
    {
        auto* track = findTrack (c["trackId"]);

        if (track == nullptr)
            return reply (fail ("That track no longer exists."));

        if (sends::isBus (*track))
            return reply (fail ("Buses hold effects, not clips."));

        const auto start = seconds (c["start"]);
        const auto length = tracktion::TimeDuration::fromSeconds (juce::jmax (0.05, number (c["length"], 2.0)));

        beginEdit ("Add MIDI Clip");

        // Named after its track (Bass, Vocal 1), so the timeline reads like the track list.
        if (auto clip = track->insertMIDIClip (track->getName(), { start, start + length }, nullptr))
            return reply (ok ({ { "id", idOf (*clip) } }));

        return reply (fail ("Couldn't create the clip."));
    }

    if (type.startsWith ("track."))
    {
        auto* track = findTrack (c["id"]);

        if (track == nullptr)
            return reply (fail ("That track no longer exists."));

        if (type == "track.delete")
        {
            beginEdit ("Delete Track");

            // A deleted bus takes the sends feeding it along, and a deleted track the keys it
            // drives (one undo step brings them all back).
            if (const auto bus = sends::busNumberOf (*track); bus >= 0)
            {
                sends::removeSendsTo (edit, bus);
                outputs::forgetBus (edit, bus); // its tracks play into the master again
            }

            sidechain::forgetSource (*track);
            edit.deleteTrack (track);
            return reply (ok());
        }
        // A copy right below it, with its clips, sounds, mix and automation (daw/TrackCopy).
        if (type == "track.duplicate")
        {
            // Refused before the undo step starts.
            if (sends::isBus (*track))
                return reply (fail ("A bus can't be duplicated (each bus has its own number in the song)."));

            beginEdit ("Duplicate Track");
            juce::String error;
            auto* copy = trackcopy::duplicate (*track, error);
            pitchEditsChanged = true; // its clips with pitch edits play their corrected copies (one being compared had its recording)
            return reply (copy != nullptr ? ok ({ { "id", idOf (*copy) } }) : fail (error));
        }

        // { parts: [id, ...] }: backing parts of a vocal track, each on a new track below it (daw/Harmony).
        if (type == "track.addHarmony")
        {
            if (! vocals::isVocal (*track))
                return reply (fail (track->getName() + " isn't a vocal track."));

            std::vector<harmony::Part> wanted;
            if (const auto* ids = c["parts"].getArray())
                for (const auto& part : harmony::parts()) // in the order they're offered, each once
                    if (ids->contains (juce::var (part.id)))
                        wanted.push_back (part);
            if (wanted.empty())
                return reply (fail ("Choose at least one part to add."));

            const auto hasNotes = [&]
            {
                for (auto* clip : track->getClips())
                    if (auto* midi = dynamic_cast<te::MidiClip*> (clip); midi != nullptr && ! midi->getSequence().getNotes().isEmpty())
                        return true;
                return false;
            };
            const auto key = harmony::keyFor (edit);
            if (! hasNotes() || ! key.has_value())
                return reply (fail (track->getName() + " has no notes to harmonise."));

            beginEdit ("Add Harmony");
            juce::Array<juce::var> added;
            for (auto part = wanted.rbegin(); part != wanted.rend(); ++part) // each goes right below the lead
            {
                juce::String error;
                auto* copy = harmony::add (*track, *part, key->key, error);
                if (copy == nullptr)
                    return reply (fail (error));
                added.insert (0, idOf (*copy));
            }
            const auto usesKey = std::any_of (wanted.begin(), wanted.end(), harmony::needsKey);
            return reply (ok ({ { "ids", added }, { "root", key->key.tonic }, { "scale", key->key.kind == "harmonic minor" ? "Harmonic minor" : key->key.minor ? "Minor" : "Major" },
                                { "guessed", key->guessed }, { "usesKey", usesKey } }));
        }

        if (type == "track.rename")      { beginEdit ("Rename Track"); track->setName (c["name"].toString().trim().substring (0, 100)); return reply (ok()); }

        // Another sound for an instrument track: a built-in one or an installed plugin.
        if (type == "track.setInstrument")
        {
            if (instruments::kindOf (*track) != "instrument")
                return reply (fail (track->getName() + " isn't an instrument track."));

            juce::String error = "There is no such instrument.", name;
            te::Plugin::Ptr plugin;

            if (c["plugin"].isString())
            {
                if ((plugin = pluginLibrary.create (edit, c["plugin"].toString(), error)) != nullptr)
                    name = plugin->getName();
            }
            else
            {
                for (const auto& p : instruments::presets())
                    if (c["preset"].toString() == p.id)
                    {
                        plugin = instruments::create (edit, p.id);
                        name = p.name;
                    }
            }

            if (plugin == nullptr)
                return reply (fail (error));

            beginEdit ("Change Sound");
            instruments::replace (*track, plugin, name);
            return reply (ok());
        }

        // Track order and colour (arranging step 4). "before": the track it goes in front of, or
        // "" for the end. The mixer and the saved song follow the same order.
        if (type == "track.move")
        {
            // "before": a track or folder; "into": a folder (to its end, when there's no "before").
            te::Track* before = nullptr;
            te::FolderTrack* into = nullptr;

            if (c["before"].toString().isNotEmpty() && (before = te::findTrackForID (edit, te::EditItemID::fromVar (c["before"]))) == nullptr)
                return reply (fail ("That track no longer exists."));

            if (c["into"].toString().isNotEmpty() && (into = findFolder (c["into"])) == nullptr)
                return reply (fail ("That folder no longer exists."));

            if (const auto problem = trackorder::problemWith (edit, *track, before, into); problem.isNotEmpty())
                return reply (fail (problem));

            beginEdit ("Move Track");
            trackorder::move (edit, *track, before, into);

            return reply (ok());
        }

        if (type == "track.setColour")
        {
            // Checked first, so a refused colour doesn't end the gesture in progress.
            if (! trackorder::parseColour (c["colour"].toString()))
                return reply (fail ("A track colour is #rrggbb."));

            beginEdit ("Change Track Colour");

            if (const auto problem = trackorder::setColour (*track, c["colour"].toString()); problem.isNotEmpty())
                return reply (fail (problem));

            return reply (ok());
        }
        if (type == "track.setMute")     { beginEdit ("Mute"); track->setMute ((bool) c["on"]); return reply (ok()); }
        if (type == "track.setArm")      return reply (armTrack (*track, (bool) c["on"]));

        if (type == "track.setInput")
        {
            if (instruments::kindOf (*track) != "audio")
                return reply (fail ("Only audio tracks record for now."));

            beginEdit ("Choose Input");

            if (! recording::setInput (*track, c["input"].toString()))
                return reply (fail ("That input isn't available. Check Settings."));

            return reply (ok());
        }

        if (type == "track.setMonitor")
        {
            recording::setMonitoring (*track, (bool) c["on"]);
            triggerAsyncUpdate();
            return reply (ok());
        }

        if (type == "track.setSolo")     { beginEdit ("Solo"); sends::setSolo (*track, (bool) c["on"]); return reply (ok()); }

        if (type == "track.setVolume")
        {
            if (auto* vp = track->getVolumePlugin())
            {
                // Without a gesture (the arrange view's slider sends once on release) it's its own step.
                setParameter (*vp->volParam, te::decibelsToVolumeFaderPosition ((float) juce::jlimit (-100.0, 12.0, number (c["db"], 0.0))),
                              idOf (*track) + "/volume", c["gesture"].toString(),
                              "Track Volume");
            }

            return reply (ok());
        }

        // Bounce in place (mixing step 8, daw/Bounce): the track's sound before its fader, on a new
        // audio track below it, which keeps its fader, pan and sends; the track is muted. The
        // render runs in the background (as an export does); the new track is one undo step.
        if (type == "track.bounce")
        {
            if (const auto problem = bounce::problemWith (*track); problem.isNotEmpty())
                return reply (fail (problem));

            // A render plays what the mix plays: a muted track, or one silenced by another's solo,
            // would bounce silence.
            if (track->isMuted (true) || (edit.areAnyTracksSolo() && ! track->shouldBePlayed()))
                return reply (fail ("That track is muted, or another track is soloed: it would bounce silence."));

            if (isExporting() || bouncing)
                return reply (fail ("An export or a bounce is already running."));

            const auto range = bounce::rangeOf (*track);
            const auto sampleRate = juce::jlimit (44100.0, 192000.0, edit.engine.getDeviceManager().getSampleRate());
            auto folder = project->getAudioFolder();
            if (const auto problem = safewrite::roomProblem (folder, range.getLength(), sampleRate); problem.isNotEmpty())
                return reply (fail (problem));

            stopTransport();
            bouncing = true;

            folder.createDirectory();
            const auto target = folder.getNonexistentChildFile (juce::File::createLegalFileName (track->getName() + " Bounce"), ".wav", false);

            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.tailSeconds = 0.0;
            settings.sampleRate = sampleRate;
            settings.range = range;
            settings.track = track->itemID;

            return startExport (settings, target, [this, reply, id = idOf (*track), target, start = range.getStart(), song = songSerial] (juce::var result)
            {
                bouncing = false;

                if (project == nullptr || songSerial != song)
                    return reply (fail ("The song was closed before the bounce finished."));

                if (! (bool) result["ok"])
                {
                    target.deleteFile();
                    return reply (result);
                }

                auto* from = findTrack (id);
                if (from == nullptr)
                {
                    target.deleteFile();
                    return reply (fail ("The track was deleted while it was bounced."));
                }

                beginEdit ("Bounce in Place");
                auto* bounced = bounce::addTrack (*from, target, start, &undo());
                if (bounced == nullptr)
                {
                    target.deleteFile();
                    return reply (fail ("Couldn't add the bounced track."));
                }

                reply (ok ({ { "id", idOf (*bounced) }, { "path", target.getFullPathName() } }));
            });
        }

        // Freeze (mixing step 8, daw/Freeze): the track's sound before its fader, rendered as a
        // bounce is, then played in place of its clips, instrument, input stage and effects.
        // The render runs in the background; freezing is one undo step, and so is unfreezing.
        if (type == "track.freeze")
        {
            wake (*track);
            if (const auto problem = freeze::problemWith (*track); problem.isNotEmpty())
                return reply (fail (problem));

            if (track->isMuted (true) || (edit.areAnyTracksSolo() && ! track->shouldBePlayed()))
                return reply (fail ("That track is muted, or another track is soloed: it would freeze silence."));

            if (isExporting() || bouncing)
                return reply (fail ("An export, bounce or freeze is already running."));

            const auto range = bounce::rangeOf (*track);
            const auto sampleRate = juce::jlimit (44100.0, 192000.0, edit.engine.getDeviceManager().getSampleRate());
            auto folder = freeze::folderIn (project->getBundle());
            if (const auto problem = safewrite::roomProblem (folder, range.getLength(), sampleRate); problem.isNotEmpty())
                return reply (fail (problem));

            stopTransport();
            bouncing = true;
            freezing = track->itemID;
            refreshTrack (track->itemID); // "freezing" shows (it isn't in the edit's tree)

            folder.createDirectory();
            // A new name each time: Tracktion keeps a file's audio by its path.
            const auto target = folder.getNonexistentChildFile (juce::File::createLegalFileName (track->getName() + " Freeze"), ".wav", false);

            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.tailSeconds = 0.0;
            settings.sampleRate = sampleRate;
            settings.range = range;
            settings.track = track->itemID;

            return startExport (settings, target, [this, reply, id = idOf (*track), target, start = range.getStart(), song = songSerial] (juce::var result)
            {
                bouncing = false;
                if (freezing.has_value())
                    refreshTrack (*std::exchange (freezing, std::nullopt));

                if (project == nullptr || songSerial != song)
                    return reply (fail ("The song was closed before the freeze finished."));

                if (! (bool) result["ok"])
                {
                    target.deleteFile();
                    return reply (result);
                }

                auto* frozen = findTrack (id);
                if (frozen == nullptr)
                {
                    target.deleteFile();
                    return reply (fail ("The track was deleted while it was frozen."));
                }

                if (const auto problem = freeze::problemWith (*frozen); problem.isNotEmpty())
                {
                    target.deleteFile();
                    return reply (fail (problem));
                }

                beginEdit ("Freeze " + frozen->getName());
                freeze::freeze (*frozen, target, start, &undo()); // its plugins' windows close (closeOrphans)

                // It can't record while frozen.
                if (! midiinput::takesMidi (*frozen) && recording::isArmed (*frozen))
                    (void) armTrack (*frozen, false);
                midiArmed.removeFirstMatchingValue (frozen->itemID);
                syncMidiInput (false);
                reply (ok ({ { "path", target.getFullPathName() } }));
            });
        }

        if (type == "track.rest")
            return reply (restNow (*track));

        // The moon clicked: live, and it stays so.
        if (type == "track.wake")
        {
            wake (*track);
            keptLive.insert (idOf (*track));
            return reply (ok());
        }

        if (type == "track.unfreeze")
        {
            if (! freeze::isFrozen (*track))
                return reply (ok());

            beginEdit ("Unfreeze " + track->getName());
            freeze::unfreeze (*track, &undo());
            return reply (ok());
        }

        // Input trim and phase invert (mixing step 1, daw/Channel).
        if (type == "track.setTrim")
        {
            const auto control = idOf (*track) + "/trim";
            const auto gesture = c["gesture"].toString();
            const auto db = (float) juce::jlimit ((double) ChannelInputPlugin::minTrimDb, (double) ChannelInputPlugin::maxTrimDb, number (c["db"], 0.0));

            if (channel::inputOf (*track) == nullptr)
            {
                const auto writing = transport.isPlaying() && automation::modeOf (*track) != te::AutomationMode::read;

                if (! writing)
                {
                    // Nothing to change yet (a click on the knob at 0 dB): no input stage.
                    if (std::abs (db) < 0.001f)
                        return reply (ok());

                    // The first trim makes the track's input stage already at the value, in one
                    // undo step (redo brings it back with the value). A drag joins that step.
                    beginEdit ("Track Trim");
                    channel::ensureInput (*track, db);
                    activeGesture = control;
                    return reply (ok());
                }

                // Recording automation: the input stage is its own step, then the move goes to
                // Tracktion as any held control's does (its gesture as sent).
                beginEdit ("Track Trim");
                channel::ensureInput (*track);
                activeGesture.clear();
            }

            if (auto* input = channel::inputOf (*track))
                setParameter (*input->trimParam, db, control, gesture, "Track Trim");

            return reply (ok());
        }

        if (type == "track.setInvert")
        {
            const auto on = (bool) c["on"];
            beginEdit (on ? "Invert Phase" : "Phase Back to Normal");
            channel::setInverted (*track, on, &undo());
            return reply (ok());
        }
    }

    // ---- Clips -------------------------------------------------------------
    if (type == "clip.paste")
    {
        if (clipboard.empty())
            return reply (fail ("Copy a clip first."));

        // Target for the group's top track: the given track, else where it was copied from,
        // else the first track, else a new one. The other clips keep their tracks below it.
        auto tracks = clipTracks();
        auto* target = findClipTrack (c["trackId"]);

        if (target == nullptr)
            target = findClipTrack (clipboard.front().trackId);

        if (target == nullptr && ! tracks.isEmpty())
            target = tracks.getFirst();

        beginEdit (clipboard.size() > 1 ? "Paste Clips" : "Paste Clip");

        if (target == nullptr)
        {
            const auto colour = project->nextTrackColour();

            if (auto newTrack = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr))
            {
                newTrack->setName ("Audio 1");
                newTrack->setColour (colour);
                target = newTrack.get();
                tracks.add (target);
            }
        }

        if (target == nullptr)
            return reply (fail ("Couldn't create a track to paste into."));

        const auto playhead = juce::jmax (0.0, number (c["start"], transport.getPosition().inSeconds()));
        // "exact": where the user pointed, even if that's where the last paste went.
        const auto at = ! (bool) c["exact"] && pasteNext.has_value() && std::abs (playhead - pasteMarker) < 0.005 ? *pasteNext : playhead;
        const auto top = tracks.indexOf (target);
        const auto trackFor = [&] (const ClipboardItem& item) { return tracks[juce::jlimit (0, tracks.size() - 1, top + item.trackOffset)]; };
        juce::Array<juce::var> ids;

        // A group's lower clips land on the tracks below the target: none may be frozen.
        for (const auto& item : clipboard)
            if (auto* track = trackFor (item); track != nullptr && isLocked (*track))
                return reply (fail (freeze::lockedMessage (*track)));

        // Where each goes: the group keeps its beats.
        const auto startOf = [&] (const ClipboardItem& item)
        {
            const auto& tempo = edit.tempoSequence;
            return item.offset <= 0 ? at : tempo.toTime (tempo.toBeats (seconds (at)) + tracktion::BeatDuration::fromBeats (item.offset)).inSeconds();
        };
        const auto endOf = [&] (const ClipboardItem& item) { return clipmove::endOf (edit, startOf (item), item.size, item.length); };
        auto groupEnd = at;
        for (const auto& item : clipboard)
            groupEnd = juce::jmax (groupEnd, endOf (item));

        // Ripple: the paste goes in as an insert. On each track it lands on, what starts at or
        // after it moves later by the group's length first (so the tracks stay lined up). A cut
        // pasted back where it was reopens exactly the gaps the cut closed instead, so the song
        // comes back as it was (clips between the cut ones included).
        std::vector<ripple::Span> opened;
        if (ripple::isOn (edit))
        {
            const auto restoring = clipboardCutFrom.has_value() && std::abs (at - *clipboardCutFrom) < 0.005;
            for (const auto& item : clipboard)
                opened.push_back (restoring ? ripple::Span { trackFor (item), startOf (item), endOf (item) }
                                            : ripple::Span { trackFor (item), at, groupEnd });
            ripple::openGaps (opened, &undo());
        }

        for (const auto& item : clipboard)
        {
            auto* track = trackFor (item);

            if (item.folder.isValid())
            {
                auto folder = takes::fromState (item.folder);
                folder.id = takes::newId (edit);
                folder = takes::shifted (folder, startOf (item) - folder.start);
                adoptFolderAudio (folder);
                takes::store (*track, folder, &undo());
                ids.add (folder.id);
                continue;
            }

            if (auto* pasted = te::insertClipCopy (*track, item.copy->withNewItemID (edit)))
            {
                project->followSaveAs(); // copied before the song was saved under another name
                project->adoptClipAudio (*pasted);
                pitchEditsChanged = true; // a clip with pitch edits plays its corrected copy (made here if need be)
                clipmove::moveTo (*pasted, seconds (startOf (item)), item.size);
                ids.add (idOf (*pasted));
            }
        }

        if (ids.isEmpty())
        {
            ripple::closeGaps (opened, &undo()); // nothing went in: the room it made closes again
            return reply (fail ("Couldn't paste the clip."));
        }

        sungClipsPlayOnce();
        pasteNext = groupEnd;
        pasteMarker = playhead;
        return reply (ok ({ { "id", ids.getFirst() }, { "ids", ids } }));
    }

    // ---- Commands on a group of clips (the selection) ----------------------
    if (type == "clip.copy" || type == "clip.cut" || type == "clip.delete" || type == "clip.duplicate"
        || (type == "clip.move" && c["moves"].isArray()))
    {
        if (type == "clip.move")
        {
            // Every clip of a group drag in one undo step.
            beginEdit (c["moves"].size() > 1 ? "Move Clips" : "Move Clip");

            // Ripple: what follows a moved clip on its track (it stays on that track) moves by as much.
            struct Rippled { double from = 1.0e12, by = 0; };
            std::map<te::AudioTrack*, Rippled> rippled;
            // Everything this move places itself (one arriving from another track too): never shifted again.
            std::set<juce::String> moved;
            for (const auto& m : *c["moves"].getArray())
                moved.insert (m["id"].toString());
            const auto noteRipple = [&] (te::AudioTrack* track, const juce::String& id, double oldStart, double newStart, const juce::var& targetId)
            {
                if (! ripple::isOn (edit) || track == nullptr || (! targetId.isVoid() && findClipTrack (targetId) != track))
                    return;

                auto& r = rippled[track];
                r.from = juce::jmin (r.from, oldStart);
                r.by = newStart - oldStart;
                juce::ignoreUnused (id);
            };

            // A group moved together keeps the beats between its clips: the anchor goes where it says,
            // the others follow it.
            std::optional<std::pair<double, double>> anchor;
            if (const auto id = c["anchor"].toString(); id.isNotEmpty())
                for (const auto& m : *c["moves"].getArray())
                    if (m["id"].toString() == id)
                    {
                        if (auto folder = takes::findFolder (edit, id))
                            anchor = { folder->start, number (m["start"], folder->start) };
                        else if (auto* clip = findClip (m["id"]))
                            anchor = { clip->getPosition().getStart().inSeconds(), seconds (m["start"]).inSeconds() };
                    }

            const auto goesTo = [&] (const juce::var& m, double start)
            {
                return juce::jmax (0.0, anchor.has_value() ? clipmove::along (edit, start, anchor->first, anchor->second) : number (m["start"], start));
            };

            for (const auto& m : *c["moves"].getArray())
            {
                te::AudioTrack* owner = nullptr;

                if (auto folder = takes::findFolder (edit, m["id"].toString(), &owner))
                {
                    auto* target = m["trackId"].isVoid() ? owner : findClipTrack (m["trackId"]);
                    noteRipple (owner, folder->id, folder->start, goesTo (m, folder->start), m["trackId"]);
                    takes::store (target != nullptr ? *target : *owner, takes::shifted (*folder, goesTo (m, folder->start) - folder->start), &undo());
                    continue;
                }

                auto* clip = findClip (m["id"]);

                if (clip == nullptr)
                    continue;

                noteRipple (dynamic_cast<te::AudioTrack*> (clip->getTrack()), idOf (*clip), clip->getPosition().getStart().inSeconds(),
                            goesTo (m, clip->getPosition().getStart().inSeconds()), m["trackId"]);

                if (! m["trackId"].isVoid())
                    if (auto* target = findClipTrack (m["trackId"]); target != nullptr && target != clip->getTrack())
                        clip->moveTo (*target);

                clipmove::moveTo (*clip, seconds (goesTo (m, clip->getPosition().getStart().inSeconds())));
            }

            for (auto& [track, r] : rippled)
                ripple::shift (*track, r.from, r.by, moved, &undo());

            sungClipsPlayOnce();
            return reply (ok());
        }

        const auto clips = clipsIn (c);
        const auto folders = foldersIn (c);

        if (clips.isEmpty() && folders.isEmpty())
            return reply (fail ("That clip no longer exists."));

        const auto plural = clips.size() + folders.size() > 1;

        // Ripple: the spans cut or deleted close up on their tracks.
        std::vector<ripple::Span> gone;
        if (ripple::isOn (edit) && (type == "clip.cut" || type == "clip.delete"))
        {
            for (auto* clip : clips)
                gone.push_back ({ dynamic_cast<te::AudioTrack*> (clip->getTrack()), clip->getPosition().getStart().inSeconds(), clip->getPosition().getEnd().inSeconds() });

            for (const auto& id : folders)
            {
                te::AudioTrack* owner = nullptr;
                if (auto folder = takes::findFolder (edit, id, &owner))
                    gone.push_back ({ owner, folder->start, folder->end });
            }
        }

        if (type == "clip.copy" || type == "clip.cut")
        {
            if (type == "clip.cut")
                beginEdit (plural ? "Cut Clips" : "Cut Clip");

            copyToClipboard (clips, folders, type == "clip.cut");
            ripple::closeGaps (gone, &undo());
            refreshSongFields(); // canPaste changed
            return reply (ok());
        }

        if (type == "clip.delete")
        {
            beginEdit (plural ? "Delete Clips" : "Delete Clip");

            for (auto* clip : clips)
                clip->removeFromParent();

            for (const auto& id : folders)
                takes::remove (edit, id, &undo());

            ripple::closeGaps (gone, &undo());
            return reply (ok());
        }

        // Duplicate: the group's copy goes right after the group, each clip on its own track.
        std::vector<std::pair<takes::Folder, te::AudioTrack*>> folderCopies;

        for (const auto& id : folders)
        {
            te::AudioTrack* owner = nullptr;

            if (auto folder = takes::findFolder (edit, id, &owner))
                folderCopies.emplace_back (*folder, owner);
        }

        auto from = tracktion::TimePosition::fromSeconds (1.0e9), to = tracktion::TimePosition();

        for (auto* clip : clips)
        {
            from = std::min (from, clip->getPosition().getStart());
            to = std::max (to, clip->getPosition().getEnd());
        }

        for (const auto& [folder, owner] : folderCopies)
        {
            from = std::min (from, tracktion::TimePosition::fromSeconds (folder.start));
            to = std::max (to, tracktion::TimePosition::fromSeconds (folder.end));
        }

        // Where the copies end: the group keeps its beats.
        auto copiesEnd = to;
        for (auto* clip : clips)
        {
            const auto place = clip->getPosition().time;
            copiesEnd = std::max (copiesEnd, seconds (clipmove::endOf (edit, clipmove::along (edit, place.getStart(), from, to).inSeconds(),
                                                                       clipmove::sizeOf (*clip), place.getLength().inSeconds())));
        }
        for (const auto& [folder, owner] : folderCopies)
            copiesEnd = std::max (copiesEnd, clipmove::along (edit, seconds (folder.start), from, to) + tracktion::TimeDuration::fromSeconds (folder.end - folder.start));

        beginEdit (plural ? "Duplicate Clips" : "Duplicate Clip");
        juce::Array<juce::var> ids;

        // Ripple: the copy goes in as an insert, so what follows the group on its tracks moves
        // later by the group's length first.
        std::vector<ripple::Span> opened;
        if (ripple::isOn (edit))
        {
            for (auto* clip : clips)
                opened.push_back ({ dynamic_cast<te::AudioTrack*> (clip->getTrack()), to.inSeconds(), copiesEnd.inSeconds() });
            for (const auto& [folder, owner] : folderCopies)
                opened.push_back ({ owner, to.inSeconds(), copiesEnd.inSeconds() });
            ripple::openGaps (opened, &undo());
        }

        for (auto [folder, owner] : folderCopies)
        {
            folder.id = takes::newId (edit);
            takes::store (*owner, takes::shifted (folder, clipmove::along (edit, folder.start, from.inSeconds(), to.inSeconds()) - folder.start), &undo());
            ids.add (folder.id);
        }

        for (auto* clip : clips)
        {
            const auto start = clipmove::along (edit, clip->getPosition().getStart(), from, to);

            if (auto copy = te::duplicateClip (*clip))
            {
                clipmove::moveTo (*copy, start);
                ids.add (idOf (*copy));
            }
        }

        if (ids.isEmpty())
        {
            ripple::closeGaps (opened, &undo()); // nothing went in: the room it made closes again
            return reply (fail ("Couldn't duplicate the clip."));
        }

        return reply (ok ({ { "id", ids.getFirst() }, { "ids", ids } }));
    }

    // One clip or several, on any tracks, cut at one time as one undo step. Those the time isn't
    // inside stay whole.
    if (type == "clip.split")
    {
        const auto time = number (c["time"], 0.0);
        const auto at = tracktion::TimePosition::fromSeconds (time);
        const auto* named = c["ids"].getArray();
        const auto asked = named != nullptr ? *named : juce::Array<juce::var> { c["id"] };

        std::vector<te::Clip*> clips;
        std::vector<std::pair<takes::Folder, te::AudioTrack*>> folders;
        bool found = false;

        for (const auto& id : asked)
        {
            te::AudioTrack* owner = nullptr;

            if (auto* clip = findClip (id))
            {
                found = true;
                const auto range = clip->getPosition().time;
                if (range.contains (at) && at != range.getStart() && std::find (clips.begin(), clips.end(), clip) == clips.end())
                    clips.push_back (clip);
            }
            else if (auto folder = takes::findFolder (edit, id.toString(), &owner))
            {
                found = true;
                if (time > folder->start + 0.01 && time < folder->end - 0.01)
                    folders.push_back ({ *folder, owner });
            }
        }

        if (! found)
            return reply (fail ("That clip no longer exists."));

        if (clips.empty() && folders.empty())
            return reply (fail ("Place the playhead inside the clip to split it."));

        beginEdit (clips.size() + folders.size() > 1 ? "Split Clips" : "Split Clip");
        juce::Array<juce::var> ids;

        for (auto& [folder, owner] : folders)
        {
            auto right = takes::trimmed (folder, time, folder.end);
            right.id = takes::newId (edit);
            takes::store (*owner, takes::trimmed (folder, folder.start, time), &undo());
            takes::store (*owner, right, &undo());
            ids.add (right.id);
        }

        for (auto* clip : clips)
        {
            auto* track = dynamic_cast<te::ClipTrack*> (clip->getTrack());
            auto* newClip = track != nullptr ? track->splitClip (*clip, at) : nullptr;
            if (newClip == nullptr)
                continue;

            // The cut has no fade of its own on either side (the left keeps its fade-in, the
            // right its fade-out).
            auto* left = dynamic_cast<te::AudioClipBase*> (clip);
            auto* right = dynamic_cast<te::AudioClipBase*> (newClip);
            if (left != nullptr && right != nullptr)
                clipedits::afterSplit (*left, *right, &undo());
            cliploop::tidy (*clip);
            cliploop::tidy (*newClip);

            ids.add (idOf (*newClip));
        }

        if (ids.isEmpty())
            return reply (fail ("Couldn't split the clip."));

        return reply (ok ({ { "id", ids.getFirst() }, { "ids", ids } }));
    }

    // Take folders: moved and trimmed as one, like a clip.
    if (type == "clip.move" || type == "clip.trim")
    {
        te::AudioTrack* owner = nullptr;

        if (auto folder = takes::findFolder (edit, c["id"].toString(), &owner))
        {
            if (type == "clip.move")
            {
                beginEdit ("Move Clip");
                auto* target = c["trackId"].isVoid() ? owner : findClipTrack (c["trackId"]);
                const auto by = number (c["start"], folder->start) - folder->start;
                takes::store (target != nullptr ? *target : *owner, takes::shifted (*folder, by), &undo());

                if (ripple::isOn (edit) && (target == nullptr || target == owner))
                    ripple::shift (*owner, folder->start, by, { folder->id }, &undo());

                return reply (ok());
            }

            if (type == "clip.trim")
            {
                const auto start = number (c["start"], folder->start);
                const auto end = start + juce::jmax (0.01, number (c["length"], 0.01));
                beginEdit ("Trim Clip");
                takes::store (*owner, takes::trimmed (*folder, start, end), &undo());

                if (ripple::isOn (edit))
                    ripple::shift (*owner, folder->end, end - folder->end, { folder->id }, &undo());

                return reply (ok());
            }
        }
    }

    if (type == "clip.loop" || type == "clip.unloop")
    {
        // loop: { loops: [{ id, length }] }: each repeats up to that length. unloop: { ids, separate? }:
        // each plays once, or every repeat becomes a clip of its own.
        if (type == "clip.loop")
        {
            std::vector<std::pair<te::Clip*, double>> loops;
            if (auto* asked = c["loops"].getArray())
                for (const auto& one : *asked)
                {
                    auto* clip = findClip (one["id"]);
                    if (clip == nullptr)
                        return reply (fail (takes::findFolder (edit, one["id"].toString()).has_value()
                                                ? "Take folders can't repeat. Flatten them first (in the Takes editor)." : "That clip no longer exists."));
                    const auto length = number (one["length"], 0.0);
                    if (! (length >= 0.01 && length < 1.0e6))
                        return reply (fail ("Say how long the clip repeats for (length, in seconds)."));
                    if (const auto problem = cliploop::problemWith (*clip); problem.isNotEmpty())
                        return reply (fail (problem));
                    if (length / clip->getPosition().getLength().inSeconds() > 5000)
                        return reply (fail (clip->getName() + " is too short to repeat that often."));
                    loops.push_back ({ clip, length });
                }
            if (loops.empty())
                return reply (fail ("That clip no longer exists."));

            beginEdit (loops.size() > 1 ? "Repeat Clips" : "Repeat Clip");
            for (auto& [clip, length] : loops)
            {
                const auto place = clip->getPosition().time;
                cliploop::loopTo (*clip, place.getStart() + tracktion::TimeDuration::fromSeconds (length));
                if (auto* track = dynamic_cast<te::AudioTrack*> (clip->getTrack()); track != nullptr && ripple::isOn (edit))
                    ripple::shift (*track, place.getEnd().inSeconds(), (clip->getPosition().getEnd() - place.getEnd()).inSeconds(), { idOf (*clip) }, &undo());
            }
            return reply (ok());
        }

        const auto clips = clipsIn (c);
        if (clips.isEmpty())
            return reply (fail ("That clip no longer exists."));

        const auto apart = (bool) c["separate"];
        beginEdit (apart ? "Separate Repeats" : "Stop Repeating");
        juce::Array<juce::var> ids;
        for (auto* clip : clips)
        {
            if (apart)
            {
                for (auto* piece : cliploop::separate (*clip, &undo()))
                    ids.add (idOf (*piece));
                continue;
            }

            const auto oldEnd = clip->getPosition().getEnd().inSeconds();
            cliploop::stop (*clip);
            ids.add (idOf (*clip));
            if (auto* track = dynamic_cast<te::AudioTrack*> (clip->getTrack()); track != nullptr && ripple::isOn (edit))
                ripple::shift (*track, oldEnd, clip->getPosition().getEnd().inSeconds() - oldEnd, { idOf (*clip) }, &undo());
        }
        return reply (ok ({ { "ids", ids } }));
    }

    if (type == "clip.setMuted" || type == "clip.join")
    {
        const auto clips = clipsIn (c);

        if (! foldersIn (c).isEmpty())
            return reply (fail (type == "clip.join" ? "Take folders can't be joined. Flatten them first (in the Takes editor)."
                                                    : "Take folders can't be muted. Mute the track, or choose no take in the Takes editor."));
        if (clips.isEmpty())
            return reply (fail ("That clip no longer exists."));

        if (type == "clip.setMuted")
        {
            const auto on = (bool) c["on"];
            beginEdit (juce::String (on ? "Mute Clip" : "Unmute Clip") + (clips.size() > 1 ? "s" : ""));
            for (auto* clip : clips)
                clipedits::setMuted (*clip, on, &undo());
            return reply (ok());
        }

        if (const auto problem = clipjoin::problemWith (clips); problem.isNotEmpty())
            return reply (fail (problem)); // before the undo step: a refused join leaves none

        beginEdit ("Join Clips");
        auto* joined = clipjoin::join (clips, &undo());
        return reply (joined != nullptr ? ok ({ { "id", idOf (*joined) } }) : fail ("Couldn't join the clips."));
    }

    if (type == "clip.quantize")
        return quantizeAudio (c, reply);

    if (type == "clip.rename")
    {
        const auto name = c["name"].toString().trim().substring (0, 100);
        if (name.isEmpty())
            return reply (fail ("Give the clip a name."));

        te::AudioTrack* owner = nullptr;
        if (auto folder = takes::findFolder (edit, c["id"].toString(), &owner))
        {
            beginEdit ("Rename Clip");
            folder->name = name;
            takes::store (*owner, *folder, &undo());
            return reply (ok());
        }

        auto* clip = findClip (c["id"]);
        if (clip == nullptr)
            return reply (fail ("That clip no longer exists."));

        beginEdit ("Rename Clip");
        clip->setName (name);
        return reply (ok());
    }

    // ---- Takes and comping -------------------------------------------------
    if (type.startsWith ("takes."))
    {
        te::AudioTrack* owner = nullptr;
        auto folder = takes::findFolder (edit, c["id"].toString(), &owner);

        if (! folder.has_value())
            return reply (fail ("That take folder no longer exists."));

        if (type == "takes.comp")
        {
            // A swipe across a take: it plays there. One swipe is one undo step.
            const auto take = (int) number (c["take"], -1.0);

            if (folder->find (take) == nullptr)
                return reply (fail ("That take no longer exists."));

            beginEdit ("Comp Takes");
            takes::swipe (*folder, take, number (c["from"], folder->start), number (c["to"], folder->end));
            takes::store (*owner, *folder, &undo());
            return reply (ok());
        }

        if (type == "takes.removeTake")
        {
            beginEdit ("Delete Take");
            takes::removeTake (*folder, (int) number (c["take"], -1.0));

            if (folder->takes.empty())
                takes::remove (edit, folder->id, &undo());
            else
                takes::store (*owner, *folder, &undo());

            return reply (ok());
        }

        if (type == "takes.toNewTrack")
        {
            const auto take = (int) number (c["take"], -1.0);
            if (folder->find (take) == nullptr)
                return reply (fail ("That take no longer exists."));

            beginEdit ("Copy Take to New Track");
            juce::String error;
            auto* copy = takes::copyToNewTrack (*owner, *folder, take, error, &undo());
            return reply (copy != nullptr ? ok ({ { "id", idOf (*copy) } }) : fail (error));
        }

        if (type == "takes.flatten")
        {
            beginEdit ("Flatten Takes");
            takes::flatten (edit, folder->id, &undo());
            return reply (ok());
        }

        return reply (fail ("Unknown takes command: " + type));
    }

    if (type.startsWith ("clip."))
    {
        auto* clip = findClip (c["id"]);

        // Compare turned off as its view closes because the clip was deleted: forgotten, so the
        // clip doesn't come back comparing (undone).
        if (clip == nullptr && type == "clip.pitchCompare" && ! (bool) c["on"])
        {
            comparingPitch.erase (c["id"].toString());
            return reply (ok ({ { "comparing", false } }));
        }

        if (clip == nullptr)
            return reply (fail ("That clip no longer exists."));

        // These change which part of its content a clip plays, or how fast: once, not in a loop.
        static const std::set<juce::String> onceOnly { "clip.setFollowTempo", "clip.setStretch", "clip.warp", "clip.reverse", "clip.setPitchEdits" };
        if (cliploop::loops (*clip) && onceOnly.contains (type))
            return reply (fail (clip->getName() + " repeats. Choose Stop Repeating or Separate Repeats in its menu first."));

        if (type == "clip.setNotes")
        {
            auto* midi = dynamic_cast<te::MidiClip*> (clip);

            if (midi == nullptr)
                return reply (fail ("Only MIDI clips have notes."));

            // The whole note list in one step: one gesture in the piano roll is one undo.
            beginEdit (c["action"].isString() ? c["action"].toString() : juce::String ("Edit Notes"));
            auto& um = undo();
            auto& sequence = midi->getSequence();
            sequence.removeAllNotes (&um); // only the notes: the clip's controller lanes stay

            if (auto* notes = c["notes"].getArray())
            {
                for (const auto& n : *notes)
                {
                    auto* note = sequence.addNote (juce::jlimit (0, 127, (int) n["pitch"]),
                                                   tracktion::BeatPosition::fromBeats (juce::jmax (0.0, number (n["start"], 0.0))),
                                                   tracktion::BeatDuration::fromBeats (juce::jmax (0.001, number (n["length"], 1.0))),
                                                   juce::jlimit (1, 127, (int) number (n["velocity"], 100.0)), 0, &um);

                    if (note != nullptr && n["lyric"].isString())
                        vocals::setLyric (*note, n["lyric"].toString(), &um);

                    if (note != nullptr)
                    {
                        vocals::setExpression (*note, { (float) number (n["vibratoDepth"], -1.0), (float) number (n["vibratoRate"], -1.0),
                                                        (float) number (n["vibratoDelay"], -1.0), (float) number (n["glide"], -1.0) }, &um);
                        vocals::setSoundEdits (*note, vocal::readSoundEdits (n), &um);
                    }
                }
            }

            // One that repeats keeps its length: its pass doesn't grow with a note after it.
            if (const auto length = number (c["length"], 0.0); length > 0.0 && ! cliploop::loops (*midi))
            {
                const auto position = midi->getPosition();
                midi->setPosition ({ { position.getStart(), tracktion::TimeDuration::fromSeconds (length) }, position.getOffset() });
            }

            return reply (ok());
        }

        if (type == "clip.setControllers")
        {
            // One controller lane (a CC or pitch bend) replaced in one undo step.
            auto* midi = dynamic_cast<te::MidiClip*> (clip);

            if (midi == nullptr)
                return reply (fail ("Only MIDI clips have controller lanes."));

            const auto lane = c["lane"].toString();
            if (const auto error = controllers::check (lane, c["points"]); error.isNotEmpty())
                return reply (fail (error)); // before the undo step: a refused edit leaves none

            beginEdit (c["action"].isString() ? c["action"].toString() : juce::String ("Edit Controller"));
            if (const auto error = controllers::setLane (*midi, lane, c["points"], &undo()); error.isNotEmpty())
                return reply (fail (error));

            return reply (ok());
        }

        if (type == "clip.selectTake" || type == "clip.deleteTake" || type == "clip.keepTake")
        {
            // MIDI takes (loop-recorded passes, daw/MidiTakes): each choice is one undo step.
            auto* midi = dynamic_cast<te::MidiClip*> (clip);

            if (midi == nullptr || miditakes::count (*midi) < 2)
                return reply (fail ("That clip has no takes."));

            if (type == "clip.keepTake")
            {
                beginEdit ("Keep Take");
                miditakes::keepOnlyPlaying (*midi, &undo());
                return reply (ok());
            }

            const auto take = (int) number (c["take"], -1.0);
            if (take < 0 || take >= miditakes::count (*midi))
                return reply (fail ("That take no longer exists."));

            if (type == "clip.selectTake")
            {
                if (take != miditakes::current (*midi))
                {
                    beginEdit ("Choose Take");
                    miditakes::select (*midi, take, &undo());
                }

                return reply (ok());
            }

            beginEdit ("Delete Take");
            if (const auto error = miditakes::remove (*midi, take, &undo()); error.isNotEmpty())
                return reply (fail (error));

            return reply (ok());
        }

        if (type == "clip.setLyrics")
        {
            // A typed lyric line, one syllable per note in time order: from note index "from"
            // (default the first), or onto the notes listed in "indices".
            auto* midi = dynamic_cast<te::MidiClip*> (clip);

            if (midi == nullptr)
                return reply (fail ("Only vocal clips have lyrics."));

            // Japanese lines split by mora; English ones by word (a "+" per further syllable); others by word.
            auto* lyricTrack = dynamic_cast<te::AudioTrack*> (midi->getTrack());
            auto* lyricVoice = lyricTrack != nullptr ? vocals::pluginOf (*lyricTrack) : nullptr;
            const auto syllables = vocal::splitLyrics (c["text"].toString(), lyricVoice != nullptr ? lyricVoice->getLanguage() : juce::String ("ja"));

            if (syllables.isEmpty())
                return reply (fail ("Type some lyrics first."));

            juce::Array<te::MidiNote*> targets;
            const auto& all = midi->getSequence().getNotes();

            if (auto* indices = c["indices"].getArray())
            {
                for (const auto& i : *indices)
                    if (auto* n = all[(int) i])
                        targets.addIfNotAlreadyThere (n);
            }
            else
            {
                for (int i = juce::jmax (0, (int) number (c["from"], 0.0)); i < all.size(); ++i)
                    targets.add (all[i]);
            }

            std::stable_sort (targets.begin(), targets.end(), [] (auto* a, auto* b) { return a->getStartBeat() < b->getStartBeat(); });

            beginEdit ("Enter Lyrics");
            const auto count = juce::jmin (targets.size(), syllables.size());

            for (int i = 0; i < count; ++i)
                vocals::setLyric (*targets[i], syllables[i], &undo());

            // "create": syllables left over become new notes after the last one, each as long
            // as it and at its pitch (a pasted verse lays itself out, ready to be shaped).
            int created = 0;

            if ((bool) c["create"] && syllables.size() > count)
            {
                auto& sequence = midi->getSequence();
                const te::MidiNote* latest = nullptr; // the clip's last note: new ones go after it

                for (auto* n : sequence.getNotes())
                    if (latest == nullptr || n->getEndBeat() > latest->getEndBeat())
                        latest = n;

                const auto* model = targets.isEmpty() ? latest : targets.getLast(); // their length and pitch
                auto start = latest != nullptr ? latest->getEndBeat() : midi->getContentBeatAtTime (midi->getPosition().getStart());
                const auto length = model != nullptr ? model->getLengthBeats() : tracktion::BeatDuration::fromBeats (1.0);
                const auto pitch = model != nullptr ? model->getNoteNumber() : 60;

                for (int i = count; i < syllables.size(); ++i, start = start + length)
                {
                    if (auto* note = sequence.addNote (pitch, start, length, 100, 0, &undo()))
                    {
                        vocals::setLyric (*note, syllables[i], &undo());
                        ++created;
                    }
                }

                // Make room: the clip grows to the end of the bar holding the last new note.
                const auto end = midi->getTimeOfContentBeat (start);

                if (end > midi->getPosition().getEnd())
                {
                    const auto& tempo = edit.tempoSequence;
                    const auto bar = tempo.toBarsAndBeats (end);
                    const auto barEnd = tempo.toTime (tracktion::tempo::BarsAndBeats { bar.bars + (bar.beats.inBeats() > 1.0e-6 ? 1 : 0), {} });
                    const auto position = midi->getPosition();
                    midi->setPosition ({ { position.getStart(), barEnd }, position.getOffset() });
                }
            }

            return reply (ok ({ { "assigned", count }, { "unused", syllables.size() - count - created }, { "created", created } }));
        }

        if (type == "clip.setCurve")
        {
            // One Vocal Editor curve, replaced whole: one stroke is one undo step.
            auto* midi = dynamic_cast<te::MidiClip*> (clip);
            const auto param = vocals::paramNamed (c["param"].toString());

            if (midi == nullptr || ! param.has_value())
                return reply (fail ("Only vocal clips have curves."));

            vocals::BeatCurve curve;
            if (auto* flat = c["points"].getArray())
                for (int i = 0; i + 1 < flat->size(); i += 2)
                    curve.emplace_back ((double) (*flat)[i], (float) (double) (*flat)[i + 1]);

            beginEdit (c["action"].isString() ? c["action"].toString() : juce::String ("Draw Curve"));
            vocals::setCurve (*midi, *param, std::move (curve), &undo());
            return reply (ok());
        }

        if (type == "clip.setFades" || type == "clip.setGain" || type == "clip.normalize" || type == "clip.reverse"
            || type == "clip.setFollowTempo" || type == "clip.setStretch" || type == "clip.detectTempo" || type == "clip.warp"
            || type == "clip.transients" || type == "clip.slice" || type == "clip.toNotes" || type == "clip.pitch" || type == "clip.setPitchEdits" || type == "clip.pitchCompare")
        {
            auto* wave = dynamic_cast<te::WaveAudioClip*> (clip);

            if (wave == nullptr || takes::folderIdOf (*wave).isNotEmpty())
                return reply (fail ("Only audio clips have fades, gain, reverse, tempo, speed, pitch and warp markers."));

            if (type == "clip.warp")
            {
                // Warp markers (daw/WarpMarkers), one undo step each: { add: source } (seconds in
                // the file; where it plays now), { move: index, at } (seconds in the clip's own
                // time), { remove: index }, { clear: true }. Replies with the clip's markers.
                const auto count = (int) warp::markersOf (*wave).size();
                const auto index = [&] (const char* key) { return c[key].isInt() || c[key].isDouble() ? (int) c[key] : -1; };

                if (c.hasProperty ("add"))
                {
                    if (const auto error = warp::checkAdd (*wave, number (c["add"], -1.0)); error.isNotEmpty())
                        return reply (fail (error));
                    beginEdit ("Add Warp Marker");
                    const auto added = warp::add (*wave, number (c["add"], -1.0));
                    if (auto* error = std::get_if<juce::String> (&added))
                        return reply (fail (*error));
                }
                else if (c.hasProperty ("move"))
                {
                    if (index ("move") < 0 || index ("move") >= count || ! c.hasProperty ("at"))
                        return reply (fail ("Say which warp marker to move (move: its index) and where (at, seconds)."));
                    beginEdit ("Move Warp Marker");
                    warp::move (*wave, index ("move"), number (c["at"], 0.0));
                }
                else if (c.hasProperty ("remove"))
                {
                    if (index ("remove") < 0 || index ("remove") >= count)
                        return reply (fail ("There's no warp marker " + c["remove"].toString() + " on this clip."));
                    beginEdit ("Remove Warp Marker");
                    warp::remove (*wave, index ("remove"));
                }
                else if ((bool) c["clear"])
                {
                    if (count == 0)
                        return reply (fail ("The clip has no warp markers."));
                    beginEdit ("Remove Warp Markers");
                    warp::clear (*wave);
                }
                else
                {
                    return reply (fail ("Say add, move, remove or clear."));
                }

                juce::Array<juce::var> markers;
                for (const auto& marker : warp::markersOf (*wave))
                    markers.add (object ({ { "source", marker.source }, { "at", marker.at } }));
                return reply (ok ({ { "warp", markers }, { "followTempo", cliptempo::follows (*wave) }, { "bpm", cliptempo::bpmOf (*wave) } }));
            }

            if (type == "clip.pitchCompare")
            {
                // { on }: the clip plays its recording, its pitch edits kept, to compare; off, its
                // corrected copy again. Not an edit (no undo step), not saved. Not while Label
                // renders (an export, bounce or freeze ended it at its start): it would render
                // the recording from there on.
                if ((bool) c["on"] && (isExporting() || bouncing))
                    return reply (fail ("Compare is off while Label exports, bounces or freezes."));
                if ((bool) c["on"])
                    comparingPitch.insert (idOf (*wave));
                else
                    comparingPitch.erase (idOf (*wave));
                syncPitchEdits();
                refreshTrack (wave->getTrack()->itemID);
                return reply (ok ({ { "comparing", comparingPitch.count (idOf (*wave)) > 0 } }));
            }

            if (type == "clip.setPitchEdits")
            {
                // { edits: [[start, end, semitones, drift?], ...] } in seconds of the recording,
                // all of the clip's (replacing what it had; [] removes them): one undo step. drift
                // (0-1, absent = 0) flattens the stretch's slow wander. The clip plays the
                // corrected copy once it's made (daw/PitchEdits).
                std::vector<pitchedits::Shift> edits;
                if (auto* list = c["edits"].getArray())
                    for (const auto& item : *list)
                        if (auto* e = item.getArray(); e != nullptr && (e->size() == 3 || e->size() == 4))
                            edits.push_back ({ number ((*e)[0], -1.0), number ((*e)[1], -1.0), number ((*e)[2], 0.0),
                                               e->size() == 4 ? number ((*e)[3], -1.0) : 0.0 });
                        else
                            return reply (fail ("Each pitch edit is [start, end, semitones] or [start, end, semitones, drift]."));
                if (const auto error = pitchedits::checkEdits (*wave, edits); error.isNotEmpty())
                    return reply (fail (error));

                beginEdit ("Edit Pitch");
                pitchedits::setEdits (*wave, edits, &undo());
                syncPitchEdits();
                return reply (ok ({ { "pitchEdits", pitchEditsOf (*wave) }, { "rendering", pitchState (*wave) == PitchCopy::making } }));
            }

            if (type == "clip.pitch")
            {
                // The pitch and notes of its file (daw/AudioPitch), found in the background:
                // { framePeriod, hz: [every framePeriod s of the file; 0 = not voiced],
                //   notes: [{ start, length, pitch }] } (seconds in the file; pitch as MIDI).
                findPitch (pitchedits::originalOf (*wave), [this, reply, song = songSerial] (const audiopitch::Analysis* found)
                {
                    if (project == nullptr || songSerial != song)
                        return reply (fail ("The song was closed before the clip's notes were found."));
                    if (found == nullptr)
                        return reply (fail ("The clip's file can't be read."));
                    juce::Array<juce::var> hz, notes;
                    hz.ensureStorageAllocated ((int) found->hz.size());
                    for (auto f : found->hz)
                        hz.add (std::round ((double) f * 10.0) / 10.0);
                    for (const auto& note : found->notes)
                        notes.add (object ({ { "start", note.start }, { "length", note.length }, { "pitch", std::round (note.pitch * 1000.0) / 1000.0 } }));
                    reply (ok ({ { "framePeriod", audiopitch::framePeriod }, { "hz", hz }, { "notes", notes } }));
                });
                return;
            }

            if (type == "clip.transients")
            {
                // The hits in its file (daw/Transients), found in the background: { times } in
                // seconds of the file, in order. The window offers them as warp markers.
                findTransients (pitchedits::originalOf (*wave), [this, reply, song = songSerial] (const std::vector<double>* times)
                {
                    if (project == nullptr || songSerial != song)
                        return reply (fail ("The song was closed before the clip's hits were found."));
                    if (times == nullptr)
                        return reply (fail ("The clip's file can't be read."));
                    juce::Array<juce::var> list;
                    for (auto t : *times)
                        list.add (t);
                    reply (ok ({ { "times", list } }));
                });
                return;
            }

            if (type == "clip.slice")
                return sliceToPads (*wave, reply);

            if (type == "clip.toNotes")
                return (bool) c["drums"] ? beatToTrack (*wave, reply) : melodyToTrack (*wave, (bool) c["vocal"], reply);

            if (type == "clip.detectTempo")
            {
                // The tempo its file sounds like (daw/TempoDetection), worked out in the
                // background; the reply comes when it's known: { bpm } (null: no steady beat).
                detectTempo (wave->getOriginalFile(), [this, reply, song = songSerial] (std::optional<double> bpm)
                {
                    if (project == nullptr || songSerial != song)
                        return reply (fail ("The song was closed before its tempo was found."));
                    reply (ok ({ { "bpm", bpm.has_value() ? juce::var (*bpm) : juce::var() } }));
                });
                return;
            }

            if (type == "clip.setStretch")
            {
                // { start, length }: the part of the file it plays now, stretched over that range
                // (an edge dragged with Ctrl); { speed }, { pitch } (semitones), { quality }.
                // Checked before the undo step, so a refused change leaves none.
                std::optional<clipstretch::Quality> quality;
                if (c.hasProperty ("quality") && ! (quality = clipstretch::qualityNamed (c["quality"].toString())).has_value())
                    return reply (fail ("A clip's stretch quality is best or faster."));

                const auto stretching = c.hasProperty ("length");
                if (stretching && c.hasProperty ("speed"))
                    return reply (fail ("Stretch a clip to a range or set its speed, not both at once."));

                const auto position = wave->getPosition();
                const auto start = juce::jmax (0.0, number (c["start"], position.getStart().inSeconds()));
                const tracktion::TimeRange range { tracktion::TimePosition::fromSeconds (start),
                                                   tracktion::TimePosition::fromSeconds (start + number (c["length"], 0.0)) };
                const auto speed = number (c["speed"], 1.0), pitch = number (c["pitch"], 0.0);

                for (const auto& error : { c.hasProperty ("pitch") ? clipstretch::checkPitch (pitch) : juce::String(),
                                           c.hasProperty ("speed") ? clipstretch::checkSpeed (*wave, speed) : juce::String(),
                                           stretching ? clipstretch::checkStretch (*wave, range) : juce::String() })
                    if (error.isNotEmpty())
                        return reply (fail (error));

                const auto oldEnd = position.getEnd().inSeconds();
                beginEdit (stretching ? "Stretch Clip" : c.hasProperty ("speed") ? "Clip Speed" : c.hasProperty ("pitch") ? "Clip Pitch" : "Stretch Quality");

                if (quality.has_value()) clipstretch::setQuality (*wave, *quality);
                if (c.hasProperty ("pitch")) clipstretch::setPitch (*wave, pitch);
                if (c.hasProperty ("speed")) clipstretch::setSpeed (*wave, speed);
                if (stretching)
                    if (const auto error = clipstretch::stretchTo (*wave, range); error.isNotEmpty())
                        return reply (fail (error)); // its file can't be read (a clip that follows the tempo)

                // Ripple: what follows moves by as much as the end did.
                if (auto* track = dynamic_cast<te::AudioTrack*> (wave->getTrack()); track != nullptr && ripple::isOn (edit))
                    ripple::shift (*track, oldEnd, wave->getPosition().getEnd().inSeconds() - oldEnd, { idOf (*wave) }, &undo());

                return reply (ok ({ { "speed", cliptempo::speedOf (*wave) }, { "pitch", clipstretch::pitchOf (*wave) },
                                    { "quality", clipstretch::nameOf (clipstretch::qualityOf (*wave)) }, { "bpm", cliptempo::bpmOf (*wave) } }));
            }

            if (type == "clip.setFollowTempo")
            {
                // { on, bpm? }: bpm sets the clip's own tempo (and turns following on).
                const auto on = c.hasProperty ("on") ? (bool) c["on"] : ! cliptempo::follows (*wave);
                std::optional<double> bpm;
                if (c.hasProperty ("bpm"))
                    bpm = number (c["bpm"], 0.0);

                beginEdit (bpm.has_value() ? "Clip Tempo" : (on ? "Follow Tempo" : "Play as Recorded"));
                // Tracktion warps only clips that follow the tempo: playing as recorded drops the
                // warp markers too (in the same undo step).
                if (! (on || bpm.has_value()))
                    warp::clear (*wave);
                if (const auto error = cliptempo::setFollows (*wave, on || bpm.has_value(), bpm); error.isNotEmpty())
                    return reply (fail (error));

                return reply (ok ({ { "followTempo", cliptempo::follows (*wave) }, { "bpm", cliptempo::bpmOf (*wave) } }));
            }

            if (type == "clip.setFades")
            {
                auto fades = clipedits::fadesOf (*wave);

                if (c.hasProperty ("fadeIn"))  fades.in = juce::jmax (0.0, number (c["fadeIn"], 0.0));
                if (c.hasProperty ("fadeOut")) fades.out = juce::jmax (0.0, number (c["fadeOut"], 0.0));

                for (auto [key, curve] : { std::pair<const char*, te::AudioFadeCurve::Type*> { "fadeInCurve", &fades.inCurve },
                                           std::pair<const char*, te::AudioFadeCurve::Type*> { "fadeOutCurve", &fades.outCurve } })
                {
                    if (! c.hasProperty (key))
                        continue;

                    const auto named = clipedits::curveNamed (c[key].toString());
                    if (! named.has_value())
                        return reply (fail ("A fade's curve is linear, convex, concave or s."));

                    *curve = *named;
                }

                beginEdit (c["action"].isString() ? c["action"].toString() : juce::String ("Fade"));
                clipedits::setFades (*wave, fades, &undo());
                syncClipEdits();

                const auto now = clipedits::fadesOf (*wave);
                return reply (ok ({ { "fadeIn", now.in }, { "fadeOut", now.out } }));
            }

            if (type == "clip.setGain")
            {
                if (! c.hasProperty ("gainDb"))
                    return reply (fail ("Say the clip's gain in dB (gainDb)."));

                beginEdit ("Clip Gain");
                wave->setGainDB ((float) juce::jlimit (-100.0, 24.0, number (c["gainDb"], 0.0)));
                return reply (ok ({ { "gainDb", wave->getGainDB() } }));
            }

            if (type == "clip.normalize")
            {
                const auto target = c.hasProperty ("peakDb") ? number (c["peakDb"], 1.0) : normalizeTargetDb();

                if (! (target >= -60.0 && target <= 0.0))
                    return reply (fail ("Normalize to a peak between -60 and 0 dB."));

                // Reads the part of the file the clip plays (a long clip takes a moment).
                const auto peak = clipedits::peakDb (*wave);

                if (! peak.has_value())
                    return reply (fail ("The clip is silent, or its file can't be read: there's nothing to normalize."));

                beginEdit ("Normalize");
                wave->setGainDB ((float) clipedits::normalizeGain (*peak, target));
                return reply (ok ({ { "gainDb", wave->getGainDB() }, { "peakDb", *peak } }));
            }

            // clip.reverse: Tracktion plays a reversed copy of the file, made in the background.
            const auto reversed = c.hasProperty ("reversed") ? (bool) c["reversed"] : ! wave->getIsReversed();
            if (reversed && warp::isOn (*wave))
                return reply (fail ("A clip with warp markers can't be reversed. Remove its warp markers first."));
            if (reversed != wave->getIsReversed() && cliptempo::follows (*wave) && cliptempo::bpmOf (*wave) < cliptempo::minBpmToReverse (edit))
                return reply (fail ("A clip that follows the tempo below " + juce::String (cliptempo::minBpmToReverse (edit), 0)
                                    + " BPM can't be reversed. Set its tempo higher (Clip Tempo…), or turn Follow Tempo off first."));
            beginEdit ("Reverse Clip");
            wave->setIsReversed (reversed);
            return reply (ok ({ { "reversed", wave->getIsReversed() } }));
        }

        if (type == "clip.move")
        {
            beginEdit ("Move Clip");
            auto* from = dynamic_cast<te::AudioTrack*> (clip->getTrack());
            const auto oldStart = clip->getPosition().getStart().inSeconds();

            if (! c["trackId"].isVoid())
                if (auto* target = findClipTrack (c["trackId"]); target != nullptr && target != clip->getTrack())
                    clip->moveTo (*target);

            clipmove::moveTo (*clip, seconds (c["start"]));
            sungClipsPlayOnce();

            if (ripple::isOn (edit) && from != nullptr && clip->getTrack() == from)
                ripple::shift (*from, oldStart, clip->getPosition().getStart().inSeconds() - oldStart, { idOf (*clip) }, &undo());

            return reply (ok());
        }

        if (type == "clip.trim")
        {
            const auto start = seconds (c["start"]);
            const auto length = tracktion::TimeDuration::fromSeconds (juce::jmax (0.01, number (c["length"], 0.01)));
            // Going back past its pass's start, a clip that repeats goes round to the end of it.
            const auto offset = juce::jlimit (-1.0e6, 1.0e6, number (c["offset"], 0.0));
            const auto oldEnd = clip->getPosition().getEnd().inSeconds();

            beginEdit ((bool) c["slip"] ? "Slip Clip" : "Trim Clip");
            cliploop::place (*clip, { start, start + length }, offset);

            // Ripple: what follows moves by as much as the end did.
            if (auto* track = dynamic_cast<te::AudioTrack*> (clip->getTrack()); track != nullptr && ripple::isOn (edit))
                ripple::shift (*track, oldEnd, clip->getPosition().getEnd().inSeconds() - oldEnd, { idOf (*clip) }, &undo());

            return reply (ok());
        }
    }

    // ---- Undo --------------------------------------------------------------
    if (type == "ai.tools")    return reply (ok ({ { "tools", ai::describeTools() } }));
    if (type == "ai.run")      return runTools (c, std::move (reply));

    if (type == "ai.beginTurn")
    {
        const auto problem = startAiTurn (c);
        return reply (problem.isEmpty() ? ok() : fail (problem));
    }

    if (type == "ai.call")
    {
        if (aiRunner == nullptr)
            return reply (fail ("No AI turn is open (ai.beginTurn first).", "noTurn"));
        if (agent != nullptr && agent->isBusy())
            return reply (fail ("The assistant is working on a request; its turn isn't yours."));

        lastAiCall = juce::Time::getMillisecondCounter();
        const juce::ScopedValueSetter<bool> calling (inAiCall, true);
        return aiRunner->start (c["name"].toString(), c["args"], [this, reply] (juce::var result)
        {
            lastAiCall = juce::Time::getMillisecondCounter();
            reply (ok ({ { "result", std::move (result) } }));
        });
    }

    if (type == "ai.endTurn")
    {
        if (agent != nullptr && agent->isBusy())
            return reply (fail ("The assistant is working on a request."));
        endAiTurn();
        return reply (ok());
    }

    if (type.startsWith ("ai."))
        return handleAssistant (type, c, std::move (reply));

    if ((type == "edit.undo" || type == "edit.redo") && endsAgentTurn())
        endAiTurn(); // the user's undo takes back the agent's step as it stands, not part of it

    if (type == "edit.undo" || type == "edit.redo" || type == "edit.jump")
    {
        endMidiMoves(); // a knob still turning starts a step of its own
        if (activeGesture == "midi")
            activeGesture.clear();
    }

    // Undo and redo can bring back paths from before a Save As.
    if (type == "edit.undo")   { wakeWhereControlsMove ([this] { undo().undo(); }); project->followSaveAs(); return reply (ok()); }
    if (type == "edit.redo")   { wakeWhereControlsMove ([this] { undo().redo(); }); project->followSaveAs(); return reply (ok()); }

    if (type == "edit.jump")
    {
        // The undo history panel: back (steps < 0) or forward through several steps at once, or to
        // a place in the history (`to`: the steps done once there). The panel sends `to`, so a
        // second click that arrives before the list updates asks for the same place, not more.
        const auto steps = c.hasProperty ("to") ? (int) number (c["to"], 0.0) - undo().getUndoDescriptions().size()
                                                : (int) number (c["steps"], 0.0);
        if (steps != 0 && endsAgentTurn())
            endAiTurn();

        wakeWhereControlsMove ([this, steps]
        {
            for (int i = 0; i < std::abs (steps); ++i)
                if (! (steps < 0 ? undo().undo() : undo().redo()))
                    break;
        });

        project->followSaveAs();
        return reply (ok());
    }

    // ---- Quit --------------------------------------------------------------
    if (type == "app.quit")
    {
        if ((bool) c["save"])
        {
            landRecording();
            auto quitAfterSave = [this] { if (onQuitConfirmed) onQuitConfirmed(); };

            if (project->isUntitled())
                return chooseAndSaveAs (std::move (reply), quitAfterSave);

            if (auto result = project->save(); result.failed())
                return reply (fail (result.getErrorMessage()));

            reply (ok());
            return quitAfterSave();
        }

        reply (ok());

        if (onQuitConfirmed)
            onQuitConfirmed();

        return;
    }

    reply (fail ("Unknown command: " + type));
}

//==============================================================================
juce::File Session::songBundleFor (const juce::File& f)
{
    if (f.isDirectory() && f.getChildFile ("project.json").existsAsFile())
        return f;

    if (f.existsAsFile() && f.getFileName() == "project.json")
        return f.getParentDirectory();

    return {};
}

juce::File Session::lastFolder() const
{
    const juce::File saved (daw.getSettings().getValue ("lastSongFolder"));
    return saved.isDirectory() ? saved : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
}

void Session::rememberFolder (const juce::File& song)
{
    daw.getSettings().setValue ("lastSongFolder", song.getParentDirectory().getFullPathName());
    recentsongs::add (daw.getSettings(), song);
}

juce::var Session::openSong (const juce::File& path)
{
    if (bouncing) // also when the system asks Label to open a song (requestOpen)
        return fail ("A bounce is still running: wait for it to finish.");
    if (isExporting())
        return fail ("The song is still being exported: wait for it to finish, or cancel it.");

    const auto bundle = songBundleFor (path);

    if (bundle == juce::File() && ! path.exists())
    {
        // Not when its whole folder is out of reach: a drive that is unplugged comes back.
        if (path.getParentDirectory().isDirectory())
            recentsongs::forget (daw.getSettings(), path);
        return fail (path.getFileNameWithoutExtension() + " isn't at " + path.getFullPathName() + " any more.");
    }

    if (bundle == juce::File())
        return fail (path.getFileName() + " isn't a " LABEL_PRODUCT_NAME " song. Choose a ." LABEL_PROJECT_EXTENSION
                     " folder (or the project.json inside it).");

    juce::String error;
    juce::StringArray warnings;
    auto opened = Project::open (daw.getEngine(), bundle, error, warnings);

    if (opened == nullptr)
        return fail (error);

    clearRecovery();
    openProject (std::move (opened));

    if (! project->isUntitled())
        rememberFolder (bundle);

    return ok ({ { "warnings", warnings } });
}

bool Session::isSong (const juce::File& f)
{
    return songBundleFor (f) != juce::File() || songpackage::isPackage (f);
}

void Session::exportZip (const juce::File& file, Reply reply)
{
    if (dawProjectThread.getNumJobs() > 0)
        return reply (fail ("Another file is still being written. Try again once it's done."));
    if (! pitchCopiesReady())
        return reply (fail ("Pitch corrections are still being made. Try again in a moment."));

    auto& edit = project->getEdit();
    const auto json = project->toJson();
    songpackage::Package package { project->getName(), juce::JSON::toString (json), {}, {}, songpackage::filesOf (project->getBundle(), json) };

    const auto addVoice = [&] (const juce::String& path)
    {
        if (path.isNotEmpty())
            package.voices.addIfNotAlreadyThere (path.replaceCharacter ('\\', '/').trimCharactersAtEnd ("/").fromLastOccurrenceOf ("/", false, false));
    };
    for (auto* track : te::getAudioTracks (edit))
        if (auto* vocal = vocals::pluginOf (*track))
        {
            addVoice (vocal->getVoicePath());
            for (auto* clip : track->getClips())
                if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                    addVoice (vocals::voicePathOf (*midi));
        }
    for (auto* plugin : te::getAllPlugins (edit, true))
        if (auto* external = dynamic_cast<te::ExternalPlugin*> (plugin))
            package.plugins.addIfNotAlreadyThere (external->desc.name + (external->desc.manufacturerName.isNotEmpty() ? " (" + external->desc.manufacturerName + ")" : juce::String()));

    juce::int64 bytes = 0;
    for (const auto& f : package.files)
        bytes += f.first.getSize();
    if (bytes > 100 * 1024 * 1024)
        emit ("app.notice", object ({ { "message", "Writing " + file.getFileName() + "..." } }));

    // Its own copy of the path for the thread (JUCE writes into a shared path's memory).
    const auto path = file.getFullPathName();
    dawProjectThread.addJob ([alive = alive, stop = stopDetecting, package = std::move (package), reply, path, target = juce::File (juce::String::fromUTF8 (path.toRawUTF8()))]
    {
        const auto result = songpackage::write (package, target, [stop] { return stop->load(); });
        juce::MessageManager::callAsync ([alive, reply, path, result, voices = package.voices.size(), plugins = package.plugins.size()]
        {
            if (*alive)
                reply (result.wasOk() ? ok ({ { "path", path }, { "voices", voices }, { "plugins", plugins } }) : fail (result.getErrorMessage()));
        });
    });
}

void Session::openZip (const juce::File& zip, bool discardChanges, Reply reply)
{
    if (dawProjectThread.getNumJobs() > 0)
        return reply (fail ("Another file is still being written. Try again once it's done."));

    // Beside the ZIP, but not in the system's temporary folder (a mail program opens files from there):
    // what's in it gets deleted.
    auto parent = zip.getParentDirectory();
    if (zip.isAChildOf (juce::File::getSpecialLocation (juce::File::tempDirectory)) || ! parent.hasWriteAccess())
        parent = lastFolder();
    if (zip.getSize() > 100 * 1024 * 1024)
        emit ("app.notice", object ({ { "message", "Unpacking " + zip.getFileName() + "..." } }));

    const auto own = [] (const juce::File& f) { return juce::File (juce::String::fromUTF8 (f.getFullPathName().toRawUTF8())); };
    dawProjectThread.addJob ([this, alive = alive, stop = stopDetecting, zip = own (zip), parent = own (parent), discardChanges, reply]
    {
        juce::File bundle;
        const auto result = songpackage::unpack (zip, parent, bundle, [stop] { return stop->load(); });
        const auto path = bundle.getFullPathName();

        juce::MessageManager::callAsync ([this, alive, result, discardChanges, reply, path = juce::String::fromUTF8 (path.toRawUTF8())]
        {
            if (! *alive)
                return;
            if (result.failed())
                return reply (fail (result.getErrorMessage()));

            // Changed while the ZIP was unpacked: ask, as for any song.
            const juce::File bundleHere (path);
            if (wouldLoseWork() && ! discardChanges)
            {
                bundleHere.deleteRecursively();
                return reply (fail ("The current song has unsaved changes.", "unsaved"));
            }

            const auto opened = openSong (bundleHere);
            if (! (bool) opened["ok"])
                return reply (opened);
            juce::Array<juce::var> warnings { "Opened from the ZIP. The song is now in " + path + "." };
            if (auto* more = opened["warnings"].getArray())
                warnings.addArray (*more);
            reply (ok ({ { "warnings", warnings } }));
        });
    });
}

void Session::chooseZipToOpen (bool discardChanges, Reply reply)
{
    chooser = std::make_unique<juce::FileChooser> ("Open Song from ZIP", juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads"), "*.zip");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, discardChanges, reply] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (file == juce::File())
            return reply (ok ({ { "cancelled", true } }));
        if (! songpackage::isPackage (file))
            return reply (fail (file.getFileName() + " has no " LABEL_PRODUCT_NAME " song in it."));
        openZip (file, discardChanges, reply);
    });
}

void Session::findUnusedAudio (bool remove, bool withVersions, Reply reply)
{
    // The thread's own copies, both of the path and of the song.
    const auto path = project->getBundle().getFullPathName();
    dawProjectThread.addJob ([this, alive = alive, remove, withVersions, reply, bundle = juce::String::fromUTF8 (path.toRawUTF8()), json = juce::JSON::toString (project->toJson())]
    {
        const auto found = unusedaudio::find (juce::File (bundle), juce::JSON::parse (json));
        const auto describe = [] (const std::vector<juce::File>& files)
        {
            juce::Array<juce::var> list;
            for (const auto& f : files)
                list.add (object ({ { "name", juce::String::fromUTF8 (f.getFileName().toRawUTF8()) }, { "bytes", f.getSize() } }));
            return list;
        };
        juce::MessageManager::callAsync ([this, alive, remove, withVersions, reply, bundle, found, files = describe (found.unused), versionFiles = describe (found.onlyInVersions)]
        {
            if (! *alive)
                return;
            if (! remove)
                return reply (ok ({ { "files", files }, { "versionFiles", versionFiles }, { "versions", found.versions.size() } }));

            // The song went on while the thread looked: what it uses now stays.
            if (project == nullptr || project->getBundle().getFullPathName() != bundle)
                return reply (fail ("The song was closed."));
            const auto names = unusedaudio::namesIn (project->toJson());

            auto files2 = found.unused;
            if (withVersions)
                files2.insert (files2.end(), found.onlyInVersions.begin(), found.onlyInVersions.end());

            // An undo or a paste could bring a clip back without its audio. And they, and the playback
            // graph (which stays as it was until the next play), keep deleted clips' files open, which
            // Windows then can't move.
            stopTransport();
            clipboard.clear();
            clipboardCutFrom.reset();
            undo().beginNewTransaction();
            undo().clearUndoHistory();
            project->getEdit().getTransport().freePlaybackContext();

            std::erase_if (files2, [&] (const juce::File& f) { return unusedaudio::isUsed (names, f); });
            moveToBin (std::move (files2), 0, 12, [this, reply, bundle, versions = withVersions ? found.versions : juce::StringArray()] (juce::int64 bytes, int kept)
            {
                if (project != nullptr && project->getBundle().getFullPathName() == bundle)
                    for (const auto& id : versions)
                        songversions::folderIn (project->getBundle()).getChildFile (id).moveToTrash();
                if (project != nullptr)
                    project->getEdit().getTransport().ensureContextAllocated();
                reply (ok ({ { "bytes", bytes }, { "kept", kept } }));
            });
        });
    });
}

void Session::moveToBin (std::vector<juce::File> files, juce::int64 moved, int tries, std::function<void (juce::int64 bytes, int kept)> done)
{
    std::erase_if (files, [&] (const juce::File& file)
    {
        const auto size = file.getSize();
        daw.getEngine().getAudioFileManager().releaseFile (te::AudioFile (daw.getEngine(), file));
        if (! file.moveToTrash())
            return false;
        moved += size;
        return true;
    });

    if (files.empty() || tries <= 1)
        return done (moved, (int) files.size());

    // Windows can't move a file a reader still has open, and the last ones close a moment later.
    juce::Timer::callAfterDelay (250, [this, alive = alive, files = std::move (files), moved, tries, done = std::move (done)]
    {
        if (*alive)
            moveToBin (files, moved, tries - 1, done);
    });
}

void Session::requestOpen (const juce::File& path)
{
    if (! wouldLoseWork() && songpackage::isPackage (path))
        return openZip (path, false, [this] (const juce::var& result)
        {
            emit ("app.notice", object ({ { "message", (bool) result["ok"] ? result["warnings"][0] : result["error"] } }));
        });

    if (! wouldLoseWork())
    {
        if (const auto result = openSong (path); ! (bool) result["ok"])
            emit ("app.notice", object ({ { "message", result["error"] } }));

        return;
    }

    emit ("app.openRequested", object ({ { "path", path.getFullPathName() } }));
}

void Session::chooseAndOpen (Reply reply)
{
    // A song is a folder, so the dialog picks folders: select "My Song.label" and press Select Folder.
    chooser = std::make_unique<juce::FileChooser> ("Open song: choose its ." LABEL_PROJECT_EXTENSION " folder", lastFolder());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this, reply] (const juce::FileChooser& fc)
    {
        const auto chosen = fc.getResult();

        if (chosen == juce::File())
            return reply (ok ({ { "cancelled", true } }));

        reply (openSong (chosen));
    });
}

juce::String Session::whyNotSaveAs()
{
    // Save As copies the song's audio to its new home, and an untitled song's old one goes. What is still
    // being written into it would be left out, and lost.
    if (project->getEdit().getTransport().isRecording())
        return "Stop recording first.";
    if (importThread.getNumJobs() > 0)
        return "Audio is still being copied into the song. Try again once it's there.";
    if (bouncing)
        return "A bounce is still running: wait for it to finish.";
    return {};
}

void Session::landRecording()
{
    if (! project->getEdit().getTransport().isRecording())
        return;

    stopTransport();
    handleUpdateNowIfNeeded(); // a loop's passes become its takes
}

bool Session::wouldLoseWork()
{
    return project->getEdit().getTransport().isRecording() || hasUnsavedChanges();
}

void Session::chooseAndSaveAs (Reply reply, std::function<void()> afterSave)
{
    if (const auto why = whyNotSaveAs(); why.isNotEmpty())
        return reply (fail (why));

    const auto startFolder = project->isUntitled() ? lastFolder() : project->getBundle().getParentDirectory();

    chooser = std::make_unique<juce::FileChooser> ("Save song as", startFolder.getChildFile ("My Song"), "*." LABEL_PROJECT_EXTENSION);

    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                          | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, reply, afterSave] (const juce::FileChooser& fc)
    {
        const auto target = fc.getResult();

        if (target == juce::File())
            return reply (ok ({ { "cancelled", true } }));
        if (const auto why = whyNotSaveAs(); why.isNotEmpty())
            return reply (fail (why)); // started while the window was open

        const auto before = project->getBundle();
        const auto wasUntitled = project->isUntitled();
        if (auto result = project->saveAs (target, ! clipboard.empty()); result.failed())
            return reply (fail (result.getErrorMessage()));

        if (wasUntitled)
            deleteUntitled (before);
        chatFollowsSaveAs (before, wasUntitled);
        rememberFolder (project->getBundle());
        clearRecovery();
        lastRecoveryText.clear();
        forgetSentState();
        triggerAsyncUpdate();
        reply (ok());

        if (afterSave)
            afterSave();
    });
}

void Session::singDraftsAgain()
{
    vocalEngine->setRenderQuality (vocal::RenderQuality::draft);
    triggerAsyncUpdate();
}

std::pair<int, int> Session::phrasesSung() const
{
    std::pair<int, int> sung { 0, 0 };

    for (auto* track : te::getAudioTracks (project->getEdit()))
        if (auto* vocal = vocals::pluginOf (*track))
        {
            const auto status = vocal->getRenderer().getStatus();
            sung.first += juce::jmin (status.rendered, status.phrases);
            sung.second += status.phrases;
        }

    return sung;
}

bool Session::vocalsReady()
{
    const auto [sung, phrases] = phrasesSung();

    // A clip reversed just now plays a reversed copy of its file, and one that follows the
    // tempo a stretched copy, made in the background; one with pitch edits, its corrected copy.
    return sung >= phrases && clipedits::playbackCopiesReady (project->getEdit()) && pitchCopiesReady();
}

void Session::waitToExport()
{
    if (exportWait == nullptr)
        return exportWaitTimer.stopTimer();

    const auto stop = [this] (const juce::String& why)
    {
        exportWaitTimer.stopTimer();
        const auto wait = std::exchange (exportWait, nullptr);
        singDraftsAgain();
        wait->reply (fail (why));
    };

    if (project == nullptr || songSerial != exportWait->song)
        return stop ("The song was closed before its vocals finished rendering.");

    if (exportWait->cancelled)
        return stop ("The export was cancelled.");

    if (vocalsReady())
    {
        exportWaitTimer.stopTimer();
        const auto wait = std::exchange (exportWait, nullptr);
        return startExport (wait->settings, wait->target, wait->reply);
    }

    // A slow PC is slow, not stuck: only no phrase finished for a long while ends the wait.
    if (const auto sung = phrasesSung(); sung != exportWait->sung)
    {
        exportWait->sung = sung;
        exportWait->movedAt = juce::Time::getMillisecondCounter();
        emit ("export.progress", object ({ { "progress", 0.0 }, { "sung", sung.first }, { "phrases", sung.second } }));
    }
    else if (juce::Time::getMillisecondCounter() - exportWait->movedAt > exportStallMs)
    {
        stop ("The vocals, or the copies of reversed or tempo-following clips, stopped rendering, so the export was stopped.");
    }
}

void Session::startExport (const Exporter::Settings& settings, const juce::File& target, Reply reply)
{
    emit ("export.progress", object ({ { "progress", 0.0 } }));
    wakeAll(); // what is exported comes from the plugins themselves
    syncClipEdits(); // a fade set just now plays in the export

    // Compare is for listening: what's rendered has the pitch edits. It ends here (the clips
    // play their corrected copies again, and their Compare buttons show it).
    if (! comparingPitch.empty())
    {
        comparingPitch.clear();
        syncPitchEdits();
        refreshAllTracks = true;
        triggerAsyncUpdate();
    }

    // Vocals still rendering would export as silence: wait for them first (waitToExport). DiffSinger
    // phrases sung as drafts while editing are sung again at full quality first.
    vocalEngine->setRenderQuality (vocal::RenderQuality::full);
    updateVocals();

    if (! vocalsReady())
    {
        exportWait = std::make_unique<ExportWait> (ExportWait { settings, target, std::move (reply), songSerial });
        exportWaitTimer.startTimer (100);
        return;
    }

    dirtyBeforeStems = hasUnsavedChanges();
    exporter.start (project->getEdit(), settings, target,
                    [this] (float progress) { emit ("export.progress", object ({ { "progress", progress } })); },
                    [this, reply, settings] (juce::Result result, juce::File file)
                    {
                        // The background render freed the live playback graph without
                        // rebuilding it; bring playback (and the meters) back.
                        project->getEdit().getTransport().ensureContextAllocated();
                        refreshAllTracks = true;

                        // Edits from now on sing as drafts again (what was sung in full stays).
                        singDraftsAgain(); // (and refresh: the tracks stems muted for a while play again)

                        if (result.failed())
                            return reply (fail (result.getErrorMessage()));

                        // Each file and how loud it came out (null: silent).
                        juce::Array<juce::var> files;
                        for (const auto& w : exporter.files())
                            files.add (object ({ { "name", w.name }, { "path", w.file.getFullPathName() },
                                                 { "lufs", w.integratedLufs }, { "truePeak", w.truePeakDb },
                                                 { "range", w.loudnessRangeLu }, { "shortTermMax", w.maxShortTermLufs } }));

                        if (settings.fullAnalysis)
                            for (int i = 0; i < files.size(); ++i)
                            {
                                const auto& w = exporter.files()[(size_t) i];
                                auto* f = files.getReference (i).getDynamicObject();
                                f->setProperty ("analysis", w.analysis);
                                if (w.track.isValid())
                                    f->setProperty ("trackId", w.track.toString());
                            }

                        reply (ok ({ { "path", file.getFullPathName() }, { "files", files } }));
                    });
}

void Session::cancelExport()
{
    if (exportWait != nullptr)
        exportWait->cancelled = true; // still waiting for the vocals (waitToExport)
    exporter.cancel();
}

void Session::measureSound (const juce::var& c, Reply reply)
{
    auto& edit = project->getEdit();

    if (edit.getTransport().isRecording())
        return reply (fail ("Label is recording. Stop first, then measure."));
    if (isExporting() || bouncing)
        return reply (fail ("An export or a bounce is running. Measure when it has finished."));

    Exporter::Settings settings;
    settings.bitDepth = 32; // float: peaks over 0 dB are measured rather than cut off
    settings.causes = c["what"].toString() == "causes";
    settings.fullAnalysis = ! settings.causes;
    settings.stems = settings.causes || c["what"].toString() == "tracks";
    settings.endSeconds = songend::manualEnd (edit);

    const auto end = settings.endSeconds.value_or (edit.getLength().inSeconds());
    if (te::getAudioTracks (edit).isEmpty() || end <= 0)
        return reply (fail ("There's nothing to measure yet."));

    if (c.hasProperty ("from") || c.hasProperty ("to"))
    {
        const juce::Range<double> range (number (c["from"], 0.0), std::min (end, number (c["to"], end)));
        if (number (c["from"], 0.0) >= end)
            return reply (fail ("The song ends before that bar."));
        settings.range = range;
    }

    if (settings.stems)
    {
        const auto* ids = c["trackIds"].getArray();
        for (auto* track : Exporter::stemTracks (edit))
            if (ids != nullptr && ids->contains (idOf (*track)))
                settings.onlyTracks.insert (track->itemID);

        if (Exporter::stemTracks (edit).isEmpty() || (ids != nullptr && settings.onlyTracks.empty()))
            return reply (fail ("There's nothing to measure: those tracks have no clips, or are muted."));
    }

    if (const auto problem = Exporter::validate (settings); problem.isNotEmpty())
        return reply (fail (problem));

    // One file, or a folder of them, gone again as soon as it is measured.
    const auto target = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("Label measure " + juce::Uuid().toString() + (settings.stems ? "" : ".wav"));
    measuring = true;
    const auto startsAt = settings.range.has_value() ? settings.range->getStart() : 0.0;
    startExport (settings, target, [this, reply, target, startsAt, causes = settings.causes] (const juce::var& result)
    {
        measuring = false;
        target.deleteRecursively();

        if (! (bool) result["ok"])
            return reply (result);

        if (causes)
            return reply (causesFound (startsAt));

        juce::Array<juce::var> sounds;
        if (const auto* files = result["files"].getArray())
            for (const auto& f : *files)
                sounds.add (object ({ { "name", f["name"] }, { "trackId", f["trackId"] }, { "analysis", f["analysis"] } }));
        reply (ok ({ { "sounds", sounds } }));
    });
}

juce::var Session::causesFound (double startsAt) const
{
    const auto& report = exporter.whatCauses();
    if (! report.has_value())
        return fail ("The tracks couldn't be measured.");

    // Most to do with it first.
    const auto tracksOf = [this] (const causes::Finding& finding)
    {
        std::vector<size_t> order (finding.without.size());
        std::iota (order.begin(), order.end(), (size_t) 0);
        std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return finding.without[a] > finding.without[b]; });

        juce::Array<juce::var> tracks;
        for (const auto i : order)
            if (i < exporter.files().size())
                tracks.add (object ({ { "trackId", exporter.files()[i].track.toString() }, { "name", exporter.files()[i].name },
                                      { "without", std::round (finding.without[i] * 10.0) / 10.0 } }));
        return tracks;
    };

    juce::Array<juce::var> findings { object ({ { "id", "peak" }, { "db", report->peak.db }, { "at", startsAt + report->peakSeconds },
                                                { "tracks", tracksOf (report->peak) } }) };
    for (size_t i = 0; i < report->ranges.size(); ++i)
        findings.add (object ({ { "id", causes::ranges()[i].id }, { "lowHz", causes::ranges()[i].low }, { "highHz", causes::ranges()[i].high },
                                { "db", report->ranges[i].db }, { "tracks", tracksOf (report->ranges[i]) } }));
    return ok ({ { "causes", findings } });
}

juce::StringArray Session::addedFolders() const
{
    if (forgetsPanels())
        return testFolders;

    auto added = juce::StringArray::fromLines (daw.getSettings().getValue ("browserFolders"));
    added.removeEmptyStrings();
    return added;
}

void Session::setAddedFolders (const juce::StringArray& added)
{
    if (forgetsPanels())
    {
        testFolders = added;
        return;
    }

    daw.getSettings().setValue ("browserFolders", added.joinIntoString ("\n"));
    daw.getSettings().saveIfNeeded();
}

void Session::replyPlaces (Reply reply, const juce::String& path)
{
    // On the browser's thread: Documents or Music can be on a network drive.
    juce::StringArray added;
    for (const auto& f : addedFolders())
        added.add (juce::String::fromUTF8 (f.toRawUTF8())); // the thread's own copies

    browserThread.addJob ([alive = alive, reply, added, path]
    {
        juce::MessageManager::callAsync ([alive, reply, path, places = browser::places (added)]
        {
            if (! *alive)
                return;

            juce::Array<juce::var> list;
            for (const auto& p : places)
                list.add (object ({ { "name", p.name }, { "path", p.path }, { "added", p.added } }));

            auto result = ok ({ { "places", list } });
            if (path.isNotEmpty())
                result.getDynamicObject()->setProperty ("path", path);
            reply (result);
        });
    });
}

void Session::stopPreview()
{
    preview.stop();
    emit ("browser.previewEnded", object ({ { "path", previewPath } }));
}

void Session::listFolder (const juce::String& path, Reply reply)
{
    if (! juce::File::isAbsolutePath (path))
        return reply (fail ("There's no folder to show."));

    const auto mine = ++*listGeneration;
    const auto audioFiles = daw.getEngine().getAudioFileFormatManager().readFormatManager.getWildcardForAllFormats();

    // The thread's own copies of the texts (CLAUDE.md, "Threads and JUCE").
    browserThread.addJob ([alive = alive, generation = listGeneration, mine, reply,
                           path = juce::String::fromUTF8 (path.toRawUTF8()), audioFiles = juce::String::fromUTF8 (audioFiles.toRawUTF8())]
    {
        juce::StringArray endings;
        endings.addTokens (audioFiles.toLowerCase().removeCharacters ("*"), ";", {});

        const juce::File folder (path);
        auto listing = browser::list (folder, [&] (const juce::File& f) { return endings.contains (f.getFileExtension().toLowerCase()); },
                                      [&] { return generation->load() != mine; });
        const auto parent = folder.getParentDirectory();
        const auto parentPath = parent == folder ? juce::String() : parent.getFullPathName();

        juce::MessageManager::callAsync ([alive, reply, stale = generation->load() != mine, listing = std::move (listing), path, parentPath]
        {
            if (! *alive)
                return;

            if (stale) // a later listing cut this one short
                return reply (fail ("Another folder was opened.", "stale"));

            if (! listing.found)
                return reply (fail ("This folder can't be opened. It may have moved, or its drive isn't connected.", "missing"));

            juce::Array<juce::var> folders, files;
            for (const auto& f : listing.folders)
                folders.add (object ({ { "name", f.name }, { "path", f.path } }));
            for (const auto& f : listing.files)
                files.add (object ({ { "name", f.name }, { "path", f.path }, { "kind", browser::nameOf (f.kind) }, { "bytes", f.bytes } }));

            reply (ok ({ { "path", path }, { "parent", parentPath }, { "folders", folders }, { "files", files }, { "truncated", listing.truncated } }));
        });
    });
}

void Session::readLengths (const juce::StringArray& paths, Reply reply)
{
    // The thread's own copies of the texts (CLAUDE.md, "Threads and JUCE").
    juce::StringArray own;
    for (const auto& p : paths)
        own.add (juce::String::fromUTF8 (p.toRawUTF8()));

    const auto mine = ++*lengthGeneration;

    browserThread.addJob ([alive = alive, reply, own, lengths = lengthGeneration, mine, lists = listGeneration, list = listGeneration->load(),
                           &formats = daw.getEngine().getAudioFileFormatManager().readFormatManager]
    {
        juce::Array<juce::var> seconds;
        for (const auto& path : own)
        {
            // Other files are in sight now, or another folder: what was read so far is the answer.
            if (lengths->load() != mine || lists->load() != list)
                break;
            seconds.add (browser::lengthOf (juce::File (path), formats));
        }

        juce::MessageManager::callAsync ([alive, reply, seconds] { if (*alive) reply (ok ({ { "seconds", seconds } })); });
    });
}

void Session::chooseAndImport (te::AudioTrack* track, tracktion::TimePosition start, Reply reply)
{
    // Audio, and songs from other tools: MIDI files, UTAU's UST, OpenUtau's USTX, DAWproject files.
    const auto patterns = daw.getEngine().getAudioFileFormatManager().readFormatManager.getWildcardForAllFormats() + ";*.mid;*.midi;*.ust;*.ustx;*.dawproject";
    chooser = std::make_unique<juce::FileChooser> ("Import", juce::File::getSpecialLocation (juce::File::userMusicDirectory), patterns);

    const auto trackId = track != nullptr ? juce::var (idOf (*track)) : juce::var();

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this, reply, trackId, start] (const juce::FileChooser& fc)
    {
        const auto files = fc.getResults();

        if (files.isEmpty())
            return reply (ok ({ { "cancelled", true } }));

        // The track may have been deleted while the dialog was open.
        importFiles (files, findClipTrack (trackId), start, reply);
    });
}

void Session::importFiles (const juce::Array<juce::File>& filesIn, te::AudioTrack* track, tracktion::TimePosition start, Reply reply)
{
    // Not onto a frozen track (daw/Freeze): its clips are locked.
    if (track != nullptr && isLocked (*track))
        return reply (fail (freeze::lockedMessage (*track)));

    // A song from another DAW (its audio takes a while to unpack), then the rest.
    for (const auto& f : filesIn)
        if (dawproject::isFile (f))
        {
            auto others = filesIn;
            others.removeFirstMatchingValue (f);
            return importDawProject (f, others, track, start, std::move (reply));
        }

    // Song files (MIDI, UST, USTX) become tracks at once; audio files go on below.
    auto files = filesIn;
    juce::Array<juce::var> songTracks;
    juce::StringArray songWarnings, songErrors;

    for (const auto& f : filesIn)
        if (vocal::isSongFile (f))
        {
            files.removeFirstMatchingValue (f);
            const auto result = importSongFile (f);

            if (! (bool) result["ok"])
                songErrors.add (result["error"].toString());
            else
            {
                if (auto* ids = result["trackIds"].getArray())
                    songTracks.addArray (*ids);
                if (auto* w = result["warnings"].getArray())
                    for (const auto& x : *w)
                        songWarnings.add (x.toString());
            }
        }

    if (files.isEmpty())
    {
        if (songTracks.isEmpty())
            return reply (fail (songErrors.joinIntoString ("\n")));

        songWarnings.addArray (songErrors);
        return reply (ok ({ { "trackIds", songTracks }, { "warnings", songWarnings } }));
    }

    if (! songTracks.isEmpty() || ! songErrors.isEmpty())
    {
        // Both kinds at once: the song files' result goes with the audio's.
        songWarnings.addArray (songErrors);
        reply = [reply, songTracks, songWarnings] (juce::var result)
        {
            if (auto* o = result.getDynamicObject(); o != nullptr && (bool) result["ok"])
            {
                juce::Array<juce::var> warnings;
                if (auto* w = result["warnings"].getArray())
                    warnings.addArray (*w);
                for (const auto& w : songWarnings)
                    warnings.add (w);
                o->setProperty ("warnings", warnings);
                o->setProperty ("trackIds", songTracks);
            }
            reply (result);
        };
    }

    // Copying a big file takes a while: it happens on the import thread, and the clips are placed
    // (one undo step) once it's done. Paths are handed over as private copies: juce::File paths
    // share their text between copies, and reading one as wide characters writes into it.
    const auto privateCopy = [] (const juce::File& f) { return juce::File (juce::String::fromUTF8 (f.getFullPathName().toRawUTF8())); };
    juce::Array<juce::File> copies;
    juce::int64 bytes = 0;

    for (const auto& f : files)
    {
        copies.add (privateCopy (f));
        bytes += f.getSize();
    }

    if (bytes > 100 * 1024 * 1024)
        emit ("app.notice", object ({ { "message", "Copying " + (files.size() == 1 ? files.getFirst().getFileName() : juce::String (files.size()) + " files")
                                                   + " into the song..." } }));

    const auto name = files.size() == 1 ? "Import " + files.getFirst().getFileName() : juce::String ("Import Audio");
    const auto trackId = track != nullptr ? juce::var (idOf (*track)) : juce::var();
    const auto song = songSerial;
    const auto audioFolder = privateCopy (project->getAudioFolder());
    const auto bundle = privateCopy (project->getBundle());
    auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;

    importThread.addJob ([this, alive = alive, copies, audioFolder, bundle, &formats, name, trackId, start, song, reply]
    {
        auto prepared = Project::prepareImport (copies, audioFolder, bundle, formats);

        juce::MessageManager::callAsync ([this, alive, prepared = std::move (prepared), name, trackId, start, song, reply]
        {
            if (! *alive)
                return;

            // The song was closed meanwhile: the copies belong to nothing.
            if (project == nullptr || songSerial != song)
            {
                for (const auto& item : prepared)
                    if (item.source != item.original)
                        item.source.deleteFile();

                return reply (fail ("The song was closed before the import finished."));
            }

            // Into an empty song: the first audio file's tempo may be offered as the song's.
            bool wasEmpty = true;
            for (auto* t : te::getAudioTracks (project->getEdit()))
                wasEmpty = wasEmpty && t->getClips().isEmpty() && takes::foldersOf (*t).empty();

            beginEdit (name);
            juce::StringArray errors;
            const auto clips = project->placeImport (prepared, trackId.isVoid() ? nullptr : findClipTrack (trackId), start, errors);

            juce::Array<juce::var> ids;
            for (auto* clip : clips)
                ids.add (idOf (*clip));

            if (clips.isEmpty())
                return reply (fail (errors.isEmpty() ? juce::String ("Nothing was imported.") : errors.joinIntoString ("\n")));

            reply (ok ({ { "clipIds", ids }, { "warnings", errors } }));

            if (wasEmpty)
                offerTempoOf (clips.getFirst());
        });
    });
}

juce::var Session::describeMissing()
{
    juce::Array<juce::var> files;
    for (const auto& m : missingfiles::find (project->getEdit(), project->getBundle()))
        files.add (object ({ { "path", m.file.getFullPathName() }, { "name", m.file.getFileName() }, { "clips", juce::var (m.clips) } }));
    return files;
}

bool Session::missingFilesCommand (const juce::String& type, const juce::var& c, Reply reply)
{
    if (type == "project.missingFiles")
    {
        reply (ok ({ { "files", describeMissing() } }));
        return true;
    }

    // Looks in a folder (asked for without one) for all of them by name.
    if (type == "project.findMissingFiles")
    {
        if (juce::File::isAbsolutePath (c["folder"].toString()))
        {
            lookForMissing (juce::File (c["folder"].toString()), std::move (reply));
            return true;
        }

        chooser = std::make_unique<juce::FileChooser> ("Choose a folder to look in for the missing files", lastFolder());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this, reply] (const juce::FileChooser& fc)
        {
            const auto folder = fc.getResult();
            if (folder == juce::File() || project == nullptr)
                return reply (ok ({ { "cancelled", true } }));
            lookForMissing (folder, reply);
        });
        return true;
    }

    // One of them, from a file the user points to (it may have another name now).
    if (type == "project.replaceMissingFile")
    {
        const auto put = [this, path = c["path"].toString(), reply] (const juce::File& file)
        {
            if (project == nullptr)
                return reply (fail ("The song was closed."));
            for (const auto& m : missingfiles::find (project->getEdit(), project->getBundle()))
                if (m.file.getFullPathName() == path)
                {
                    auto result = missingfiles::canReplace (m, file, daw.getEngine().getAudioFileFormatManager().readFormatManager);
                    if (result.wasOk())
                        result = missingfiles::putBack (m, file, project->getBundle());
                    if (result.failed())
                        return reply (fail (result.getErrorMessage()));
                    noticeFilesComingAndGoing();
                    return reply (ok ({ { "files", describeMissing() } }));
                }
            noticeFilesComingAndGoing();
            reply (ok ({ { "files", describeMissing() } })); // it's back already
        };

        if (juce::File::isAbsolutePath (c["file"].toString()))
        {
            put (juce::File (c["file"].toString()));
            return true;
        }

        const auto name = juce::File (c["path"].toString()).getFileName();
        chooser = std::make_unique<juce::FileChooser> ("Where is " + name + "?", lastFolder(), "*" + juce::File (c["path"].toString()).getFileExtension());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [put, reply] (const juce::FileChooser& fc)
        {
            if (fc.getResult() == juce::File())
                return reply (ok ({ { "cancelled", true } }));
            put (fc.getResult());
        });
        return true;
    }

    return false;
}

void Session::lookForMissing (const juce::File& folder, Reply reply)
{
    // Private copies: juce::File paths share their text between copies, and reading one as wide
    // characters writes into it.
    const auto privateCopy = [] (const juce::File& f) { return juce::File (juce::String::fromUTF8 (f.getFullPathName().toRawUTF8())); };

    auto wanted = missingfiles::find (project->getEdit(), project->getBundle());
    for (auto& m : wanted)
    {
        m.file = privateCopy (m.file);
        m.clips.clear();
    }

    auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;
    lookThread.addJob ([this, alive = alive, stop = stopLooking, folder = privateCopy (folder), bundle = privateCopy (project->getBundle()),
                        wanted = std::move (wanted), &formats, reply, song = songSerial]
    {
        const auto files = missingfiles::lookIn (folder, wanted, formats, *stop);
        int found = 0;
        juce::StringArray errors;
        for (size_t i = 0; i < files.size() && ! *stop; ++i)
            if (files[i] != juce::File())
            {
                if (const auto result = missingfiles::putBack (wanted[i], files[i], bundle); result.wasOk())
                    ++found;
                else
                    errors.add (result.getErrorMessage());
            }

        juce::MessageManager::callAsync ([this, alive, found, errors, reply, song]
        {
            if (! *alive)
                return;
            if (project == nullptr || songSerial != song)
                return reply (fail ("The song was closed."));
            noticeFilesComingAndGoing();
            reply (ok ({ { "found", found }, { "files", describeMissing() }, { "warnings", errors } }));
        });
    });
}

bool Session::padCommand (DrumSampler& drums, const juce::String& type, const juce::var& c, Reply reply)
{
    if (type == "plugin.setKit")
    {
        const auto kit = c["kit"].toString();
        const auto& all = drums::kits();
        const auto found = std::find_if (all.begin(), all.end(), [&] (const auto& k) { return kit == k.id; });

        if (found == all.end())
            reply (fail ("There's no such drum kit."));
        else
        {
            if (kit != drums.kit())
            {
                beginEdit ("Change Drum Kit");
                drums.setKit (kit, &project->getEdit().getUndoManager());
            }
            reply (ok());
        }
        return true;
    }

    if (type != "plugin.setPad" && type != "plugin.loadPads" && type != "plugin.resetPad")
        return false;

    const auto index = (int) number (c["note"], -1.0) - drums::firstNote;

    if (! juce::isPositiveAndBelow (index, drums::numPads))
    {
        reply (fail ("There's no pad on that note."));
        return true;
    }

    auto* um = &project->getEdit().getUndoManager();
    auto pads = drums.pads();
    auto& pad = pads[(size_t) index];

    if (type == "plugin.setPad")
    {
        const auto set = [&c] (const char* key, float& value, float lowest, float highest)
        {
            if (c.hasProperty (key))
                value = (float) juce::jlimit ((double) lowest, (double) highest, number (c[key], value));
        };

        set ("gain", pad.gainDb, -48.0f, 12.0f);
        set ("pan", pad.pan, -1.0f, 1.0f);
        set ("tune", pad.tune, -24.0f, 24.0f);
        set ("decay", pad.decay, 0.0f, 10.0f);
        if (c.hasProperty ("choke"))
            pad.choke = juce::jlimit (0, 8, (int) number (c["choke"], 0.0));
        if (c.hasProperty ("held"))
            pad.held = (bool) c["held"];
        if (const auto name = c["name"].toString().trim(); name.isNotEmpty())
            pad.name = name.substring (0, 60);

        if (c.hasProperty ("start") || c.hasProperty ("end"))
        {
            const auto length = te::AudioFile (daw.getEngine(), drums::fileOf (pad, project->getBundle())).getLength();
            if (pad.file.isEmpty() || length <= 0)
            {
                reply (fail (pad.name + " has no file of its own to play a part of."));
                return true;
            }

            constexpr double least = 0.005;
            pad.end = number (c["end"], pad.end);
            if (pad.end <= 0 || pad.end >= length)
                pad.end = 0;
            const auto stop = pad.end > 0 ? pad.end = juce::jmax (least, pad.end) : length;
            pad.start = juce::jlimit (0.0, juce::jmax (0.0, stop - least), number (c["start"], pad.start));
        }

        // Each setting is its own undo step (the arrow keys on one slider after a drag of another).
        juce::String setting;
        for (const auto* key : { "start", "end", "gain", "pan", "tune", "decay", "choke", "held", "name" })
            if (c.hasProperty (key))
                setting << "/" << key;

        // Unchanged: no undo step (a slider let go where it was).
        const auto gesture = c["gesture"].toString();
        if (pads != drums.pads() || gesture == "start")
        {
            beginGesture (drums.itemID.toString() + "/pad" + juce::String (pad.note) + setting, gesture, "Change " + pad.name);
            drums.setPads (pads, um);
        }

        reply (ok());
        return true;
    }

    if (type == "plugin.resetPad")
    {
        beginEdit ("Reset Pad " + pad.name);
        pad = drums::standardPad (pad.note);
        drums.setPads (pads, um);
        reply (ok());
        return true;
    }

    if (c["paths"].isArray())
    {
        loadPads (drums, pad.note, filesFrom (c["paths"]), reply);
        return true;
    }

    chooser = std::make_unique<juce::FileChooser> ("Choose a sound for " + pad.name, lastFolder(),
                                                   daw.getEngine().getAudioFileFormatManager().readFormatManager.getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this, id = c["id"], note = pad.note, reply] (const juce::FileChooser& fc)
    {
        if (fc.getResults().isEmpty())
            return reply (ok ({ { "cancelled", true } }));

        auto* target = project != nullptr ? dynamic_cast<DrumSampler*> (findPlugin (id)) : nullptr;
        if (target == nullptr)
            return reply (fail ("That instrument no longer exists."));

        loadPads (*target, note, fc.getResults(), reply);
    });
    return true;
}

void Session::loadPads (DrumSampler& drums, int note, const juce::Array<juce::File>& filesIn, Reply reply)
{
    const auto room = drums::firstNote + drums::numPads - note;
    const auto left = juce::jmax (0, filesIn.size() - room);

    // Private copies for the import thread, which copies the files into the song (as importFiles does).
    const auto privateCopy = [] (const juce::File& f) { return juce::File (juce::String::fromUTF8 (f.getFullPathName().toRawUTF8())); };
    juce::Array<juce::File> copies;
    for (int i = 0; i < juce::jmin (room, filesIn.size()); ++i)
        copies.add (privateCopy (filesIn[i]));

    if (copies.isEmpty())
        return reply (fail ("There's no sound file to put on the pad."));

    const auto song = songSerial;
    auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;

    importThread.addJob ([this, alive = alive, copies, rate = drums.soundRate(), bundle = privateCopy (project->getBundle()), &formats, id = drums.itemID.toString(), note, left, song, reply]
    {
        juce::StringArray paths, errors;
        std::vector<std::shared_ptr<const drums::Sample>> samples; // read here, so the window doesn't wait

        for (const auto& file : copies)
        {
            const auto from = drumfiles::readable (file, bundle, formats);
            const auto sample = drums::readSample (formats, from, rate);
            const auto path = sample != nullptr ? drumfiles::bringIn (from, bundle) : juce::String();

            if (path.isNotEmpty())
            {
                paths.add (path);
                samples.push_back (sample);
            }
            else
                errors.add (sample != nullptr ? "Couldn't copy " + file.getFileName() + " into the song."
                                     : file.getFileName() + " isn't an audio file " LABEL_PRODUCT_NAME " can read.");
        }

        if (left > 0)
            errors.add ("The kit has no pads left for " + juce::String (left) + (left == 1 ? " more file." : " more files."));

        juce::MessageManager::callAsync ([this, alive, id, note, song, paths, errors, copies, samples, rate, reply]
        {
            if (! *alive)
                return;

            auto* target = project != nullptr && songSerial == song ? dynamic_cast<DrumSampler*> (findPlugin (id)) : nullptr;
            if (target == nullptr)
                return reply (fail ("The instrument was removed before the sounds were copied."));
            if (auto* track = frozenTargetOf ("plugin.loadPads", object ({ { "id", id } }))) // or being frozen
                return reply (fail (freeze::lockedMessage (*track)));
            if (! paths.isEmpty() && ! target->bundle().getChildFile (paths[0]).existsAsFile())
                return reply (fail ("The song was saved elsewhere while the sounds were copied. Try again."));
            if (paths.isEmpty())
                return reply (fail (errors.joinIntoString ("\n")));

            auto pads = target->pads();
            for (int i = 0; i < paths.size(); ++i)
            {
                // The sound changes; how the pad plays (its level, tuning, choke group) stays.
                auto& pad = pads[(size_t) (note - drums::firstNote + i)];
                pad.file = paths[i];
                pad.start = pad.end = 0; // all of it
                target->offer (paths[i], samples[(size_t) i], rate);
                pad.name = paths[i].fromLastOccurrenceOf ("/", false, false).upToLastOccurrenceOf (".", false, false);
            }

            beginEdit (paths.size() == 1 ? "Load " + pads[(size_t) (note - drums::firstNote)].name : juce::String ("Load Pads"));
            target->setPads (pads, &undo());
            reply (ok ({ { "warnings", errors } }));
        });
    });
}

bool Session::soundCommand (Sampler& target, const juce::String& type, const juce::var& c, Reply reply)
{
    if (type == "plugin.setSound")
    {
        const auto was = target.sound();
        auto sound = was;
        juce::String setting; // each is its own undo step, as for the pads
        const auto given = [&] (const char* key)
        {
            if (! c.hasProperty (key))
                return false;
            setting << "/" << key;
            return true;
        };

        if (given ("root"))         sound.root = juce::jlimit (0, 127, (int) number (c["root"], sound.root));
        if (given ("start"))        sound.start = juce::jmax (0.0, number (c["start"], sound.start));
        if (given ("end"))          sound.end = juce::jmax (0.0, number (c["end"], sound.end));
        if (given ("loop"))         sound.loop = (bool) c["loop"];
        if (given ("loopStart"))    sound.loopStart = juce::jmax (0.0, number (c["loopStart"], sound.loopStart));
        if (given ("loopEnd"))      sound.loopEnd = juce::jmax (0.0, number (c["loopEnd"], sound.loopEnd));
        if (given ("oneShot"))      sound.oneShot = (bool) c["oneShot"];
        sound = sampler::inOrder (sound);

        const auto gesture = c["gesture"].toString();
        if (! (sound == was) || gesture == "start")
        {
            beginGesture (target.itemID.toString() + "/sound" + setting, gesture, "Change " + (sound.name.isEmpty() ? target.getName() : sound.name));
            target.setSound (sound, &project->getEdit().getUndoManager());
        }

        reply (ok());
        return true;
    }

    if (type != "plugin.loadSound")
        return false;

    if (c["paths"].isArray())
    {
        loadSound (target, filesFrom (c["paths"]), reply);
        return true;
    }

    chooser = std::make_unique<juce::FileChooser> ("Choose a sound for the sampler", lastFolder(),
                                                   daw.getEngine().getAudioFileFormatManager().readFormatManager.getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, id = c["id"], reply] (const juce::FileChooser& fc)
    {
        if (fc.getResults().isEmpty())
            return reply (ok ({ { "cancelled", true } }));

        auto* found = project != nullptr ? dynamic_cast<Sampler*> (findPlugin (id)) : nullptr;
        if (found == nullptr)
            return reply (fail ("That instrument no longer exists."));

        loadSound (*found, fc.getResults(), reply);
    });
    return true;
}

void Session::loadSound (Sampler& sampler, const juce::Array<juce::File>& files, Reply reply)
{
    if (files.isEmpty())
        return reply (fail ("There's no sound file to load."));

    // As loadPads: the import thread copies the file into the song and reads it.
    const auto privateCopy = [] (const juce::File& f) { return juce::File (juce::String::fromUTF8 (f.getFullPathName().toRawUTF8())); };
    const auto song = songSerial;
    auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;

    importThread.addJob ([this, alive = alive, file = privateCopy (files[0]), more = files.size() > 1, rate = sampler.soundRate(),
                          bundle = privateCopy (project->getBundle()), &formats, id = sampler.itemID.toString(), song, reply]
    {
        const auto from = drumfiles::readable (file, bundle, formats);
        const auto sample = drums::readSample (formats, from, rate);
        auto sound = sampler::settingsFor (formats, from);
        sound.file = sample != nullptr ? drumfiles::bringIn (from, bundle) : juce::String();
        const auto error = sample == nullptr ? file.getFileName() + " isn't an audio file " LABEL_PRODUCT_NAME " can read."
                         : sound.file.isEmpty() ? "Couldn't copy " + file.getFileName() + " into the song." : juce::String();

        juce::MessageManager::callAsync ([this, alive, id, song, sample, sound, error, more, rate, reply]
        {
            if (! *alive)
                return;

            auto* target = project != nullptr && songSerial == song ? dynamic_cast<Sampler*> (findPlugin (id)) : nullptr;
            if (target == nullptr)
                return reply (fail ("The instrument was removed before the sound was copied."));
            if (auto* track = frozenTargetOf ("plugin.loadSound", object ({ { "id", id } }))) // or being frozen
                return reply (fail (freeze::lockedMessage (*track)));
            if (error.isNotEmpty())
                return reply (fail (error));
            if (! target->bundle().getChildFile (sound.file).existsAsFile())
                return reply (fail ("The song was saved elsewhere while the sound was copied. Try again."));

            // Which part plays and its root note belong to the file; one-shot is how the user plays it.
            auto next = sound;
            next.oneShot = target->sound().oneShot;
            target->offer (next.file, sample, rate);
            beginEdit ("Load " + next.name);
            target->setSound (next, &undo());

            juce::StringArray warnings;
            if (more)
                warnings.add ("The sampler plays one sound: only " + next.name + " was loaded.");
            reply (ok ({ { "warnings", warnings } }));
        });
    });
}

void Session::offerTempoOf (te::Clip* first)
{
    // Time and pitch step 4: a file that plays as recorded (no loop data saying its tempo), put
    // into an empty song at one tempo. Its detected tempo is offered once it's known, if the song
    // is still as it was then (same song, the clip still there, the tempo not changed meanwhile).
    auto* wave = dynamic_cast<te::WaveAudioClip*> (first);
    auto& edit = project->getEdit();
    if (wave == nullptr || ! offerDetectedTempo() || cliptempo::follows (*wave) || tempo::changesOf (edit).size() != 1)
        return;

    const auto clipId = idOf (*wave);
    const auto clipName = wave->getName();
    const auto songBpm = edit.tempoSequence.getBpmAt (tracktion::TimePosition());

    detectTempo (wave->getOriginalFile(), [this, clipId, clipName, songBpm, song = songSerial] (std::optional<double> bpm)
    {
        if (! bpm.has_value() || project == nullptr || songSerial != song || findClip (clipId) == nullptr || ! offerDetectedTempo())
            return;

        auto& e = project->getEdit();
        if (tempo::changesOf (e).size() != 1 || std::abs (e.tempoSequence.getBpmAt (tracktion::TimePosition()) - songBpm) > 1.0e-6
            || std::abs (*bpm - songBpm) < 0.5)
            return;

        emit ("tempo.offer", object ({ { "clipId", clipId }, { "name", clipName }, { "bpm", *bpm }, { "songBpm", songBpm }, { "song", songSerial } }));
    });
}

juce::File Session::findImportedVoice (const juce::String& named, const juce::File& songFile)
{
    auto name = named.trim().replace ("\\", "/");
    if (name.isEmpty())
        return {};

    // A full path that's here.
    if (juce::File::isAbsolutePath (name) && juce::File (name).isDirectory())
        return juce::File (name);

    // UTAU's "%VOICE%teto" (its own voice folder), or a path from another PC: the last part.
    name = name.fromLastOccurrenceOf ("%", false, false);
    name = name.fromLastOccurrenceOf ("/", false, false).trim();
    if (name.isEmpty())
        return {};

    // Where voices live on this PC: the folders holding the voices this song and the last song
    // used, and the song file's own folder.
    juce::Array<juce::File> places;
    const auto addPlace = [&] (const juce::File& f)
    {
        if (f.isDirectory() && ! places.contains (f))
            places.add (f);
    };

    for (auto* t : te::getAudioTracks (project->getEdit()))
        if (auto* plugin = vocals::pluginOf (*t))
            addPlace (plugin->getVoiceFolder().getParentDirectory());
    addPlace (juce::File (daw.getSettings().getValue ("lastVoicebank")).getParentDirectory());
    addPlace (songFile.getParentDirectory());
    // A voicebank's own sample song ("Rei/samples/song.ust"): the bank holds the song's folder.
    addPlace (songFile.getParentDirectory().getParentDirectory());
    addPlace (songFile.getParentDirectory().getParentDirectory().getParentDirectory());

    // "Rei ver3.1.1" and "Rei_v3.5" are the same voice in other versions: compare without them.
    const auto withoutVersion = [] (juce::String n)
    {
        n = n.trim();
        const auto lower = n.toLowerCase();
        for (int i = n.length() - 1; i > 0; --i)
            if (! juce::CharacterFunctions::isDigit (n[i]) && n[i] != '.')
            {
                const auto digitsFrom = i + 1;
                if (digitsFrom >= n.length())
                    return n;
                auto cut = i + 1;
                if (lower.substring (0, cut).endsWith ("ver")) cut -= 3;
                else if (lower.substring (0, cut).endsWith ("v")) cut -= 1;
                return n.substring (0, cut).trimEnd().trimCharactersAtEnd ("_- ");
            }
        return n;
    };

    const auto matches = [&] (const juce::File& folder, bool loosely)
    {
        if (! folder.getChildFile ("oto.ini").existsAsFile() && ! folder.getChildFile ("character.txt").existsAsFile()
            && ! folder.getChildFile ("character.yaml").existsAsFile() && ! folder.getChildFile ("dsconfig.yaml").existsAsFile())
            return false;

        const auto voiceName = vocal::readVoiceTerms (folder, {}).name;
        if (folder.getFileName().equalsIgnoreCase (name) || voiceName.equalsIgnoreCase (name))
            return true;

        const auto wanted = withoutVersion (name);
        return loosely && wanted.length() >= 2
            && (withoutVersion (folder.getFileName()).equalsIgnoreCase (wanted) || withoutVersion (voiceName).equalsIgnoreCase (wanted));
    };

    // Exact names first, then the same name in another version.
    for (const auto loosely : { false, true })
        for (const auto& place : places)
        {
            if (matches (place, loosely))
                return place;

            for (const auto& folder : place.findChildFiles (juce::File::findDirectories, false))
            {
                if (matches (folder, loosely))
                    return folder;

                // A voice unpacked into a folder of its own ("Rei ver3.5/Rei ver3.5").
                if (const auto inner = folder.findChildFiles (juce::File::findDirectories, false); inner.size() == 1 && matches (inner.getFirst(), loosely))
                    return inner.getFirst();
            }
        }

    return {};
}

void Session::importDawProject (const juce::File& file, juce::Array<juce::File> others, te::AudioTrack* track, tracktion::TimePosition start, Reply reply)
{
    const auto privateCopy = [] (const juce::File& f) { return juce::File (juce::String::fromUTF8 (f.getFullPathName().toRawUTF8())); };
    const auto name = file.getFileName();
    if (file.getSize() > 100 * 1024 * 1024)
        emit ("app.notice", object ({ { "message", "Copying " + name + " into the song..." } }));

    const auto song = songSerial;
    auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;
    const auto trackId = track != nullptr ? juce::var (idOf (*track)) : juce::var();

    importThread.addJob ([this, alive = alive, stop = stopDetecting, file = privateCopy (file), audioFolder = privateCopy (project->getAudioFolder()),
                          bundle = privateCopy (project->getBundle()), &formats, name, others, trackId, start, song, reply]
    {
        juce::String why;
        auto package = dawproject::open (file, audioFolder, bundle, formats, why, [stop] { return stop->load(); });

        juce::MessageManager::callAsync ([this, alive, package = std::move (package), why, name, others, trackId, start, song, reply]() mutable
        {
            if (! *alive)
                return;

            const auto closed = project == nullptr || songSerial != song;
            juce::StringArray warnings;
            juce::Array<juce::var> ids;
            if (closed || inTurn)
            {
                package.discard();
                return reply (fail (closed ? juce::String ("The song was closed before the import finished.")
                                           : "Wait until the assistant has finished, then import " + name + "."));
            }

            if (package.project != nullptr)
            {
                beginEdit ("Import " + name);
                auto placed = dawproject::place (*project, package);
                warnings = placed.warnings;
                for (auto* t : placed.tracks)
                    ids.add (idOf (*t));
                if (ids.isEmpty())
                {
                    package.discard();
                    why = "There's nothing to import in " + name + ".";
                }
            }
            if (ids.isEmpty() && others.isEmpty())
                return reply (fail (why));
            if (ids.isEmpty())
                warnings.add (why);

            const auto answer = [reply, ids, warnings] (juce::var result)
            {
                auto all = ids;
                auto said = warnings;
                if (auto* more = result["trackIds"].getArray())
                    all.addArray (*more);
                if (auto* w = result["warnings"].getArray())
                    for (const auto& x : *w)
                        said.add (x.toString());
                if (! (bool) result["ok"])
                {
                    said.add (result["error"].toString());
                    if (ids.isEmpty())
                        return reply (fail (said.joinIntoString ("\n")));
                }
                juce::Array<juce::var> list;
                for (const auto& w : said)
                    list.add (w);
                auto made = object ({ { "trackIds", all }, { "warnings", list } });
                if (result["clipIds"].isArray())
                    made.getDynamicObject()->setProperty ("clipIds", result["clipIds"]);
                made.getDynamicObject()->setProperty ("ok", true);
                reply (made);
            };
            if (others.isEmpty())
                return answer (ok());
            importFiles (others, findClipTrack (trackId), start, answer);
        });
    });
}

juce::var Session::importSongFile (const juce::File& file)
{
    juce::String error;
    const auto song = vocal::importSong (file, error);

    if (song.parts.empty())
        return fail (error.isNotEmpty() ? error : "There's nothing to import in " + file.getFileName() + ".");

    if (inTurn)
        return fail ("Wait until the assistant has finished, then import " + file.getFileName() + ".");

    auto& edit = project->getEdit();
    juce::StringArray warnings (song.warnings);

    // An empty song takes the file's tempo map and time signature; a song with clips keeps its own
    // (the notes land on the same bars and beats, at the song's tempo).
    bool empty = true;
    for (auto* t : te::getAudioTracks (edit))
        empty = empty && t->getClips().isEmpty();

    SessionCommands commands (*this);
    const auto call = [&commands] (juce::var command) { return commands.send (command); };

    beginTurn ("Import " + file.getFileName());

    if (empty)
    {
        if (song.hasTimeSignature)
            call (object ({ { "type", "timeSignature.set" }, { "numerator", song.numerator }, { "denominator", song.denominator } }));

        // Changes along the song, at their bars. Label keeps one beat note per song (daw/Tempo.h).
        juce::StringArray otherBeat;
        std::vector<vocal::ImportedSong::Meter> leftOut;
        for (const auto& m : vocal::metersOnBeat (song, tempo::metersOf (edit).front().numerator, tempo::denominatorOf (edit), tempo::maxNumerator, leftOut))
            call (object ({ { "type", "timeSignature.add" }, { "bar", m.bar }, { "numerator", m.numerator } }));
        for (const auto& m : leftOut)
            otherBeat.add (juce::String (m.numerator) + "/" + juce::String (m.denominator) + " at bar " + juce::String (m.bar));

        if (! otherBeat.isEmpty())
            warnings.add ("Left out (Label keeps the song's beat note, " + juce::String (tempo::denominatorOf (edit)) + ", throughout): "
                          + otherBeat.joinIntoString (", ") + ".");

        const auto denominator = edit.tempoSequence.getTimeSig (0)->denominator.get();
        call (object ({ { "type", "tempo.set" }, { "index", 0 }, { "bpm", song.tempos.front().second } }));

        for (size_t i = 1; i < song.tempos.size(); ++i)
            call (object ({ { "type", "tempo.add" }, { "beat", song.tempos[i].first * denominator / 4.0 }, { "bpm", song.tempos[i].second } }));
    }
    else if (std::abs (edit.tempoSequence.getTempo (0)->getBpm() - song.tempos.front().second) > 0.01 || song.tempos.size() > 1)
    {
        warnings.add ("The song keeps its own tempo; " + file.getFileName() + " was at "
                      + juce::String (song.tempos.front().second, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " BPM"
                      + (song.tempos.size() > 1 ? " with tempo changes." : "."));
    }

    // Label's beat is the time signature's denominator note; the file's are quarter notes.
    const auto* sig = edit.tempoSequence.getTimeSig (0);
    const auto toBeats = sig->denominator.get() / 4.0;
    const auto secondsAt = [&edit] (double beat) { return edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds(); };

    juce::Array<juce::var> trackIds;

    for (const auto& part : song.parts)
    {
        const auto added = call (part.vocal ? object ({ { "type", "track.add" }, { "kind", "vocal" } })
                                            : object ({ { "type", "track.add" }, { "kind", "instrument" }, { "preset", part.drums ? "drums" : "keys" } }));
        if (! (bool) added["ok"])
        {
            warnings.add (part.name + ": " + added["error"].toString());
            continue;
        }

        const auto trackId = added["id"];
        trackIds.add (trackId);
        call (object ({ { "type", "track.rename" }, { "id", trackId }, { "name", part.name } }));

        if (part.vocal)
        {
            if (const auto voice = findImportedVoice (part.voice, file); voice != juce::File())
                call (object ({ { "type", "vocal.setVoice" }, { "trackId", trackId }, { "path", voice.getFullPathName() } }));
            else if (part.voice.isNotEmpty())
                warnings.add (part.name + ": the voice \"" + part.voice.fromLastOccurrenceOf ("%", false, false)
                              + "\" isn't in a folder Label knows. Choose it in the track's header.");

            if (part.language.isNotEmpty())
                call (object ({ { "type", "vocal.setLanguage" }, { "trackId", trackId }, { "language", part.language } }));
        }

        // One clip from the bar of the first note to the end of the bar of the last.
        double first = 1.0e12, last = 0;
        for (const auto& n : part.notes)
        {
            first = std::min (first, n.start * toBeats);
            last = std::max (last, n.end() * toBeats);
        }

        const auto clipStart = tempo::beatOfBar (edit, tempo::barAt (edit, first));
        const auto lastBar = tempo::barAt (edit, std::max (first, last - 1.0e-9));
        const auto clipEnd = std::max (tempo::beatOfBar (edit, tempo::barAt (edit, first) + 1), tempo::beatOfBar (edit, lastBar + 1));
        const auto clip = call (object ({ { "type", "clip.addMidi" }, { "trackId", trackId },
                                          { "start", secondsAt (clipStart) }, { "length", secondsAt (clipEnd) - secondsAt (clipStart) } }));
        if (! (bool) clip["ok"])
            continue;

        juce::Array<juce::var> notes;
        for (const auto& n : part.notes)
        {
            auto note = object ({ { "pitch", n.pitch }, { "start", n.start * toBeats - clipStart }, { "length", n.length * toBeats },
                                  { "velocity", n.velocity } });
            if (part.vocal && n.lyric.isNotEmpty())
                note.getDynamicObject()->setProperty ("lyric", n.lyric);
            if (n.expression.vibratoDepth >= 0)
            {
                note.getDynamicObject()->setProperty ("vibratoDepth", n.expression.vibratoDepth);
                note.getDynamicObject()->setProperty ("vibratoRate", n.expression.vibratoRate);
                note.getDynamicObject()->setProperty ("vibratoDelay", n.expression.vibratoDelay);
            }
            notes.add (note);
        }

        call (object ({ { "type", "clip.setNotes" }, { "id", clip["id"] }, { "notes", notes }, { "action", "Import" } }));
        call (object ({ { "type", "clip.rename" }, { "id", clip["id"] }, { "name", part.name } }));

        // Controller lanes (mod wheel, sustain, pitch bend, ...), in the clip's beats like its
        // notes. A value set before the clip starts (a file's set-up at its very start) is the
        // one in effect there, so it goes at the clip's start; one at or after its end (a pedal
        // let go on the last bar line) goes just inside it, or it would never be sent. A value
        // repeating the one before it is left out.
        const auto clipBeats = clipEnd - clipStart;
        for (const auto& [lane, events] : part.controllers)
        {
            std::vector<std::pair<double, int>> kept;
            std::optional<int> before;
            for (const auto& [beat, value] : events)
            {
                const auto at = juce::jmin (beat * toBeats - clipStart, clipBeats - 1.0 / 64.0);
                if (at < 0)
                {
                    before = value;
                    continue;
                }
                if (before.has_value() && at > 1.0e-9)
                    kept.emplace_back (0.0, *before);
                before.reset();
                kept.emplace_back (at, value);
            }
            if (before.has_value())
                kept.emplace_back (0.0, *before);

            std::vector<std::pair<double, int>> changes;
            for (const auto& e : kept)
                if (changes.empty() || changes.back().second != e.second)
                    changes.push_back (e);

            // A lane holds controllers::maxEvents: a denser one (a bend on every tick) is thinned
            // evenly, its last value kept.
            const auto readable = lane == "pitchBend" ? juce::String ("pitch bend") : "CC " + lane.fromFirstOccurrenceOf ("cc", false, false);
            if ((int) changes.size() > controllers::maxEvents)
            {
                const auto step = (double) changes.size() / (double) (controllers::maxEvents - 1);
                std::vector<std::pair<double, int>> thinned;
                for (double i = 0; (size_t) i < changes.size() - 1 && (int) thinned.size() < controllers::maxEvents - 1; i += step)
                    thinned.push_back (changes[(size_t) i]);
                thinned.push_back (changes.back());
                changes = std::move (thinned);
                warnings.add (part.name + ": its " + readable + " had more events than a lane holds; every few were kept.");
            }

            juce::Array<juce::var> points;
            for (const auto& [at, value] : changes)
            {
                points.add (at);
                points.add (value);
            }

            if (! points.isEmpty())
                if (const auto set = call (object ({ { "type", "clip.setControllers" }, { "id", clip["id"] }, { "lane", lane }, { "points", points }, { "action", "Import" } }));
                    ! (bool) set["ok"])
                    warnings.add (part.name + ": its " + readable + " was left out (" + set["error"].toString() + ").");
        }

        // UTAU's pitch bends: the clip's pitch curve, sung against flat notes (automatic pitch
        // off), as they were drawn (vocal::pitchCurveFrom).
        if (part.vocal && ! part.pitchCurve.empty())
        {
            juce::Array<juce::var> points;
            for (const auto& [beat, cents] : part.pitchCurve)
            {
                points.add (beat * toBeats - clipStart);
                points.add (cents);
            }
            call (object ({ { "type", "clip.setCurve" }, { "id", clip["id"] }, { "param", "pitch" }, { "points", points }, { "action", "Import" } }));
            call (object ({ { "type", "vocal.setExpression" }, { "trackId", trackId }, { "strength", 0.0 } }));
        }
    }

    endTurn();

    if (trackIds.isEmpty())
        return fail ("Nothing from " + file.getFileName() + " could be added." + (warnings.isEmpty() ? juce::String() : "\n" + warnings.joinIntoString ("\n")));

    juce::Array<juce::var> w;
    for (const auto& x : warnings)
        w.add (x);
    return ok ({ { "trackIds", trackIds }, { "format", song.format }, { "warnings", w } });
}

void Session::handleDrop (const juce::var& payload)
{
    auto files = filesFrom (payload["__juce__files"]);

    // A dropped song opens instead of importing.
    for (const auto& f : files)
    {
        if (isSong (f))
            return requestOpen (f);
        if (voicezip::isVoice (f) || voicezip::isVoiceFolder (f))
            return dropVoice (f, payload["trackId"]);
    }

    files.removeIf ([] (const juce::File& f) { return f.isDirectory(); });

    if (files.isEmpty())
    {
        emit ("app.notice", object ({ { "message", "Drop audio, MIDI, UST or USTX files to import them, or a ." LABEL_PROJECT_EXTENSION " song folder to open it." } }));
        return;
    }

    const auto tell = [this] (juce::var result)
    {
        if (! (bool) result["ok"] || result["warnings"].size() > 0)
            emit ("app.notice", object ({ { "message", (bool) result["ok"] ? result["warnings"][0] : result["error"] } }));
    };

    // On a drum pad: its sound, and the next pads' for more files.
    if (payload["padOf"].isString())
        return handle ("plugin.loadPads", object ({ { "type", "plugin.loadPads" }, { "id", payload["padOf"] }, { "note", payload["note"] }, { "paths", payload["__juce__files"] } }), tell);

    if (payload["soundOf"].isString())
        return handle ("plugin.loadSound", object ({ { "type", "plugin.loadSound" }, { "id", payload["soundOf"] }, { "paths", payload["__juce__files"] } }), tell);

    auto* track = findClipTrack (payload["trackId"]);

    importFiles (files, track, seconds (payload["time"]), tell);
}

//==============================================================================
void Session::updateVocals()
{
    if (project == nullptr)
        return;

    // Before a song that just opened asks for its phrases.
    vocalEngine->setPlayhead (project->getEdit().getTransport().getPosition().inSeconds());

    for (auto* track : te::getAudioTracks (project->getEdit()))
    {
        auto* vocal = vocals::pluginOf (*track);

        if (vocal == nullptr)
            continue;

        if (! vocal->getRenderer().onStatusChanged)
            vocal->getRenderer().onStatusChanged = [this] { triggerAsyncUpdate(); };

        auto& errors = voiceErrors[idOf (*track)];
        errors.clear();
        vocals::updateRenderer (*track, &errors);
    }
}

juce::var Session::describeVocal (te::AudioTrack& track)
{
    auto* vocal = vocals::pluginOf (track);

    if (vocal == nullptr)
        return {};

    // A DiffSinger track's notice: why a phrase couldn't be sung (the helper crashed, a model failed).
    const auto voice = describeVoice (vocal->getVoiceFolder(), vocal->getLanguage(), voiceErrors[idOf (track)][vocal->getVoicePath()],
                                      vocal->getRenderer().getStatus().problem, vocal->getSpeaker());

    const auto& renderer = vocal->getRenderer();
    const auto status = renderer.getStatus();
    juce::Array<juce::var> missing;
    for (const auto& lyric : status.missing)
        missing.add (lyric);

    // The sounds each note starts, per clip and note index: { alias, lead, sounds: [{ alias, lead,
    // overlap }] } (lead: seconds a sound begins before its note; overlap: seconds it crossfades
    // with the sound before). Notes not rendered yet have none.
    std::map<te::MidiClip*, juce::Array<juce::var>> byClip;

    for (const auto& p : renderer.getPhonemes())
    {
        const auto ref = vocals::sourceOf (track, p.source);
        auto* note = ref.clip != nullptr ? ref.clip->getSequence().getNotes()[ref.index] : nullptr;

        if (note == nullptr)
            continue;

        auto& list = byClip[ref.clip];
        while (list.size() < ref.clip->getSequence().getNotes().size())
            list.add (juce::var());

        // An English note sings several sounds ("す うぃ と"): "alias" lists them together, "lead"
        // is the first one's, "sounds" has each.
        const auto noteStart = note->getEditTimeRange (*ref.clip).getStart().inSeconds();
        auto sound = object ({ { "alias", p.alias }, { "lead", noteStart - p.begin }, { "overlap", p.overlap } });

        // A DiffSinger phoneme's word: the index of the word's first note, when it's in this clip.
        if (p.wordSource >= 0)
            if (const auto word = vocals::sourceOf (track, p.wordSource); word.clip == ref.clip)
                sound.getDynamicObject()->setProperty ("word", word.index);

        if (auto* existing = list[ref.index].getDynamicObject())
        {
            existing->setProperty ("alias", existing->getProperty ("alias").toString() + " " + (p.alias.isNotEmpty() ? p.alias : "?"));
            existing->getProperty ("sounds").getArray()->add (sound);
            continue;
        }

        list.set (ref.index, object ({ { "alias", p.alias }, { "lead", juce::jmax (0.0, noteStart - p.begin) },
                                       { "sounds", juce::Array<juce::var> { sound } } }));
    }

    auto phonemes = object ({});
    for (auto& [clip, list] : byClip)
        phonemes.getDynamicObject()->setProperty (idOf (*clip), list);

    return object ({ { "voice", voice },
                     { "phrases", status.phrases },
                     { "rendered", status.rendered },
                     { "silent", vocal::TrackRenderer::toVar (status.silent) },
                     { "missing", missing },
                     { "unplayable", vocal::TrackRenderer::toVar (status.unplayable) },
                     { "expression", vocal->getExpressionStrength() },
                     { "language", vocal->getLanguage() },
                     { "view", idOf (track) + "/" + juce::String (status.generation) },
                     { "phonemes", phonemes } });
}

juce::var Session::describeVoice (const juce::File& folder, const juce::String& language, juce::String error, const juce::String& notice,
                                  const juce::String& speaker)
{
    if (folder == juce::File())
        return {};

    if (vocalEngine->isDiffSinger (folder))
    {
        juce::String loadError;
        auto ds = vocalEngine->getDiffSingerVoice (folder, language, loadError);
        const auto colours = vocal::describeColours (ds.get(), speaker);
        return object ({ { "path", folder.getFullPathName() },
                         { "kind", "diffsinger" },
                         { "name", ds != nullptr ? juce::String::fromUTF8 (ds->name.c_str()) : folder.getFileName() },
                         { "error", loadError.isNotEmpty() ? juce::var (loadError) : juce::var() },
                         { "notice", ds != nullptr && notice.isNotEmpty() ? juce::var (notice) : juce::var() },
                         { "vocoder", ds != nullptr ? describeVocoder (*ds) : juce::var() },
                         { "lanes", ds != nullptr ? lanesOf (*ds) : juce::var() },
                         { "languages", vocal::describeLanguages (ds.get()) },
                         { "colours", colours.list },
                         { "colour", colours.sung } });
    }

    auto bank = error.isEmpty() ? vocalEngine->getVoicebank (folder, error) : nullptr;
    return object ({ { "path", folder.getFullPathName() },
                     { "kind", "utau" },
                     { "name", bank != nullptr ? bank->getName() : folder.getFileName() },
                     { "error", error.isNotEmpty() ? juce::var (error) : juce::var() } });
}

juce::var Session::checkVoice (const juce::File& folder, const juce::String& language, juce::File& voiceFolder)
{
    juce::String error;

    if (! folder.isDirectory())
    {
        // Out of the list of voices, unless its drive is only unplugged.
        if (folder.getParentDirectory().isDirectory())
            yourvoices::forget (daw.getSettings(), folder);
        return fail ("There's no voice at " + folder.getFullPathName() + " any more.");
    }

    // A DiffSinger voice: a folder of models (dsconfig.yaml) rather than recordings (oto.ini).
    if (vocalEngine->isDiffSinger (folder))
    {
        auto voice = vocalEngine->getDiffSingerVoice (folder, language, error);

        if (voice == nullptr)
            return fail (error);

        voiceFolder = folder;
        return ok ({ { "name", juce::String::fromUTF8 (voice->name.c_str()) }, { "kind", "diffsinger" } });
    }

    auto bank = vocalEngine->getVoicebank (folder, error);

    if (bank == nullptr)
        return fail (error);

    // The bank may have been found inside the chosen folder.
    voiceFolder = bank->getFolder();
    return ok ({ { "name", bank->getName() }, { "kind", "utau" } });
}

juce::var Session::listVoices()
{
    auto voices = yourvoices::list (daw.getSettings());

    // One in a song from another computer, or from before Label kept this list.
    const auto add = [&] (const juce::File& folder, const juce::String& language)
    {
        const auto path = folder.getFullPathName();
        if (folder == juce::File() || std::any_of (voices.begin(), voices.end(), [&] (const auto& v) { return yourvoices::samePath (v.path, path); }))
            return;
        if (const auto voice = describeVoice (folder, language, {}, {}); voice["error"].isVoid())
            voices.push_back ({ path, voice["name"].toString(), voice["kind"].toString() });
    };

    for (auto* track : te::getAudioTracks (project->getEdit()))
        if (auto* vocal = vocals::pluginOf (*track))
        {
            add (vocal->getVoiceFolder(), vocal->getLanguage());
            for (auto* clip : track->getClips())
                if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                    if (const auto path = vocals::voicePathOf (*midi); path.isNotEmpty())
                        add (vocals::folderOfVoicePath (path), vocal->getLanguage());
        }

    return yourvoices::toVar (voices);
}

juce::var Session::setVoice (te::AudioTrack& track, const juce::File& folder, bool rememberAsLast)
{
    auto* vocal = vocals::pluginOf (track);

    if (vocal == nullptr)
        return fail ("That vocal track no longer exists.");

    juce::File voiceFolder;
    auto result = checkVoice (folder, vocal->getLanguage(), voiceFolder);

    if (! (bool) result["ok"])
        return result;

    beginEdit ("Choose Voice");
    const auto was = vocal->getVoicePath();
    vocal->setVoiceFolder (voiceFolder, &undo());
    followMovedVoices (was, voiceFolder, vocal->getLanguage(), result);
    yourvoices::add (daw.getSettings(), { voiceFolder.getFullPathName(), result["name"].toString(), result["kind"].toString() });

    // New vocal tracks start with the voice the user last picked in the folder chooser.
    if (rememberAsLast)
        daw.getSettings().setValue ("lastVoicebank", voiceFolder.getFullPathName());

    return result;
}

void Session::followMovedVoices (const juce::String& missing, const juce::File& folder, const juce::String& language, juce::var& reply)
{
    auto moved = vocals::movedWith (project->getEdit(), missing, folder);
    for (size_t i = 1; i < moved.size();) // the first is the one just checked
    {
        juce::File voiceFolder;
        const auto checked = checkVoice (moved[i].second, language, voiceFolder);
        if (! (bool) checked["ok"])
        {
            moved.erase (moved.begin() + (std::ptrdiff_t) i);
            continue;
        }
        moved[i++].second = voiceFolder;
        yourvoices::add (daw.getSettings(), { voiceFolder.getFullPathName(), checked["name"].toString(), checked["kind"].toString() });
    }

    if (const auto also = vocals::follow (project->getEdit(), moved, &undo()); also > 0)
        reply.getDynamicObject()->setProperty ("also", also);
}

juce::var Session::setClipVoice (te::MidiClip& clip, const juce::File& folder, bool rememberAsLast)
{
    auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack());
    auto* vocal = track != nullptr ? vocals::pluginOf (*track) : nullptr;

    if (vocal == nullptr)
        return fail ("That vocal clip no longer exists.");

    juce::File voiceFolder;
    auto result = checkVoice (folder, vocal->getLanguage(), voiceFolder);

    if (! (bool) result["ok"])
        return result;

    beginEdit ("Choose Clip Voice");
    const auto was = vocals::voicePathOf (clip);
    vocals::setVoicePath (clip, voiceFolder.getFullPathName(), &undo());
    followMovedVoices (was, voiceFolder, vocal->getLanguage(), result);
    yourvoices::add (daw.getSettings(), { voiceFolder.getFullPathName(), result["name"].toString(), result["kind"].toString() });

    if (rememberAsLast)
        daw.getSettings().setValue ("lastVoicebank", voiceFolder.getFullPathName());

    return result;
}

juce::var Session::lanesOf (const vocal::diffsinger::Voice& voice)
{
    // The Vocal Editor's lanes this voice reacts to: pitch and volume always (volume is gain when
    // the voice has no energy curve), the rest only if its acoustic model takes them.
    const auto& c = voice.acoustic.config;
    juce::Array<juce::var> lanes { "pitch", "volume" };

    if (c.useKeyShiftEmbed)     lanes.add ("gender");
    if (c.useTensionEmbed)      lanes.add ("tension");
    if (c.useBreathinessEmbed)  lanes.add ("breath");

    return lanes;
}

juce::var Session::describeVocoder (const vocal::diffsinger::Voice& voice)
{
    // Reads only the small vocoder.yaml (the models open when the voice first sings).
    const juce::File folder (daw.getSettings().getValue ("vocodersFolder"));

    try
    {
        const auto vocoder = vocal::diffsinger::findVocoder (voice, juce::File::isAbsolutePath (folder.getFullPathName()) ? folder : juce::File());
        const auto why = vocal::diffsinger::mismatch (voice, vocoder);
        return object ({ { "name", juce::String::fromUTF8 (vocoder.name.c_str()) },
                         { "path", vocoder.folder.getFullPathName() },
                         { "error", why.empty() ? juce::var() : juce::var (juce::String::fromUTF8 (why.c_str())) } });
    }
    catch (const std::exception& e)
    {
        return object ({ { "name", juce::String::fromUTF8 (voice.acoustic.config.vocoder.c_str()) },
                         { "error", juce::String::fromUTF8 (e.what()) } });
    }
}

void Session::chooseVocodersFolder (Reply reply)
{
    const juce::File current (daw.getSettings().getValue ("vocodersFolder"));
    const auto start = juce::File::isAbsolutePath (current.getFullPathName()) && current.isDirectory()
                         ? current : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Choose the folder your DiffSinger vocoders are in (each in its own folder, with vocoder.yaml)", start);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this, reply] (const juce::FileChooser& fc)
    {
        const auto folder = fc.getResult();

        if (folder == juce::File())
            return reply (ok ({ { "cancelled", true } }));

        reply (setVocodersFolder (folder));
    });
}

juce::var Session::setVocodersFolder (const juce::File& folder)
{
    if (! folder.isDirectory())
        return fail (folder.getFullPathName() + " isn't a folder.");

    daw.getSettings().setValue ("vocodersFolder", folder.getFullPathName());
    vocalEngine->setVocodersFolder (folder);
    triggerAsyncUpdate(); // every DiffSinger track's vocoder status may change
    return ok ({ { "folder", folder.getFullPathName() } });
}

void Session::voiceFor (const juce::var& c, std::function<juce::var (const juce::File&, bool)> apply, Reply reply)
{
    const auto picked = [apply] (const juce::File& folder) { return apply (folder, true); };

    if (c["path"].isString() && juce::File::isAbsolutePath (c["path"].toString()))
    {
        const juce::File path (c["path"].toString());
        const auto listed = [apply] (const juce::File& folder) { return apply (folder, false); }; // used before, or scripted
        if (path.hasFileExtension ("zip"))
            return installVoice (path, c["folder"].isString() ? juce::File (c["folder"].toString()) : voicezip::defaultFolder(), listed, reply);
        return reply (listed (path));
    }

    if (! (bool) c["zip"])
        return chooseVoice (picked, std::move (reply));

    chooser = std::make_unique<juce::FileChooser> ("Install Voice from ZIP", juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads"), "*.zip");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, picked, reply] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (file == juce::File())
            return reply (ok ({ { "cancelled", true } }));
        installVoice (file, voicezip::defaultFolder(), picked, reply);
    });
}

void Session::installVoice (const juce::File& zip, const juce::File& parent, std::function<juce::var (const juce::File&)> apply, Reply reply)
{
    if (dawProjectThread.getNumJobs() > 0)
        return reply (fail ("Another file is still being written. Try again once it's done."));
    if (zip.getSize() > 50 * 1024 * 1024)
        emit ("app.notice", object ({ { "message", "Unpacking " + zip.getFileName() + "..." } }));

    const auto own = [] (const juce::File& f) { return juce::File (juce::String::fromUTF8 (f.getFullPathName().toRawUTF8())); };
    dawProjectThread.addJob ([alive = alive, stop = stopDetecting, zip = own (zip), parent = own (parent), apply = std::move (apply), reply]
    {
        juce::File voice;
        const auto result = voicezip::install (zip, parent, voice, [stop] { return stop->load(); });
        juce::MessageManager::callAsync ([alive, result, apply, reply, path = juce::String::fromUTF8 (voice.getFullPathName().toRawUTF8())]
        {
            if (! *alive)
                return;
            if (result.failed())
                return reply (fail (result.getErrorMessage()));
            auto applied = apply (juce::File (path));
            if (auto* o = applied.getDynamicObject(); o != nullptr && (bool) applied["ok"])
                o->setProperty ("installed", path);
            reply (applied);
        });
    });
}

void Session::dropVoice (const juce::File& file, const juce::var& onTrack)
{
    const auto apply = [this, onTrack] (const juce::File& folder)
    {
        auto* track = findTrack (onTrack);
        if (track == nullptr || vocals::pluginOf (*track) == nullptr)
        {
            juce::File voiceFolder;
            if (auto checked = checkVoice (folder, {}, voiceFolder); ! (bool) checked["ok"])
                return checked;
            handle ("track.add", object ({ { "type", "track.add" }, { "kind", "vocal" } }), [this, &track] (juce::var added) { track = findTrack (added["id"]); });
        }
        return track != nullptr ? setVoice (*track, folder, true) : fail ("That vocal track no longer exists.");
    };
    const auto tell = [this] (const juce::var& result)
    {
        if (! (bool) result["ok"])
            emit ("app.notice", object ({ { "message", result["error"] } }));
        else if (result["installed"].isString())
            emit ("app.notice", object ({ { "message", result["name"].toString() + " was installed in " + result["installed"].toString() + "." } }));
    };

    if (file.isDirectory())
        tell (apply (file));
    else
        installVoice (file, voicezip::defaultFolder(), apply, tell);
}

void Session::chooseVoice (std::function<juce::var (const juce::File&)> apply, Reply reply)
{
    const juce::File last (daw.getSettings().getValue ("lastVoicebank"));
    const auto start = juce::File::isAbsolutePath (last.getFullPathName()) && last.isDirectory()
                         ? last.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Choose a voice folder: a UTAU voicebank (with oto.ini) or a DiffSinger voice (with dsconfig.yaml)", start);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [reply, apply = std::move (apply)] (const juce::FileChooser& fc)
    {
        const auto folder = fc.getResult();

        if (folder == juce::File())
            return reply (ok ({ { "cancelled", true } }));

        reply (apply (folder));
    });
}

//==============================================================================
juce::var Session::describeTrack (te::Track& listed)
{
    auto& edit = project->getEdit();

    if (auto* folder = dynamic_cast<te::FolderTrack*> (&listed))
    {
        auto* vp = folders::volumeOf (*folder);
        auto* bus = outputs::busOf (*folder);
        return object ({ { "id", idOf (*folder) },
                       { "kind", "folder" },
                       { "parent", juce::var() },
                       { "collapsed", folders::isCollapsed (*folder) },
                       { "plugins", juce::Array<juce::var>() },
                       { "sends", juce::Array<juce::var>() },
                       { "name", folders::nameOf (*folder) },
                       { "colour", trackorder::colourOf (*folder) },
                       { "mute", folder->isMuted (false) },
                       { "solo", folder->isSolo (false) },
                       { "volumeDb", folders::volumeDbOf (*folder) },
                       { "pan", vp != nullptr ? vp->getPan() : 0.0f },
                       { "vca", folders::isVca (*folder) },
                       { "outputId", bus != nullptr ? juce::var (idOf (*bus)) : juce::var() },
                       { "clips", juce::Array<juce::var>() },
                       { "automation", automation::describeFolder (*folder) } });
    }

    auto* track = dynamic_cast<te::AudioTrack*> (&listed);
    if (track == nullptr)
        return {};

    juce::Array<juce::var> clips;
    juce::StringArray folderIds;

    // A take folder shows as one clip, with its takes and comp for the Takes editor.
    for (const auto& folder : takes::foldersOf (*track))
    {
        folderIds.add (folder.id);
        juce::Array<juce::var> folderTakes, comp;
        bool missing = false;

        for (const auto& take : folder.takes)
        {
            bool ready = false;
            const auto key = peaks.request (take.file, project->getCacheFolder(), ready);
            const auto gone = ! take.file.existsAsFile();
            missing = missing || gone;
            folderTakes.add (object ({ { "id", take.id }, { "name", take.name }, { "start", take.start }, { "end", take.end },
                                       { "offset", take.offset }, { "speed", take.speed }, { "missing", gone },
                                       { "peaks", object ({ { "key", key }, { "ready", ready } }) } }));
        }

        for (const auto& segment : folder.comp)
            comp.add (object ({ { "start", segment.start }, { "end", segment.end }, { "take", segment.take } }));

        const auto extent = folder.extent();
        clips.add (object ({ { "id", folder.id },
                             { "kind", "takes" },
                             { "name", folder.name },
                             { "start", folder.start },
                             { "length", folder.end - folder.start },
                             { "offset", folder.start - extent.getStart() },
                             { "sourceLength", extent.getLength() },
                             { "missing", missing },
                             { "takes", folderTakes },
                             { "comp", comp } }));
    }

    for (auto* clip : track->getClips())
    {
        if (folderIds.contains (takes::folderIdOf (*clip)))
            continue;

        if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
        {
            const auto pos = midi->getPosition();
            juce::Array<juce::var> notes;

            const auto vocal = vocals::isVocal (*track);

            for (auto* note : midi->getSequence().getNotes())
            {
                auto n = object ({ { "pitch", note->getNoteNumber() },
                                   { "start", note->getStartBeat().inBeats() },
                                   { "length", note->getLengthBeats().inBeats() },
                                   { "velocity", note->getVelocity() } });

                if (vocal)
                {
                    n.getDynamicObject()->setProperty ("lyric", vocals::lyricOf (*note));

                    const auto e = vocals::expressionOf (*note);
                    const std::pair<const char*, float> fields[] { { "vibratoDepth", e.vibratoDepth }, { "vibratoRate", e.vibratoRate },
                                                                   { "vibratoDelay", e.vibratoDelay }, { "glide", e.glide } };
                    for (const auto& [name, value] : fields)
                        if (value >= 0)
                            n.getDynamicObject()->setProperty (name, value);

                    vocal::writeSoundEdits (vocals::soundEditsOf (*note), *n.getDynamicObject());
                }

                notes.add (n);
            }

            auto description = object ({ { "id", idOf (*midi) },
                                         { "kind", "midi" },
                                         { "name", midi->getName() },
                                         { "start", pos.getStart().inSeconds() },
                                         { "length", pos.getLength().inSeconds() },
                                         { "offset", pos.getOffset().inSeconds() },
                                         { "muted", midi->isMuted() },
                                         { "notes", notes } });

            if (const auto loop = cliploop::loopOf (*midi))
                description.getDynamicObject()->setProperty ("loop", object ({ { "start", loop->start }, { "length", loop->length }, { "phase", loop->phase } }));

            // Controller lanes (CCs, pitch bend), when the clip has any.
            if (const auto lanes = controllers::toJson (*midi); ! lanes.isVoid())
                description.getDynamicObject()->setProperty ("controllers", lanes);

            // Takes (loop-recorded passes): how many, and which one plays.
            if (const auto takes = miditakes::summaryOf (*midi); takes.count > 1)
                description.getDynamicObject()->setProperty ("takes", object ({ { "count", takes.count }, { "current", takes.current } }));

            if (vocal)
            {
                auto curves = object ({});

                for (int p = 0; p < (int) vocal::Param::count; ++p)
                {
                    juce::Array<juce::var> flat;
                    for (const auto& [beat, value] : vocals::curveOf (*midi, (vocal::Param) p))
                    {
                        flat.add (beat);
                        flat.add (value);
                    }

                    curves.getDynamicObject()->setProperty (vocals::nameOf ((vocal::Param) p), flat);
                }

                description.getDynamicObject()->setProperty ("curves", curves);

                // A clip sung by its own voice (absent: the track's).
                if (const auto path = vocals::voicePathOf (*midi); path.isNotEmpty())
                {
                    auto* plugin = vocals::pluginOf (*track);
                    auto voice = describeVoice (vocals::folderOfVoicePath (path), plugin != nullptr ? plugin->getLanguage() : "ja",
                                                voiceErrors[idOf (*track)][path], {}, vocals::speakerOf (*midi));

                    // A path written on another system: named, and why it can't sing here.
                    if (! voice.isObject())
                        voice = object ({ { "path", path }, { "kind", "utau" },
                                          { "name", path.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false) },
                                          { "error", "This voice isn't on this computer." } });

                    description.getDynamicObject()->setProperty ("voice", voice);
                }
            }

            clips.add (description);
            continue;
        }

        auto* wave = dynamic_cast<te::WaveAudioClip*> (clip);

        if (wave == nullptr)
            continue;

        const auto pos = wave->getPosition();
        const auto fades = clipedits::fadesOf (*wave);
        bool peaksReady = false;
        const auto peakKey = peaks.request (wave->getSourceFileReference().getFile(), project->getCacheFolder(), peaksReady);

        juce::var pass; // of a clip that repeats, in seconds at the clip's own speed
        if (cliploop::loops (*wave))
            pass = object ({ { "start", wave->getLoopStart().inSeconds() }, { "length", wave->getLoopLength().inSeconds() }, { "phase", pos.getOffset().inSeconds() } });

        clips.add (object ({ { "id", idOf (*wave) },
                             { "kind", "audio" },
                             { "loop", pass },
                             { "name", wave->getName() },
                             { "start", pos.getStart().inSeconds() },
                             { "length", pos.getLength().inSeconds() },
                             { "offset", pos.getOffset().inSeconds() },
                             { "sourceLength", wave->getSourceLength().inSeconds() },
                             { "gainDb", wave->getGainDB() },
                             { "muted", wave->isMuted() },
                             { "fadeIn", fades.in },
                             { "fadeOut", fades.out },
                             { "fadeInCurve", clipedits::nameOf (fades.inCurve) },
                             { "fadeOutCurve", clipedits::nameOf (fades.outCurve) },
                             // What plays: a crossfade over an overlap, or the anti-click fade.
                             { "playedFadeIn", wave->getFadeIn().inSeconds() },
                             { "playedFadeOut", wave->getFadeOut().inSeconds() },
                             { "reversed", wave->getIsReversed() },
                             // Follows the song's tempo at its own "bpm" (daw/ClipTempo); "fileBpm",
                             // the tempo its file says it was played at, when it says.
                             { "followTempo", cliptempo::follows (*wave) },
                             { "bpm", cliptempo::bpmOf (*wave) },
                             { "speed", cliptempo::speedOf (*wave) },
                             // Its pitch change in semitones and its stretch quality (daw/ClipStretch).
                             { "pitch", clipstretch::pitchOf (*wave) },
                             { "stretchQuality", clipstretch::nameOf (clipstretch::qualityOf (*wave)) },
                             // Warp markers (daw/WarpMarkers): { source, at } in seconds, in order.
                             { "warp", warpMarkersOf (*wave) },
                             // Pitch edits (daw/PitchEdits): [start, end, semitones] in seconds of
                             // its recording; "pitchRendering" while their corrected copy is made.
                             { "pitchEdits", pitchEditsOf (*wave) },
                             { "pitchRendering", pitchState (*wave) == PitchCopy::making },
                             { "pitchComparing", comparingPitch.count (idOf (*wave)) > 0 },
                             { "pitchFailed", pitchState (*wave) == PitchCopy::failed },
                             // Its own recording: the notes it has (it plays a copy once edited).
                             { "pitchOriginal", pitchedits::originalOf (*wave).getFullPathName() },
                             { "fileBpm", cliptempo::fileBpm (*wave).has_value() ? juce::var (*cliptempo::fileBpm (*wave)) : juce::var() },
                             { "missing", ! wave->getSourceFileReference().getFile().existsAsFile() },
                             { "peaks", object ({ { "key", peakKey }, { "ready", peaksReady } }) } }));
    }

    juce::Array<juce::var> trackSends;
    for (auto* send : sends::sendsOf (*track))
    {
        auto* bus = sends::findBus (edit, send->getBusNumber());
        trackSends.add (object ({ { "id", send->itemID.toString() },
                                  { "key", automation::keyOf (*send->gain) },
                                  { "busId", bus != nullptr ? juce::var (idOf (*bus)) : juce::var() },
                                  { "levelDb", send->getGainDb() },
                                  { "pre", channel::isPreFader (*send) } }));
    }

    auto* vp = track->getVolumePlugin();
    juce::Array<juce::var> plugins;
    for (auto* plugin : instruments::userPlugins (*track))
        plugins.add (describePlugin (*plugin));

    auto description = object ({ { "id", idOf (*track) },
                          { "kind", instruments::kindOf (*track) },
                          { "plugins", plugins },
                          { "sends", trackSends },
                          { "name", track->getName() },
                          { "colour", trackorder::colourOf (*track) },
                          { "mute", exporter.userMute (*track).value_or (track->isMuted (false)) },
                          { "solo", track->isSolo (false) },
                          { "volumeDb", vp != nullptr ? vp->getVolumeDb() : 0.0f },
                          { "pan", vp != nullptr ? vp->getPan() : 0.0f },
                          { "trimDb", channel::trimDbOf (*track) },
                          { "invert", channel::isInverted (*track) },
                          { "clips", clips } });

    // The bus it plays into; absent for the master (or its folder).
    if (auto* bus = outputs::busOf (*track))
        description.getDynamicObject()->setProperty ("outputId", idOf (*bus));

    // Frozen (daw/Freeze): its sound is locked; "freezing" while its freeze renders.
    // One that only rests can be worked on as ever: it then plays live.
    if (keptsound::isResting (*track))
        description.getDynamicObject()->setProperty ("resting", true);
    else if (freeze::isFrozen (*track))
        description.getDynamicObject()->setProperty ("frozen", true);
    else if (freezing.has_value() && *freezing == track->itemID)
        description.getDynamicObject()->setProperty ("freezing", true);

    if (instruments::kindOf (*track) == "audio")
    {
        auto* d = description.getDynamicObject();
        const auto input = recording::inputOf (*track);
        d->setProperty ("input", input.isNotEmpty() ? juce::var (input) : juce::var());
        d->setProperty ("armed", recording::isArmed (*track));
        d->setProperty ("monitor", recording::isMonitoring (*track));
    }
    else if (midiinput::takesMidi (*track))
    {
        // Armed for MIDI by the user; "live" also when it plays the inputs because it's the
        // current track (Session::syncMidiInput).
        description.getDynamicObject()->setProperty ("armed", midiArmed.contains (track->itemID));
        description.getDynamicObject()->setProperty ("live", midiinput::isArmed (*track));
    }

    if (vocals::isVocal (*track))
        description.getDynamicObject()->setProperty ("vocal", describeVocal (*track));

    description.getDynamicObject()->setProperty ("automation", automation::describe (*track));
    auto* parent = folders::folderOf (*track);
    description.getDynamicObject()->setProperty ("parent", parent != nullptr ? juce::var (idOf (*parent)) : juce::var());
    return description;
}

juce::var Session::snapshot (std::optional<bool> dirty, const std::map<juce::String, juce::var>* keep)
{
    auto& edit = project->getEdit();
    auto& um = undo();

    juce::Array<juce::var> tracks;

    // In the arrange view's order: a folder (arranging step 4b), then its tracks ("parent"). A
    // track in `keep` (a refresh that didn't touch it) goes as it was last sent.
    for (auto* listed : folders::tracksInOrder (edit))
    {
        if (keep != nullptr)
            if (const auto kept = keep->find (idOf (*listed)); kept != keep->end())
            {
                tracks.add (kept->second);
                continue;
            }

        if (auto description = describeTrack (*listed); ! description.isVoid())
            tracks.add (description);
    }

    auto* timeSig = edit.tempoSequence.getTimeSig (0);

    return object ({ { "name", project->getName() },
                     // Which song this is since Label started (a new or opened song counts up).
                     { "song", songSerial },
                     { "path", project->isUntitled() ? juce::var() : juce::var (project->getBundle().getFullPathName()) },
                     { "untitled", project->isUntitled() },
                     { "dirty", dirty.has_value() ? *dirty : hasUnsavedChanges() },
                     { "canUndo", um.canUndo() },
                     { "canRedo", um.canRedo() },
                     { "canPaste", ! clipboard.empty() },
                     { "undoName", um.getUndoDescription() },
                     { "redoName", um.getRedoDescription() },
                     { "history", describeHistory (um) },
                     { "bpm", edit.tempoSequence.getTempo (0)->getBpm() },
                     { "tempos", tempo::describe (edit) },
                     { "timeSignature", juce::Array<juce::var> { timeSig->numerator.get(), timeSig->denominator.get() } },
                     { "timeSignatures", tempo::describeMeters (edit) },
                     { "markers", markers::describe (edit) },
                     { "key", songkey::describe (edit) },
                     { "notes", songnotes::textOf (edit) },
                     { "midiControls", midicontrol::describe (edit) },
                     { "midiLearn", learningKey },
                     { "length", edit.getLength().inSeconds() },
                     { "end", songend::effectiveEnd (edit) },
                     { "endAuto", ! songend::manualEnd (edit).has_value() },
                     { "loop", songend::isLooping (edit) },
                     { "metronome", songend::isMetronomeOn (edit) },
                     { "countIn", songend::isCountInOn (edit) },
                     { "ripple", ripple::isOn (edit) },
                     { "range", [&]
                       {
                           const auto range = songend::rangeOf (edit);
                           return range.has_value() ? object ({ { "start", range->getStart() }, { "end", range->getEnd() } }) : juce::var();
                       }() },
                     { "punch", songend::isPunchOn (edit) },
                     { "recording", edit.getTransport().isRecording() },
                     { "inputs", recording::describeInputs (edit) },
                     { "recovery", describeRecovery() },
                     { "master", [&]
                       {
                           juce::Array<juce::var> masterPlugins;
                           for (auto* plugin : edit.getMasterPluginList())
                               masterPlugins.add (describePlugin (*plugin));

                           auto mv = edit.getMasterVolumePlugin();
                           return object ({ { "volumeDb", mv != nullptr ? mv->getVolumeDb() : 0.0f },
                                            { "plugins", masterPlugins },
                                            { "automation", automation::describeMaster (edit) } });
                       }() },
                     { "tracks", tracks } });
}

juce::var Session::newFromTemplate (const juce::String& id)
{
    if (const auto* builtIn = templates::findBuiltIn (id))
    {
        clearRecovery();
        auto result = openProject (Project::createUntitled (daw.getEngine()));
        if (! (bool) result["ok"])
            return result;

        // Its tracks, made as the + Track menu makes them (a vocal track takes the last voice used).
        for (const auto& track : builtIn->tracks)
            handle ("track.add", object ({ { "type", "track.add" }, { "kind", track.kind }, { "preset", track.preset } }), [] (juce::var) {});

        if (id == "demo")
            demosong::build (*project);

        // A new song: nothing to undo yet. Cleared once the song has settled (handleAsyncUpdate):
        // what settling writes (the song's end, new plugins) would otherwise be a step of its own.
        clearHistoryWhenSettled = true;
        triggerAsyncUpdate();
        return result;
    }

    const auto bundle = templates::bundleFor (id);
    if (! bundle.isDirectory())
        return fail ("That template no longer exists.");

    juce::String error;
    juce::StringArray warnings;
    auto made = Project::createFromTemplate (daw.getEngine(), bundle, error, warnings);
    if (made == nullptr)
        return fail (error);

    clearRecovery();
    auto result = openProject (std::move (made));
    if ((bool) result["ok"] && ! warnings.isEmpty())
        result.getDynamicObject()->setProperty ("warnings", juce::var (warnings));
    return result;
}

bool Session::hasUnsavedChanges()
{
    // Stem renders mute bus senders for a while; that isn't the user changing the song.
    if (exporter.isRenderingStems())
        return dirtyBeforeStems;

    // An untitled song that was never touched has nothing worth asking about.
    if (project->isUntitled() && te::getAudioTracks (project->getEdit()).isEmpty())
        return false;

    return project->hasUnsavedChanges();
}

void Session::prepareToQuit (bool keepUnsavedChanges)
{
    stopTimer();

    // Say which way the song went, so a tester's log answers "was it saved?".
    if (keepUnsavedChanges)
    {
        logLine (hasUnsavedChanges() ? "quitting: unsaved changes kept for recovery at the next start" : "quitting: nothing unsaved");
        writeRecoveryIfNeeded();
        return;
    }

    logLine (hasUnsavedChanges() ? "quitting: unsaved changes discarded (Don't Save)" : "quitting: nothing unsaved");

    clearRecovery();

    // An untitled song the user chose not to keep: delete it once the Edit has let go of its files.
    if (project != nullptr && project->isUntitled())
        bundlesToDeleteOnExit.push_back (project->getBundle());
}

//==============================================================================
void Session::valueTreeChanged()
{
    ++songChanges;
    lastChangeTime = juce::Time::getMillisecondCounter();
    juce::AsyncUpdater::triggerAsyncUpdate(); // the tracks it touched are noted (noteTouched)
}

void Session::pluginEdited()
{
    // The song is saved and autosaved as after any edit. Only "Edited" can change in the window.
    ++songChanges;
    lastChangeTime = juce::Time::getMillisecondCounter();

    if (knownDirty != true)
        dirtyCheck.startTimer (150);
}

void Session::valueTreeChildOrderChanged (juce::ValueTree& parent, int, int newIndex)
{
    // Tracktion rebuilds what plays when a plugin is added or removed, not when one moves in a
    // chain (a send switched pre- or post-fader, or that undone): rebuild it, or playback keeps
    // the old order until something else changes.
    if (project != nullptr && parent.getChild (newIndex).hasType (te::IDs::PLUGIN))
        project->getEdit().restartPlayback();

    noteChangeAtRest (parent, parent.getChild (newIndex));
    noteTouched (parent);
    valueTreeChanged();
}

void Session::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    // A clip's pitch edits changed (an edit, undo, redo): what it plays follows on the next update.
    if (pitchedits::isEditsProperty (property))
    {
        pitchEditsChanged = true;
        ++*pitchGeneration; // renders for edits from before this stop (any still wanted start again)
    }

    // A track put to rest or woken: the same song, but its header shows it.
    if (changingRest)
    {
        noteTouched (tree, property);
        juce::AsyncUpdater::triggerAsyncUpdate();
        return;
    }

    // The transport updates its state constantly while playing; that isn't a song change.
    for (auto t = tree; t.isValid(); t = t.getParent())
        if (t.hasType (te::IDs::TRANSPORT))
            return;

    // Nor is a parameter following its automation curve (the tick carries those values); but
    // the next refresh describes its track again, with where its controls ended up.
    if (project != nullptr && automation::isPlaybackChange (project->getEdit(), tree, property))
    {
        for (auto t = tree; t.isValid(); t = t.getParent())
            if (t.hasType (te::IDs::TRACK) || t.hasType (te::IDs::FOLDERTRACK))
            {
                playedTracks.insert (te::EditItemID::fromID (t).toString());
                break;
            }
        return;
    }

    // Nor Tracktion's note of when the song last changed: it writes it just after each edit,
    // which refreshed the whole state a second time for nothing (half a second per edit in a
    // 200-track song). Unsaved changes are judged by the song itself (Project::hasUnsavedChanges).
    if (property == te::IDs::lastSignificantChange && tree.hasType (te::IDs::EDIT))
        return;

    // (What a plugin says its settings are is only read from it to be saved.)
    if (property != te::IDs::state)
        noteChangeAtRest (tree);
    noteTouched (tree, property);
    valueTreeChanged();
}

void Session::noteChangeAtRest (const juce::ValueTree& where, const juce::ValueTree& child)
{
    if (project == nullptr || changingRest)
        return;

    // What comes after a track's kept sound: its fader, pan, sends, meter and where it plays into.
    const auto isAfter = [] (const juce::ValueTree& t)
    {
        if (t.hasType (te::IDs::OUTPUTDEVICES))
            return true;
        const auto type = t.hasType (te::IDs::PLUGIN) ? t[te::IDs::type].toString() : juce::String();
        return type == te::VolumeAndPanPlugin::xmlTypeName || type == te::AuxSendPlugin::xmlTypeName
            || type == te::AuxReturnPlugin::xmlTypeName || type == te::LevelMeterPlugin::xmlTypeName;
    };

    if (child.isValid() && (isAfter (child) || child.hasType (te::IDs::TRACK) || child.hasType (te::IDs::FOLDERTRACK)))
        return;

    for (auto t = where; t.isValid(); t = t.getParent())
    {
        if (isAfter (t))
            return;

        if (t.hasType (te::IDs::TEMPOSEQUENCE))
        {
            for (auto* track : te::getAudioTracks (project->getEdit()))
                if (keptsound::isResting (*track))
                    toWake.insert (idOf (*track));
            return;
        }

        if (t.hasType (te::IDs::TRACK))
        {
            // Of the track itself (its name, colour, mute, solo), nothing changes its sound before the fader.
            if ((t != where || child.isValid()) && t.hasProperty (freeze::restingMark))
                toWake.insert (te::EditItemID::fromID (t).toString());
            return;
        }
    }
}

void Session::noteTouched (const juce::ValueTree& where, const juce::Identifier& property, const juce::ValueTree& child)
{
    const auto isTrack = [] (const juce::ValueTree& t) { return t.hasType (te::IDs::TRACK) || t.hasType (te::IDs::FOLDERTRACK); };

    // Routing: what feeds what (sends and their buses, sidechain keys, a track's output) shows on
    // other tracks too (a send's bus, the tracks each Compressor can be keyed from).
    const auto isRouting = [] (const juce::ValueTree& t)
    {
        if (t.hasType (te::IDs::OUTPUTDEVICES))
            return true;
        if (! t.hasType (te::IDs::PLUGIN))
            return false;
        const auto type = t[te::IDs::type].toString();
        return type == te::AuxSendPlugin::xmlTypeName || type == te::AuxReturnPlugin::xmlTypeName;
    };

    // An effect with a sidechain key added or removed (deleted, pasted, undone) routes too.
    const auto isKeyed = [] (const juce::ValueTree& t)
    {
        return t.hasType (te::IDs::PLUGIN) && te::EditItemID::fromProperty (t, te::IDs::sidechainSourceID).isValid();
    };

    // A track added, removed or moved (into a folder too) changes the list and the tracks' "parent".
    if (refreshAllTracks || (child.isValid() && (isTrack (child) || isRouting (child) || isKeyed (child)))
        || property == te::IDs::sidechainSourceID)
    {
        refreshAllTracks = true;
        return;
    }

    for (auto t = where; t.isValid(); t = t.getParent())
        if (isRouting (t))
        {
            refreshAllTracks = true;
            return;
        }

    // Inside a track (its clips, plugins, curves): that track, the nearest one (a folder holds its
    // tracks). Anywhere else (tempo, markers, the master's plugins): every track, as clip times
    // and curves are in seconds.
    for (auto t = where; t.isValid(); t = t.getParent())
        if (isTrack (t))
        {
            touchedTracks.insert (te::EditItemID::fromID (t).toString());
            return;
        }

    refreshAllTracks = true;
}

std::optional<std::map<juce::String, juce::var>> Session::takeRefreshScope()
{
    // A render takes the live playback apart and mutes tracks for a while: any track can differ from what
    // was sent, without an edit to say so.
    const auto all = std::exchange (refreshAllTracks, false) || exporter.isBusy();
    const auto touched = std::exchange (touchedTracks, {});
    const auto played = std::exchange (playedTracks, {});
    ++refreshCounts.refreshes;

    // Tracks touched now, or by an edit not yet settled, are described; the settle refresh
    // describes them once more.
    std::optional<std::map<juce::String, juce::var>> keep;
    if (! all && ! sentTracks.empty())
    {
        keep.emplace();
        for (const auto& sent : sentTracks)
            if (! touched.contains (sent.id) && ! played.contains (sent.id) && ! settlingTracks.contains (sent.id)
                && ! changesOnItsOwn (sent.description))
                keep->emplace (sent.id, sent.description);
        ++refreshCounts.partial;
    }

    if (std::exchange (settlingNow, false))
        settlingTracks.clear();

    if (! touched.empty())
    {
        settlingTracks.insert (touched.begin(), touched.end());
        settleRefresh.startTimer (100); // 100 ms after the last edit of a burst
    }

    return keep;
}

bool Session::changesOnItsOwn (const juce::var& description)
{
    // A file missing or its peaks still coming (the peak job, a file put back), a vocal track
    // (render status, voice errors), a plugin in a helper (values moved in its own window, a
    // crash), a freeze rendering.
    if ((bool) description["freezing"] || description.hasProperty ("vocal"))
        return true;

    if (const auto* plugins = description["plugins"].getArray())
        for (const auto& plugin : *plugins)
            if ((bool) plugin["external"])
                return true;

    const auto settling = [] (const juce::var& audio) { return (bool) audio["missing"] || ! (bool) audio["peaks"]["ready"]; };
    if (const auto* clips = description["clips"].getArray())
        for (const auto& clip : *clips)
        {
            if (clip["kind"].toString() == "audio" && settling (clip))
                return true;
            if (const auto* takes = clip["takes"].getArray())
                for (const auto& take : *takes)
                    if (take.hasProperty ("peaks") && settling (take))
                        return true;
        }

    return false;
}

void Session::checkRefresh (const juce::var& state, const std::map<juce::String, juce::var>& kept)
{
    // Only the tracks it kept as last sent: one it described can differ from a second
    // description a moment later only by timing (a peak job finishing between the two).
    const auto full = snapshot (knownDirty);
    std::map<juce::String, juce::String> fresh;
    if (const auto* list = full["tracks"].getArray())
        for (const auto& track : *list)
            fresh[track["id"].toString()] = json::toText (track);

    juce::String report;
    const auto* list = state["tracks"].getArray();
    if (list == nullptr || (int) fresh.size() != list->size())
        report << "track count differs\n";
    else
        for (const auto& track : *list)
            if (! kept.contains (track["id"].toString()))
                continue;
            else if (const auto text = json::toText (track), other = fresh[track["id"].toString()]; other != text)
            {
                // Around the first difference.
                int at = 0;
                while (at < text.length() && at < other.length() && text[at] == other[at])
                    ++at;
                report << "track " << track["id"].toString() << " (" << track["name"].toString() << ")\n  sent:  ..."
                       << text.substring (at - 300, at + 200) << "\n  fresh: ..." << other.substring (at - 300, at + 200) << "\n";
            }

    if (report.isNotEmpty())
    {
        ++refreshCounts.mismatches;
        logLine ("refresh check: a partial refresh differs from describing every track");
        refreshCheckFile.appendText (juce::Time::getCurrentTime().toISO8601 (true) + " partial refresh differs:\n" + report);
    }
}

void Session::handleAsyncUpdate()
{
    if (project != nullptr)
        for (const auto& id : std::exchange (toWake, {}))
            if (auto* track = findTrack (id))
                wake (*track);

    if (std::exchange (pitchEditsChanged, false) && project != nullptr)
        syncPitchEdits();

    if (! recordedClips.empty() || ! recordedMidiTakes.empty())
        foldRecordings();

    // A takes-mode recording has ended (every input has handed in its clips by now): the MIDI
    // recorder goes back to the plain mode.
    if (midiTakesThisRecording && ! project->getEdit().getTransport().isRecording())
    {
        midiTakesThisRecording = false;
        applyMidiRecordingMode();
    }

    // MIDI input follows the current track; a click on another one while recording waited
    // until now. (Cheap: nothing changes unless something should.)
    syncMidiInput();

    pluginWindows.closeOrphans();
    updateVocals();
    songend::sync (project->getEdit());
    syncClipEdits();

    if (std::exchange (clearHistoryWhenSettled, false))
        (void) project->forgetHistory();

    // Only the tracks the edit's tree changed in are described again (the rest go as last sent),
    // unless something else asked for this refresh (takeRefreshScope).
    outputs::sync (project->getEdit()); // tracks moved, a bus deleted, an undo
    const auto keep = takeRefreshScope();
    auto state = snapshot (dirtyForRefresh(), keep ? &*keep : nullptr);
    if (const auto* list = state["tracks"].getArray())
        refreshCounts.tracksDescribed += list->size() - (keep ? (int) keep->size() : 0);

    if (keep && refreshCheckFile != juce::File())
        checkRefresh (state, *keep);

    sendState (std::move (state));
}

void Session::sendState (juce::var state)
{
    // The song's own fields, and each track, as JSON text. The window gets only what changed since
    // the last send: the song's own fields (small) and the tracks whose text differs, as
    // "project.patch". The whole song goes as "project.state" the first time, after an open or
    // Save As, and when tracks were added, removed or reordered. In a 200-track song the whole
    // song is ~2 MB, and an edit usually changes one track.
    // Sent as text made here (Bridge::emitJson escapes it in one pass): JUCE's own emit would
    // write it again and escape it with String::replace, which copies the text once per backslash.
    const auto tracks = state["tracks"];
    if (auto* o = state.getDynamicObject())
        o->removeProperty ("tracks");

    // json::toText, not juce::JSON::toString: JUCE's writer makes a String per character (~0.2 s
    // per refresh at 200 tracks).
    // A track the refresh kept as last sent is the same object, so its text is too.
    const auto top = json::toText (state);
    std::vector<SentTrack> texts;
    if (const auto* list = tracks.getArray())
        for (const auto& track : *list)
        {
            const auto i = texts.size();
            const auto same = i < sentTracks.size() && sentTracks[i].description.getDynamicObject() == track.getDynamicObject()
                              && track.getDynamicObject() != nullptr;
            texts.push_back ({ track["id"].toString(), same ? sentTracks[i].text : json::toText (track), track });
        }

    const auto sameTracks = ! sentTop.isEmpty() && texts.size() == sentTracks.size()
                            && std::equal (texts.begin(), texts.end(), sentTracks.begin(),
                                           [] (const auto& a, const auto& b) { return a.id == b.id; });

    juce::StringArray changed;
    if (sameTracks)
    {
        for (size_t i = 0; i < texts.size(); ++i)
            if (texts[i].text != sentTracks[i].text)
                changed.add (texts[i].text);

        if (changed.isEmpty() && top == sentTop)
            return; // nothing new (e.g. Tracktion rewrote a value with the same one)
    }

    // {...the song's fields, "seq": n, "base": n - 1, "changed": [tracks]} or {..., "seq": n, "tracks": [all]}.
    // seq numbers the sends; a patch names the one it follows, so the window can tell it missed one.
    const auto seq = ++sentSeq;
    auto text = top.dropLastCharacters (1);
    text << (top.length() > 2 ? "," : "") << "\"seq\":" << seq;

    if (sameTracks)
    {
        text << ",\"base\":" << (seq - 1) << ",\"changed\":[" << changed.joinIntoString (",") << "]}";
    }
    else
    {
        juce::StringArray all;
        for (const auto& track : texts)
            all.add (track.text);
        text << ",\"tracks\":[" << all.joinIntoString (",") << "]}";
    }

    sentTop = top;
    sentTracks = std::move (texts);
    emitJson (sameTracks ? "project.patch" : "project.state", text);
}

void Session::forgetSentState()
{
    sentTop.clear();
    sentTracks.clear();
    refreshAllTracks = true;
    touchedTracks.clear();
}

std::optional<bool> Session::dirtyForRefresh()
{
    // "Edited" means the song differs from its saved copy: working that out writes the whole song
    // and compares it (Project::hasUnsavedChanges). Next to nothing in a small song; ~0.2 s of
    // each edit's refresh at 200 tracks. Once it is that slow, the refresh shows the last answer
    // and the check runs just after it (checkDirtyLater), when edits pause; a changed answer
    // refreshes the window again. Right after an open or a save it is worked out here: the
    // last answer was about another saved copy.
    if (knownDirtySaves != project->getSavedCount())
        knownDirty.reset();

    if (knownDirty.has_value() && dirtyCheckMs > inlineDirtyCheckMs)
    {
        // Not for the refresh the check itself asked for, unless the song changed since.
        const auto askedByCheck = std::exchange (refreshForDirtyCheck, false);
        if (askedByCheck && songChanges == songChangesChecked)
            return knownDirty;

        // 150 ms after the last of a burst of refreshes, so a burst is checked once; but within a
        // second of the first, so a steady stream of them (a vocal track rendering) doesn't
        // hold it off.
        const auto now = juce::Time::getMillisecondCounter();
        if (! dirtyCheck.isTimerRunning())
            dirtyCheckWaitingSince = now;
        if (now - dirtyCheckWaitingSince < 1000)
            dirtyCheck.startTimer (150);
        return knownDirty;
    }

    checkDirty();
    return knownDirty;
}

bool Session::checkDirty()
{
    const auto started = juce::Time::getMillisecondCounterHiRes();
    const auto dirty = hasUnsavedChanges();
    dirtyCheckMs = juce::Time::getMillisecondCounterHiRes() - started;
    knownDirtySaves = project->getSavedCount();
    songChangesChecked = songChanges; // with what writing the song flushed (plugins' settings)

    const auto changed = knownDirty != dirty;
    knownDirty = dirty;
    return changed;
}

void Session::checkDirtyLater()
{
    dirtyCheck.stopTimer();

    if (project != nullptr && checkDirty())
    {
        refreshForDirtyCheck = true;
        refreshSongFields(); // "Edited" appears (or goes) with the next refresh
    }
}

void Session::timerCallback()
{
    if (measuring)
        lastAiCall = juce::Time::getMillisecondCounter(); // its client is waiting for the figures

    // An AI turn whose client went away mustn't keep folding the user's own edits into it.
    if (aiRunner != nullptr && ! (agent != nullptr && agent->isBusy()) && juce::Time::getMillisecondCounter() - lastAiCall > aiTurnIdleMs)
        endAiTurn();

    // Autosave a moment after the last edit, not during a burst of them, and only once per
    // burst: building the snapshot asks every plugin for its state, which can be heavy.
    if (lastChangeTime != lastAutosavedChange && juce::Time::getMillisecondCounter() - lastChangeTime >= autosaveDelayMs)
    {
        lastAutosavedChange = lastChangeTime;
        writeRecoveryIfNeeded();
    }

    if (project != nullptr)
        vocalEngine->setPlayhead (project->getEdit().getTransport().getPosition().inSeconds());

    noteTrackLoads();
    keepTrackSounds();
    restHeavyTracks();

    if (++fileCheckTicks % 4 == 0)
    {
        noticeFilesComingAndGoing();
        noticeKeyboards();
    }
}

void Session::noticeKeyboards()
{
    const auto news = midiPorts.retry (daw.getEngine());

    for (const auto& name : news.taken)
        emit ("app.notice", object ({ { "message", "Another program is using " + name + ". " LABEL_PRODUCT_NAME " will use it once that program lets go of it." } }));
    for (const auto& name : news.ready)
        emit ("app.notice", object ({ { "message", name + " is ready to play." } }));
}

void Session::noticeFilesComingAndGoing()
{
    if (project == nullptr || sentTracks.empty())
        return;

    // Missing or not, as the window was last told: clips by id, takes by folder and take, drum pads by
    // plugin and note, samplers by plugin.
    std::map<juce::String, bool> sentMissing;
    for (const auto& sent : sentTracks)
    {
        if (const auto* plugins = sent.description["plugins"].getArray())
            for (const auto& plugin : *plugins)
            {
                if (const auto* pads = plugin["pads"].getArray())
                    for (const auto& pad : *pads)
                        if ((bool) pad["own"])
                            sentMissing[plugin["id"].toString() + "/" + pad["note"].toString()] = (bool) pad["missing"];
                if ((bool) plugin["sound"]["loaded"])
                    sentMissing[plugin["id"].toString()] = (bool) plugin["sound"]["missing"];
            }
        if (const auto* clips = sent.description["clips"].getArray())
            for (const auto& clip : *clips)
            {
                if (clip["kind"].toString() == "audio")
                    sentMissing[clip["id"].toString()] = (bool) clip["missing"];
                if (const auto* takes = clip["takes"].getArray())
                    for (const auto& take : *takes)
                        sentMissing[clip["id"].toString() + "/" + take["id"].toString()] = (bool) take["missing"];
            }
    }

    const auto changed = [&] (const juce::String& key, const juce::File& file)
    {
        const auto found = sentMissing.find (key);
        return found != sentMissing.end() && found->second == file.existsAsFile();
    };

    for (auto* track : te::getAudioTracks (project->getEdit()))
    {
        bool differs = false;
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                differs = differs || changed (idOf (*wave), wave->getSourceFileReference().getFile());

        for (const auto& folder : takes::foldersOf (*track))
            for (const auto& take : folder.takes)
                differs = differs || changed (folder.id + "/" + juce::String (take.id), take.file);

        // An instrument reads its sounds when it's changed, so it's told when one is there again.
        for (auto* plugin : track->pluginList)
        {
            if (auto* drums = dynamic_cast<DrumSampler*> (plugin))
            {
                bool some = false;
                for (const auto& pad : drums->pads())
                    some = some || (pad.file.isNotEmpty() && changed (idOf (*plugin) + "/" + juce::String (pad.note), drums::fileOf (pad, project->getBundle())));
                if (some)
                    drums->readFilesAgain();
                differs = differs || some;
            }
            if (auto* sampler = dynamic_cast<Sampler*> (plugin))
                if (const auto sound = sampler->sound(); sound.file.isNotEmpty() && changed (idOf (*plugin), sampler::fileOf (sound, project->getBundle())))
                {
                    sampler->readFilesAgain();
                    differs = true;
                }
        }

        if (differs)
            refreshTrack (track->itemID);
    }
}

void Session::writeRecoveryIfNeeded (bool force)
{
    if (project == nullptr || (! force && ! hasUnsavedChanges()))
        return;

    // Never over the work from before a crash, while the user hasn't said what to do with it.
    if (pendingRecovery.has_value())
        return;

    // Not with a stem render's temporary mutes in it: recovery would bring them back.
    if (exporter.isRenderingStems() && ! force)
        return;

    const auto json = project->toJson();
    const auto text = juce::JSON::toString (json, true);

    if (text == lastRecoveryText && ! force)
        return;

    recovery::Snapshot s;
    s.bundle = project->getBundle();
    s.untitled = project->isUntitled();
    s.savedAt = juce::Time::getCurrentTime();
    s.project = json;

    if (recovery::write (s).wasOk())
        lastRecoveryText = text;
}

//==============================================================================
void Session::attachMeter()
{
    detachMeter();

    if (auto* context = project->getEdit().getTransport().getCurrentPlaybackContext())
    {
        context->masterLevels.addClient (meterClient);
        meteredLevels = &context->masterLevels;
    }
}

void Session::detachMeter()
{
    // Weak reference: the playback context (and its meter) may already be gone, e.g. when
    // an export frees it. Touching it then was undefined behaviour and froze the app.
    if (auto* levels = meteredLevels.get())
        levels->removeClient (meterClient);

    meteredLevels = nullptr;
}

void Session::playbackContextChanged()
{
    attachMeter();
    midiCapture.attach (project->getEdit()); // a new context has new input instances
}

//==============================================================================
void Session::watchMidiActivity()
{
    auto* meter = midiinput::activityMeter (daw.getEngine());
    if (meter == midiActivityMeter.get())
        return;

    if (auto* old = midiActivityMeter.get())
        old->removeClient (midiActivity);

    midiActivityMeter = meter;
    if (meter != nullptr)
        meter->addClient (midiActivity);
}

void Session::changeListenerCallback (juce::ChangeBroadcaster*)
{
    midiinput::prepare (daw.getEngine());
    watchMidiActivity();
    applyMidiRecordingMode();
    midiinput::setQuantise (daw.getEngine(), midiQuantise());
    vocal::LiveTone::setLiveSources (midiinput::liveSources (daw.getEngine())); // keyboards come and go
    syncMidiInput();
}

clipedits::Behaviour Session::clipBehaviour() const
{
    auto& settings = daw.getSettings();
    return { settings.getBoolValue ("autoCrossfade", true), settings.getBoolValue ("edgeFades", true) };
}

bool Session::offerDetectedTempo() const
{
    return daw.getSettings().getBoolValue ("offerDetectedTempo", true);
}

void Session::detectTempo (const juce::File& fileIn, std::function<void (std::optional<double>)> done)
{
    // A private copy of the path: juce::File paths share their text between copies.
    const juce::File file (juce::String::fromUTF8 (fileIn.getFullPathName().toRawUTF8()));
    const auto key = tempodetect::cacheKey (file);

    if (const auto known = detectedTempos.find (key); known != detectedTempos.end())
        return done (known->second);

    auto& waiting = detectingTempos[key];
    waiting.push_back (std::move (done));
    if (waiting.size() > 1)
        return; // already being detected

    auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;
    tempoThread.addJob ([this, alive = alive, stop = stopDetecting, file, key, &formats]
    {
        const auto result = tempodetect::listen (file, formats, [stop] { return stop->load(); });

        juce::MessageManager::callAsync ([this, alive, key, result]
        {
            if (! *alive)
                return;

            // Only a file read to its end is remembered (one that couldn't be read is tried again).
            if (result.read)
                detectedTempos[key] = result.bpm;

            const auto bpm = result.bpm;
            auto callbacks = std::move (detectingTempos[key]);
            detectingTempos.erase (key);
            for (auto& callback : callbacks)
                callback (bpm);
        });
    });
}

te::AudioTrack* Session::newVocalTrack (te::TrackInsertPoint where)
{
    auto& edit = project->getEdit();
    const auto colour = project->nextTrackColour();
    auto track = edit.insertNewAudioTrack (where, nullptr);
    auto plugin = vocals::create (edit);

    if (track == nullptr || plugin == nullptr)
        return nullptr;

    int vocalTracks = 0;
    for (auto* t : te::getAudioTracks (edit))
        vocalTracks += vocals::isVocal (*t) ? 1 : 0;

    instruments::setKind (*track, "vocal");
    track->pluginList.insertPlugin (plugin, 0, nullptr);
    track->setColour (colour);
    track->setName ("Vocal " + juce::String (vocalTracks + 1));

    // Start with the voicebank used last, if it's still there.
    if (const juce::File last (daw.getSettings().getValue ("lastVoicebank")); juce::File::isAbsolutePath (last.getFullPathName()) && last.isDirectory())
        if (auto* vocal = dynamic_cast<VocalPlugin*> (plugin.get()))
            vocal->setVoiceFolder (last, &undo());

    return track.get();
}

void Session::beatToTrack (te::WaveAudioClip& clip, Reply reply)
{
    if (const auto problem = melody::problemWith (clip); problem.isNotEmpty())
        return reply (fail (problem));

    // Private copy for the other thread: JUCE converts a File's text in place.
    const juce::File file (juce::String::fromUTF8 (pitchedits::originalOf (clip).getFullPathName().toRawUTF8()));
    const auto part = slices::playedPart (clip);
    auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;

    transientThread.addJob ([this, alive = alive, reply, file, part, &formats, song = songSerial, id = idOf (clip)]
    {
        auto heard = drumhits::hearFile (file, formats, part);

        juce::MessageManager::callAsync ([this, alive, reply, part, song, id, heard = std::move (heard)]
        {
            if (! *alive)
                return;

            auto* wave = project != nullptr && songSerial == song ? dynamic_cast<te::WaveAudioClip*> (findClip (id)) : nullptr;
            if (wave == nullptr)
                return reply (fail ("The clip was removed before its notes were found."));
            if (! heard.has_value())
                return reply (fail ("The clip's file can't be read."));

            // The song may have changed while Label listened.
            if (const auto problem = melody::problemWith (*wave); problem.isNotEmpty())
                return reply (fail (problem));
            const auto now = slices::playedPart (*wave);
            if (std::abs (now.getStart() - part.getStart()) + std::abs (now.getEnd() - part.getEnd()) > 1.0e-3)
                return reply (fail ("The clip changed while Label listened to it. Try again."));
            if (auto* track = frozenTargetOf ("clip.toNotes", object ({ { "id", id } })))
                return reply (fail (freeze::lockedMessage (*track)));
            auto* from = wave->getTrack();
            if (heard->empty() || from == nullptr)
                return reply (fail ("Label heard no hits in " + wave->getName() + "."));

            auto& edit = project->getEdit();
            beginEdit ("Turn into Notes");
            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint (*from, false), nullptr); // below, in its folder
            if (track == nullptr)
                return reply (fail ("Couldn't add the track."));
            track->setColour (project->nextTrackColour());
            track->setName (wave->getName());
            instruments::setKind (*track, "instrument");
            if (auto plugin = instruments::create (edit, "drums"))
                instruments::appendUserPlugin (*track, plugin);

            auto* midi = drumhits::write (*wave, *heard, *track);
            if (midi == nullptr)
            {
                edit.deleteTrack (track.get());
                return reply (fail ("Couldn't add the track."));
            }
            reply (ok ({ { "id", idOf (*midi) }, { "trackId", idOf (*track) }, { "notes", midi->getSequence().getNumNotes() } }));
        });
    });
}

void Session::melodyToTrack (te::WaveAudioClip& clip, bool vocal, Reply reply)
{
    if (const auto problem = melody::problemWith (clip); problem.isNotEmpty())
        return reply (fail (problem));

    findPitch (pitchedits::originalOf (clip), [this, reply, vocal, song = songSerial, id = idOf (clip)] (const audiopitch::Analysis* found)
    {
        auto* wave = project != nullptr && songSerial == song ? dynamic_cast<te::WaveAudioClip*> (findClip (id)) : nullptr;
        if (wave == nullptr)
            return reply (fail ("The clip was removed before its notes were found."));
        if (found == nullptr)
            return reply (fail ("The clip's file can't be read."));

        // The song may have changed while Label listened.
        if (const auto problem = melody::problemWith (*wave); problem.isNotEmpty())
            return reply (fail (problem));
        if (auto* track = frozenTargetOf ("clip.toNotes", object ({ { "id", id } })))
            return reply (fail (freeze::lockedMessage (*track)));
        auto* from = wave->getTrack();
        const auto notes = melody::onKeys (melody::heardIn (*wave, found->notes));
        if (notes.empty() || from == nullptr)
            return reply (fail ("Label heard no melody in " + wave->getName() + ". It hears one note at a time: a voice, a flute or a bass, not chords or drums."));

        auto& edit = project->getEdit();
        beginEdit ("Turn into Notes");
        const te::TrackInsertPoint where (*from, false); // below the clip's track, in its folder
        te::AudioTrack* track = nullptr;
        if (vocal)
            track = newVocalTrack (where);
        else if (auto made = edit.insertNewAudioTrack (where, nullptr))
        {
            made->setColour (project->nextTrackColour());
            made->setName (wave->getName());
            instruments::setKind (*made, "instrument");
            if (auto plugin = instruments::create (edit, "keys"))
                instruments::appendUserPlugin (*made, plugin);
            track = made.get();
        }

        auto* midi = track != nullptr ? melody::write (*wave, notes, *track) : nullptr;
        if (midi == nullptr)
        {
            if (track != nullptr)
                edit.deleteTrack (track);
            return reply (fail ("Couldn't add the track."));
        }
        reply (ok ({ { "id", idOf (*midi) }, { "trackId", idOf (*track) }, { "notes", (int) notes.size() } }));
    });
}

void Session::quantizeAudio (const juce::var& command, Reply reply)
{
    const auto step = number (command["step"], 0.0);
    const auto strength = juce::jlimit (0.0, 1.0, number (command["strength"], 1.0));
    if (step < 1.0 / 32.0 || step > 16.0)
        return reply (fail ("Say the grid's step, in quarter notes."));
    if (! foldersIn (command).isEmpty())
        return reply (fail ("Take folders can't be quantized. Flatten them first (in the Takes editor)."));

    const auto clips = clipsIn (command);
    if (clips.isEmpty())
        return reply (fail ("That clip no longer exists."));

    // Every clip's hits are found first; the clips are looked up again then (the song can change meanwhile).
    struct Search { std::vector<std::pair<juce::String, std::vector<double>>> found; int left = 0; bool unreadable = false; };
    auto search = std::make_shared<Search>();
    for (auto* clip : clips)
    {
        auto* wave = dynamic_cast<te::WaveAudioClip*> (clip);
        if (wave == nullptr)
            return reply (fail ("Only audio clips can be quantized this way."));
        if (const auto problem = audioquantize::problemWith (*wave); problem.isNotEmpty())
            return reply (fail (problem));
        search->found.push_back ({ idOf (*wave), {} });
    }

    const auto finish = [this, reply, search, step, strength, song = songSerial]
    {
        std::vector<audioquantize::Source> sources;
        juce::Array<juce::var> ids;
        if (project != nullptr && songSerial == song)
            for (const auto& [id, hits] : search->found)
                if (auto* wave = dynamic_cast<te::WaveAudioClip*> (findClip (id)))
                {
                    if (const auto problem = audioquantize::problemWith (*wave); problem.isNotEmpty())
                        return reply (fail (problem));
                    sources.push_back ({ wave, hits });
                    ids.add (id);
                }

        if (sources.size() != search->found.size())
            return reply (fail ("The clips were removed before they were quantized."));
        if (search->unreadable)
            return reply (fail ("The clip's file can't be read."));
        if (auto* track = frozenTargetOf ("clip.quantize", object ({ { "ids", ids } })))
            return reply (fail (freeze::lockedMessage (*track)));

        const auto moves = audioquantize::plan (sources, step, strength);
        if (moves.empty())
            return reply (fail ("No hits were found in the audio."));

        const auto furthest = audioquantize::furthest (project->getEdit(), moves);
        const auto changed = furthest >= 0.001;
        if (changed)
        {
            beginEdit ("Quantize Audio");
            for (const auto& source : sources)
                if (const auto error = audioquantize::apply (*source.clip, moves); error.isNotEmpty())
                    return reply (fail (error));
        }
        reply (ok ({ { "hits", (int) moves.size() }, { "furthest", furthest }, { "changed", changed } }));
    };

    search->left = clips.size();
    for (int i = 0; i < clips.size(); ++i)
        findTransients (pitchedits::originalOf (*dynamic_cast<te::WaveAudioClip*> (clips[i])), [search, i, finish] (const std::vector<double>* times)
        {
            if (times != nullptr)
                search->found[(size_t) i].second = *times;
            else
                search->unreadable = true;
            if (--search->left == 0)
                finish();
        });
}

void Session::sliceToPads (te::WaveAudioClip& clip, Reply reply)
{
    if (const auto problem = slices::problemWith (clip); problem.isNotEmpty())
        return reply (fail (problem));

    // Its hits first, then where to cut and the file's copy into the song (if it plays from
    // elsewhere) on the import thread, and the track last: the song can change meanwhile.
    findTransients (pitchedits::originalOf (clip), [this, reply, song = songSerial, id = idOf (clip)] (const std::vector<double>* times)
    {
        const auto wave = [this, id, song]
        {
            return project != nullptr && songSerial == song ? dynamic_cast<te::WaveAudioClip*> (findClip (id)) : nullptr;
        };
        auto* found = wave();
        if (found == nullptr)
            return reply (fail ("The clip was removed before it was sliced."));
        if (times == nullptr)
            return reply (fail ("The clip's file can't be read."));

        // Private copies for the other thread: JUCE converts a File's text in place.
        const auto privateCopy = [] (const juce::File& f) { return juce::File (juce::String::fromUTF8 (f.getFullPathName().toRawUTF8())); };
        const auto part = slices::playedPart (*found);
        const auto file = slices::fileOf (*found);
        const auto hits = (int) std::count_if (times->begin(), times->end(), [&] (double t) { return part.contains (t); });
        auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;

        importThread.addJob ([this, alive = alive, reply, wave, part, hits, times = *times, &formats, file = privateCopy (file), bundle = privateCopy (project->getBundle())]
        {
            const auto cuts = slices::cutFile (file, formats, part, times);
            const auto path = cuts.has_value() && cuts->size() > 1 ? drumfiles::bringIn (file, bundle) : juce::String();

            juce::MessageManager::callAsync ([this, alive, reply, wave, part, hits, cuts, path, bundle]
            {
                if (! *alive)
                    return;

                auto* target = wave();
                if (target == nullptr)
                    return reply (fail ("The clip was removed before it was sliced."));
                if (! cuts.has_value())
                    return reply (fail ("The clip's file can't be read."));
                if (cuts->size() < 2)
                    return reply (fail (target->getName() + " has no hits to slice it at."));
                if (path.isEmpty())
                    return reply (fail ("Couldn't copy the clip's file into the song."));
                if (auto* track = frozenTargetOf ("clip.slice", object ({ { "id", idOf (*target) } })))
                    return reply (fail (freeze::lockedMessage (*track)));

                const auto now = slices::playedPart (*target);
                if (slices::problemWith (*target).isNotEmpty() || std::abs (now.getStart() - part.getStart()) + std::abs (now.getEnd() - part.getEnd()) > 1.0e-3
                    || project->getBundle().getFullPathName() != bundle.getFullPathName())
                    return reply (fail ("The clip changed while it was being sliced. Try again."));

                beginEdit ("Slice to Drum Pads");
                auto* midi = slices::toPads (*target, path, *cuts, project->nextTrackColour());
                if (midi == nullptr)
                    return reply (fail ("Couldn't add the drum track."));
                reply (ok ({ { "id", idOf (*midi) }, { "trackId", idOf (*midi->getTrack()) }, { "slices", (int) cuts->size() }, { "hits", hits } }));
            });
        });
    });
}

void Session::findTransients (const juce::File& fileIn, std::function<void (const std::vector<double>*)> done)
{
    // As detectTempo: a private copy of the path, one search per file contents, results kept.
    const juce::File file (juce::String::fromUTF8 (fileIn.getFullPathName().toRawUTF8()));
    const auto key = tempodetect::cacheKey (file);

    if (const auto known = foundTransients.find (key); known != foundTransients.end())
        return done (&known->second);

    // In flight per song: a search for an earlier song stops, so it isn't joined.
    const auto flight = key + "|" + juce::String (songSerial);
    auto& waiting = findingTransients[flight];
    waiting.push_back (std::move (done));
    if (waiting.size() > 1)
        return; // already being searched

    auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;
    transientThread.addJob ([this, alive = alive, stop = stopDetecting, song = currentSong, serial = songSerial, file, key, flight, &formats]
    {
        auto result = transients::listen (file, formats, [stop, song, serial] { return stop->load() || song->load() != serial; });

        juce::MessageManager::callAsync ([this, alive, key, flight, result = std::move (result)]
        {
            if (! *alive)
                return;

            // Only a file read to its end is remembered (one that couldn't be read is tried again).
            const std::vector<double>* times = nullptr;
            if (result.read)
                times = &(foundTransients[key] = result.times);

            auto callbacks = std::move (findingTransients[flight]);
            findingTransients.erase (flight);
            for (auto& callback : callbacks)
                callback (times);
        });
    });
}

Session::PitchCopy Session::pitchState (const te::WaveAudioClip& clip) const
{
    if (comparingPitch.count (idOf (clip)) > 0 || ! pitchedits::isWaitingForCopy (clip, project->getBundle()))
        return PitchCopy::playing;
    const auto copy = pitchedits::copyFor (pitchedits::originalOf (clip), pitchedits::editsOf (clip), project->getBundle());
    return failedPitchCopies.count (copy.getFullPathName()) > 0 ? PitchCopy::failed : PitchCopy::making;
}

void Session::exportDawProject (const juce::File& file, Reply reply)
{
    if (dawProjectThread.getNumJobs() > 0)
        return reply (fail ("A DAWproject file is still being written. Try again once it's done."));
    if (! pitchCopiesReady())
        return reply (fail ("Pitch corrections are still being made. Try again in a moment."));

    juce::String why;
    auto song = dawproject::read (project->getEdit(), why);
    if (! song.has_value())
        return reply (fail (why));

    juce::int64 bytes = 0;
    for (const auto& media : song->media)
        bytes += media.source.getSize();
    if (bytes > 100 * 1024 * 1024)
        emit ("app.notice", object ({ { "message", "Writing " + file.getFileName() + "..." } }));

    // Its own copy of the path for the thread (JUCE writes into a shared path's memory).
    const auto path = file.getFullPathName();
    auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;
    dawProjectThread.addJob ([alive = alive, stop = stopDetecting, song = std::move (*song), reply, path, &formats,
                              target = juce::File (juce::String::fromUTF8 (path.toRawUTF8()))]
    {
        const auto result = dawproject::write (song, target, formats, [stop] { return stop->load(); });

        juce::MessageManager::callAsync ([alive, reply, path, result, leftOut = song.leftOut]
        {
            if (! *alive)
                return;
            juce::Array<juce::var> left;
            for (const auto& what : leftOut)
                left.add (what);
            reply (result.wasOk() ? ok ({ { "path", path }, { "leftOut", left } }) : fail (result.getErrorMessage()));
        });
    });
}

bool Session::pitchCopiesReady()
{
    if (std::exchange (pitchEditsChanged, false))
        syncPitchEdits();
    for (auto* track : te::getAudioTracks (project->getEdit()))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && pitchState (*wave) == PitchCopy::making)
                return false;
    return true;
}

void Session::syncPitchEdits()
{
    const auto bundle = project->getBundle();
    std::set<juce::String> present;
    for (auto* track : te::getAudioTracks (project->getEdit()))
        for (auto* clip : track->getClips())
        {
            auto* wave = dynamic_cast<te::WaveAudioClip*> (clip);
            if (wave == nullptr)
                continue;
            present.insert (idOf (*wave));

            const auto needed = pitchedits::sync (*wave, bundle, comparingPitch.count (idOf (*wave)) > 0);
            if (needed == juce::File() || failedPitchCopies.count (needed.getFullPathName()) > 0
                || ! renderingPitchCopies.insert (needed.getFullPathName()).second)
                continue; // nothing to make, being made, or couldn't be made (it plays its recording)

            refreshTrack (track->itemID); // "pitchRendering"
            auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;
            pitchThread.addJob ([this, alive = alive, stop = stopDetecting, song = currentSong, serial = songSerial,
                                 generation = pitchGeneration, edited = pitchGeneration->load(),
                                 original = juce::File (juce::String::fromUTF8 (pitchedits::originalOf (*wave).getFullPathName().toRawUTF8())),
                                 target = juce::File (juce::String::fromUTF8 (needed.getFullPathName().toRawUTF8())),
                                 edits = pitchedits::editsOf (*wave), &formats]
            {
                // Edits changed since this was asked for: not made now (sync asks again if it's still wanted).
                auto outdated = [generation, edited] { return generation->load() != edited; };
                const auto made = ! outdated() && pitchedits::renderTo (original, edits, target, formats,
                                                        [stop, song, serial, outdated] { return stop->load() || song->load() != serial || outdated(); });
                const auto stoppedEarly = outdated();

                juce::MessageManager::callAsync ([this, alive, serial, made, stoppedEarly, path = target.getFullPathName()]
                {
                    if (! *alive || project == nullptr || songSerial != serial)
                        return;
                    renderingPitchCopies.erase (path);
                    if (! made && ! stoppedEarly)
                    {
                        failedPitchCopies.insert (path); // not tried again this session
                        logLine ("pitch: couldn't make " + path);
                    }
                    syncPitchEdits(); // the clips waiting for it play it now
                    triggerAsyncUpdate();
                });
            });
        }

    // A clip deleted while comparing doesn't compare when it comes back (undone).
    for (auto it = comparingPitch.begin(); it != comparingPitch.end();)
        it = present.count (*it) > 0 ? std::next (it) : comparingPitch.erase (it);
}

void Session::findPitch (const juce::File& fileIn, std::function<void (const audiopitch::Analysis*)> done)
{
    // As findTransients: one search per file contents and song, results kept.
    const juce::File file (juce::String::fromUTF8 (fileIn.getFullPathName().toRawUTF8()));
    const auto key = tempodetect::cacheKey (file);

    if (const auto known = foundPitches.find (key); known != foundPitches.end())
        return done (&known->second);

    const auto flight = key + "|" + juce::String (songSerial);
    auto& waiting = findingPitches[flight];
    waiting.push_back (std::move (done));
    if (waiting.size() > 1)
        return; // already being searched

    auto& formats = daw.getEngine().getAudioFileFormatManager().readFormatManager;
    pitchThread.addJob ([this, alive = alive, stop = stopDetecting, song = currentSong, serial = songSerial, file, key, flight, &formats]
    {
        auto result = audiopitch::listen (file, formats, [stop, song, serial] { return stop->load() || song->load() != serial; });

        juce::MessageManager::callAsync ([this, alive, key, flight, result = std::move (result)]
        {
            if (! *alive)
                return;

            const audiopitch::Analysis* found = nullptr;
            if (result.read)
                found = &(foundPitches[key] = result);

            auto callbacks = std::move (findingPitches[flight]);
            findingPitches.erase (flight);
            for (auto& callback : callbacks)
                callback (found);
        });
    });
}

double Session::normalizeTargetDb() const
{
    return juce::jlimit (-60.0, 0.0, daw.getSettings().getDoubleValue ("normalizeDb", clipedits::defaultNormalizeDb));
}

void Session::sungClipsPlayOnce()
{
    // A voice sings a clip's notes once: one that repeats, put on a vocal track, becomes its repeats.
    for (auto* track : te::getAudioTracks (project->getEdit()))
        if (vocals::isVocal (*track))
            for (auto* clip : juce::Array<te::Clip*> (track->getClips()))
                if (cliploop::loops (*clip))
                    cliploop::separate (*clip, &undo());
}

void Session::syncClipEdits()
{
    const auto behaviour = clipBehaviour();

    for (auto* track : te::getAudioTracks (project->getEdit()))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                if (takes::folderIdOf (*wave).isEmpty()) // a comp's joins have fades of their own
                    clipedits::sync (*wave, behaviour);
}

midiinput::Touch Session::midiTouch() const
{
    return midiinput::checked ({ daw.getSettings().getValue ("midiTouch", "played"), daw.getSettings().getIntValue ("midiFixedVelocity", 100) });
}

juce::String Session::midiQuantise() const
{
    return midiinput::gridFor (daw.getSettings().getValue ("midiQuantise", "off")).name;
}

juce::String Session::midiRecordingMode() const
{
    return daw.getSettings().getValue ("midiRecording", "merge") == "replace" ? "replace" : "merge";
}

bool Session::midiLoopTakes() const
{
    return daw.getSettings().getBoolValue ("midiLoopTakes", true);
}

void Session::applyMidiRecordingMode()
{
    // Tracktion reads the mode when a recording ends; a device change during one sets it again.
    const auto recording = project != nullptr && project->getEdit().getTransport().isRecording();
    midiinput::setRecordingMode (daw.getEngine(), recording && midiTakesThisRecording ? "takes" : midiRecordingMode());
}

juce::var Session::captureMidi()
{
    auto& edit = project->getEdit();
    auto& transport = edit.getTransport();

    if (transport.isRecording())
        return fail ("You're recording: what you play is in the recording already.");

    const auto played = midiCapture.events();
    const auto playhead = transport.getPosition().inSeconds(), now = midiCapture.now();
    const auto notes = midicapture::latestTake (played, playhead, now);
    if (notes.empty())
        return fail ("Nothing to capture yet: play something on a MIDI keyboard or with musical typing (Ctrl+K), then Capture MIDI.", "nothingPlayed");

    juce::Array<te::AudioTrack*> targets;
    for (auto* track : te::getAudioTracks (edit))
        if (midiinput::takesMidi (*track) && midiinput::isArmed (*track) && ! freeze::isFrozen (*track))
            targets.add (track);

    if (targets.isEmpty())
        return fail ("Select or arm an instrument or vocal track to capture into.", "noTrack");

    // In beats, each note's start on the grid when quantize on input is on (as a recording's are:
    // to the nearest step), its length as played.
    auto& tempo = edit.tempoSequence;
    const auto beatsAt = [&] (double t) { return tempo.toBeats (tracktion::TimePosition::fromSeconds (juce::jmax (0.0, t))).inBeats(); };
    const auto grid = midiinput::gridFor (midiQuantise());

    midicapture::Phrase phrase;
    for (const auto& n : notes)
    {
        const auto start = beatsAt (n.start);
        phrase.notes.push_back ({ n.pitch, juce::jmax (0.0, midiinput::snap (start, grid)), juce::jmax (0.01, beatsAt (n.start + n.length) - start), n.velocity });
    }
    for (const auto& control : midicapture::latestControls (played, playhead, now))
        phrase.controls.push_back ({ control.type, beatsAt (control.time), control.value });

    beginEdit ("Capture MIDI");
    juce::Array<juce::var> ids;
    for (auto* track : targets)
    {
        auto forTrack = phrase;
        if (vocals::isVocal (*track))
            forTrack.controls.clear(); // a voice has no pedal
        if (auto* clip = midicapture::putOn (*track, forTrack, midiRecordingMode() == "replace", undo()))
            ids.add (idOf (*clip));
    }

    if (ids.isEmpty())
        return fail ("Couldn't create the clip.");

    midiCapture.clear(); // captured: the next capture is the next take
    return ok ({ { "ids", ids }, { "notes", (int) notes.size() } });
}

juce::var Session::describeMidiDevices()
{
    // Keyboards and controllers (physical inputs), and every input Tracktion has, the merged
    // one too (for diagnosis).
    juce::Array<juce::var> keyboards, all;
    for (auto& d : daw.getEngine().getDeviceManager().getMidiInDevices())
    {
        if (d == nullptr)
            continue;

        auto entry = object ({ { "id", d->getDeviceID() }, { "name", d->getName() }, { "enabled", d->isEnabled() } });
        if (d->getDeviceType() == te::InputDevice::physicalMidiDevice)
        {
            entry.getDynamicObject()->setProperty ("waiting", midiinput::isWaiting (*d));
            keyboards.add (entry);
        }

        entry.getDynamicObject()->setProperty ("type", (int) d->getDeviceType());
        all.add (entry);
    }

    return ok ({ { "devices", juce::var (midiinput::deviceNames (daw.getEngine())) }, { "keyboards", keyboards }, { "inputs", all } });
}

bool Session::midiFollowsSelection() const
{
    return daw.getSettings().getBoolValue ("midiFollowsSelection", true);
}

void Session::syncMidiInput (bool evenWhileRecording)
{
    if (project == nullptr)
        return;

    midiCapture.attach (project->getEdit()); // the merged input may be new (harmless if not)

    // Clicking another track while recording doesn't move the recording (no take is cut off or
    // started half-way): that waits until the recording lands (foldRecordings). Arming does.
    if (! evenWhileRecording && project->getEdit().getTransport().isRecording())
        return;

    const auto follows = midiFollowsSelection();

    for (auto* track : te::getAudioTracks (project->getEdit()))
    {
        if (! midiinput::takesMidi (*track))
            continue;

        // A frozen track's instrument doesn't play, and it can't record (daw/Freeze).
        const auto asked = midiArmed.contains (track->itemID) || (follows && track->itemID == midiCurrent);
        if (asked && restAsked.count (idOf (*track)) == 0)
            wake (*track); // to be played
        const auto wanted = ! freeze::isFrozen (*track) && (midiArmed.contains (track->itemID) || (follows && track->itemID == midiCurrent));
        if (wanted != midiinput::isArmed (*track))
            (void) midiinput::setArmed (*track, wanted);
    }
}

juce::var Session::armTrack (te::AudioTrack& track, bool on)
{
    // Instrument tracks take MIDI from every keyboard (daw/MidiInput.h): no device to open.
    if (midiinput::takesMidi (track))
    {
        if (on)
            midiArmed.addIfNotAlreadyThere (track.itemID);
        else
            midiArmed.removeAllInstancesOf (track.itemID);

        syncMidiInput (true);
        triggerAsyncUpdate();

        if (on && ! midiinput::isArmed (track))
        {
            midiArmed.removeAllInstancesOf (track.itemID);
            return fail ("Label's MIDI input isn't ready yet. Try again in a moment.");
        }
        return ok();
    }

    if (! on)
    {
        recording::setArmed (track, false);

        // The microphone Label opened for arming closes again once nothing is armed (Windows
        // shows it as in use while open). One chosen in Settings stays open.
        bool anyArmed = false;
        for (auto* other : te::getAudioTracks (project->getEdit()))
            anyArmed = anyArmed || recording::isArmed (*other);

        if (! anyArmed && openedInputForArming && ! project->getEdit().getTransport().isRecording())
        {
            auto* close = new juce::DynamicObject();
            close->setProperty ("input", juce::String());
            close->setProperty ("automatic", true);
            daw.applyDeviceSettings (juce::var (close));
            openedInputForArming = false;
            triggerAsyncUpdate();
        }

        return ok();
    }

    if (instruments::kindOf (track) != "audio")
        return fail ("Only audio tracks record for now. Add an audio track to record into.");

    auto& edit = project->getEdit();

    // The first time: open the computer's default input.
    if (! recording::hasOpenInput (daw.getEngine()))
    {
        if (! daw.openDefaultInput() || ! recording::hasOpenInput (daw.getEngine()))
            return fail ("Label couldn't open a microphone or audio input. Check that one is connected and "
                         "that Windows allows apps to use the microphone, then choose it in Settings.", "noInput");

        openedInputForArming = true;

        auto& devices = daw.getEngine().getDeviceManager();
        devices.rescanWaveDeviceList();
        devices.dispatchPendingUpdates();
        edit.dispatchPendingUpdatesSynchronously();
    }

    // Give the track a free input if it has none (or one that isn't really there).
    const auto available = recording::describeInputs (edit);
    const auto current = recording::inputOf (track);
    bool currentIsReal = false;

    if (auto* inputs = available.getArray())
        for (const auto& input : *inputs)
            currentIsReal = currentIsReal || input["id"].toString() == current;

    if (! currentIsReal)
    {
        juce::StringArray taken;
        for (auto* other : te::getAudioTracks (edit))
            if (other != &track)
                taken.add (recording::inputOf (*other));

        juce::String chosen;

        if (auto* inputs = available.getArray())
            for (const auto& input : *inputs)
                if (chosen.isEmpty() && ! taken.contains (input["id"].toString()))
                    chosen = input["id"].toString();

        if (chosen.isEmpty())
            return fail ("Every input is already used by another track. Choose one for this track in its input menu.", "noInput");

        beginEdit ("Choose Input");

        if (! recording::setInput (track, chosen))
            return fail ("That input isn't available. Check Settings.", "noInput");
    }

    recording::setArmed (track, true);
    return ok();
}

void Session::restartLoudnessAtTop (double from)
{
    // Played or recorded from the top: integrated loudness and the true peak start again (called
    // before the first block, so the song's opening counts).
    if (from < 0.05)
        daw.getLoudnessMeter().reset();
}

juce::var Session::record()
{
    auto& edit = project->getEdit();
    auto& transport = edit.getTransport();

    if (transport.isRecording())
    {
        stopTransport();
        return ok ({ { "recording", false } });
    }

    bool anyArmed = false;
    int audioInputs = 0;
    for (auto* track : te::getAudioTracks (edit))
    {
        audioInputs += recording::isArmed (*track) ? 1 : 0;
        anyArmed = anyArmed || recording::isArmed (*track) || midiinput::isArmed (*track);
    }

    if (! anyArmed)
        return fail ("Arm a track first: the round button on its header.", "nothingArmed");

    // Room for the take: none, and it doesn't start; not much, and it says how much.
    if (auto* device = daw.getDeviceManager().getCurrentAudioDevice(); device != nullptr && audioInputs > 0)
    {
        const auto left = safewrite::bytesFree (project->getAudioFolder());
        const auto minutes = left.has_value() ? recording::minutesLeft (*left, audioInputs, device->getCurrentSampleRate()) : 1000.0;
        if (minutes < 1.0)
            return fail ("The disk is full: there is no room for a recording. Free some space first.", "diskFull");
        if (minutes < 30.0)
            emit ("app.notice", object ({ { "message", "The disk is almost full: there is room for about " + juce::String ((int) minutes) + " min of recording." } }));
    }

    const auto range = songend::rangeOf (edit);

    if (songend::isLoopRecording (edit))
    {
        // Loop recording: from the range's start, a take per pass.
        if (range->getLength() < songend::minimumLoopRecordRange)
            return fail ("Loop recording needs a range of at least 2 seconds. Make the range longer, or turn looping off.", "rangeTooShort");

        // Takes split at the passes, counted from the range's start: never start mid-pass.
        if (transport.isPlaying())
            transport.stop (false, false);
    }
    else if (songend::isPunchOn (edit) && ! range.has_value())
    {
        return fail ("Punch records inside the range: drag on the ruler to set one.", "noRange");
    }

    // A file playing in the browser would be heard in the take.
    stopPreview();

    // Without a range, recording runs past the song's end instead of looping back.
    songend::sync (edit);
    transport.looping = songend::isLoopRecording (edit);
    passKeeper->watch();

    // MIDI loop passes become takes of one clip (Settings can make them merge instead).
    midiTakesThisRecording = transport.looping && midiLoopTakes();
    midiinput::setRecordingMode (daw.getEngine(), midiTakesThisRecording ? "takes" : midiRecordingMode());

    // Recording while the song already plays carries on from there: the meter does too.
    if (! transport.isPlaying())
        restartLoudnessAtTop (transport.looping ? range->getStart() : transport.getPosition().inSeconds());

    daw.getOutputGuard().turnOn(); // as Play does
    transport.record (false);
    triggerAsyncUpdate(); // the window shows it: a MIDI take changes nothing else in the song yet
    return ok ({ { "recording", transport.isRecording() } });
}

void Session::recordingAboutToStart (te::InputDeviceInstance& input, te::EditItemID target)
{
    midiCapture.clear(); // what's played from now on is in the recording

    const auto file = input.getRecordingFile (target);

    if (file == juce::File())
        return;

    recordingTakes.push_back ({ target, file, daw.getEngine().getRecordingThumbnailManager().getThumbnailFor (file), 0 });
    writeTakesJournal();

    // The song as it is now must be recoverable too, or the take would have nowhere to go back to.
    writeRecoveryIfNeeded (true);
    triggerAsyncUpdate();
}

void Session::recordingFinished (te::InputDeviceInstance&, te::EditItemID target, const juce::ReferenceCountedArray<te::Clip>& clips)
{
    std::erase_if (recordingTakes, [&] (const LiveTake& take) { return take.track == target; });

    // Named like their files ("Vocal Take 2"), not Tracktion's "Vocal Recording 2"; a MIDI
    // recording after its track, as a new MIDI clip is.
    for (auto* clip : clips)
    {
        if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
        {
            if (auto* track = midi->getTrack())
                midi->setName (track->getName());

            if (midiTakesThisRecording)
                recordedMidiTakes.push_back (midi->itemID);
        }

        if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
        {
            wave->setName (wave->getSourceFileReference().getFile().getFileNameWithoutExtension());

            if (auto* track = dynamic_cast<te::AudioTrack*> (wave->getTrack()))
                recordedClips.emplace_back (track->itemID, wave->itemID);
        }
    }

    // The take is a clip in the song now; it is safe once the recovery snapshot holds it.
    writeRecoveryIfNeeded (true);
    writeTakesJournal();
    songend::sync (project->getEdit());
    triggerAsyncUpdate();
}

void Session::keepSungPhrases (bool keep)
{
    if (keep == (sungPhrases != nullptr))
        return;

    if (! keep)
        sungPhrases->discard();
    sungPhrases = keep ? std::make_shared<SungPhrases> (localDataFolder().getChildFile ("Sung")) : nullptr;
    vocalEngine->setSungStore (sungPhrases);
}

void Session::hearVersion (const juce::String& id, double from, Reply reply)
{
    if (project->getEdit().getTransport().isRecording())
        return reply (fail ("Stop recording first."));
    if (bouncing || isExporting())
        return reply (fail ("Another file is still being written. Try again once it's done."));

    stopKeepingSounds(); // one copy of the song at a time
    stopTransport();

    const auto play = [this, id, reply] (const VersionSound::Sound& sound)
    {
        // Changed over from another version: on from the same place in the song.
        double at = 0;
        if (const auto other = versionSounds.find (previewPath.fromFirstOccurrenceOf ("version:", false, false)); other != versionSounds.end())
            if (const auto position = preview.position(); position.has_value())
                at = std::max (0.0, other->second.start + *position - sound.start);

        previewPath = "version:" + id;
        preview.play (sound.file, [reply, start = sound.start] (juce::Result result, double length)
        {
            reply (result.wasOk() ? ok ({ { "start", start }, { "seconds", length } }) : fail (result.getErrorMessage()));
        }, at);
    };

    if (const auto known = versionSounds.find (id); known != versionSounds.end())
        return play (known->second);

    juce::var song;
    if (id == "now")
        song = project->toJson();
    else if (const auto result = songversions::read (project->getBundle(), id, song); result.failed())
        return reply (fail (result.getErrorMessage()));

    if (versionSoundFolder == juce::File())
        versionSoundFolder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile (LABEL_PRODUCT_NAME " versions", {}, false);
    versionSoundFolder.createDirectory();

    versionSound.render (project->getBundle(), song, from, daw.getEngine().getDeviceManager().getSampleRate(),
                         versionSoundFolder.getNonexistentChildFile ("version", ".wav", false),
                         [this, id, reply, play] (juce::Result result, VersionSound::Sound sound)
    {
        if (result.failed())
            return reply (fail (result.getErrorMessage()));
        versionSounds[id] = sound;
        play (sound);
    });
}

void Session::forgetVersionSounds()
{
    versionSound.stop();
    if (previewPath.startsWith ("version:"))
    {
        preview.stop();
        previewPath.clear();
    }
    versionSounds.clear();
    if (versionSoundFolder != juce::File())
        std::exchange (versionSoundFolder, juce::File()).deleteRecursively();
}

void Session::stopKeepingSounds()
{
    keeper.stop();
    keptAtSave = -1; // it goes over the song again at the next quiet moment
    lastBusyTime = juce::Time::getMillisecondCounter();
}

void Session::keepTrackSounds()
{
    if (project == nullptr)
        return;

    // It works on a copy, but on the same processor: never beside playback, recording or a render.
    const auto now = juce::Time::getMillisecondCounter();
    const auto& transport = project->getEdit().getTransport();
    if (transport.isPlaying() || transport.isRecording() || isExporting() || bouncing)
    {
        if (keeper.isBusy())
            stopKeepingSounds();
        lastBusyTime = now;
        return;
    }

    const juce::uint32 quietMs = restAsked.empty() ? 10000 : 500; // somebody waits for it
    if (keeper.isBusy() || versionSound.isBusy() || keptAtSave == project->getSavedCount() || project->isUntitled()
        || now - lastBusyTime < quietMs || now - lastChangeTime < quietMs
        || ! daw.getSettings().getBoolValue ("keepTrackSounds", true) || ! pitchCopiesReady())
        return;

    keptAtSave = project->getSavedCount();
    const auto song = juce::JSON::parse (project->getBundle().getChildFile ("project.json"));
    if (! song.isObject())
        return;

    // A sound no track of the saved song has any more is about to go: whoever rests on it plays live first.
    std::set<juce::String> upToDate;
    if (const auto* saved = song["tracks"].getArray())
        for (const auto& t : *saved)
            if (const auto kept = keptsound::find (project->getBundle(), song, t); kept.has_value() && kept->current)
                upToDate.insert (kept->file.getFullPathName());
    for (auto* track : te::getAudioTracks (project->getEdit()))
        if (keptsound::isResting (*track) && upToDate.count (freeze::fileOf (*track).getFullPathName()) == 0)
            wake (*track);

    // The saved song's tracks are in the open one's order, unless it was changed since the save.
    std::set<int> heavy;
    const auto tracks = folders::tracksInOrder (project->getEdit());
    if (knownDirty == false)
        for (int i = 0; i < tracks.size(); ++i)
            if (heavyTracks.count (idOf (*tracks[i])) > 0)
                heavy.insert (i);

    keeper.start (project->getBundle(), song, daw.getEngine().getDeviceManager().getSampleRate(), heavy);
}

void Session::noteTrackLoads()
{
    if (project == nullptr)
        return;

    if (std::exchange (loadsOfSong, songSerial) != songSerial)
    {
        trackLoads.clear();
        heavyTracks.clear();
        restAsked.clear();
        keptLive.clear();
        toWake.clear();
    }

    const auto& transport = project->getEdit().getTransport();
    if (! transport.isPlaying() || isExporting() || bouncing)
        return;

    lastPlayedTime = juce::Time::getMillisecondCounter();
    const auto limit = (float) (daw.getSettings().getDoubleValue ("restTracksAbove", defaultRestAbove) / 100.0);

    for (auto* track : te::getAudioTracks (project->getEdit()))
    {
        if (freeze::isFrozen (*track))
            continue;

        float load = 0;
        for (auto* plugin : freeze::pluginsCovered (*track))
            if (plugin->isEnabled() && plugin->shouldMeasureCpuUsage())
            {
                load += (float) plugin->getCpuUsage();
                if (auto* isolated = automation::isolatedOf (*plugin))
                    load += isolated->load(); // Tracktion sees only the hand-over to its helper
            }

        // Over a few seconds: one slow moment (a sample loading) isn't a heavy track.
        const auto id = idOf (*track);
        auto& known = trackLoads[id];
        known += 0.2f * (load - known);
        if (known > limit && heavyTracks.insert (id).second)
            keptAtSave = -1; // its kept sound is still to be compared with a second render
    }
}

juce::String Session::inUse (te::AudioTrack& track, bool asked)
{
    if (automation::modeOf (track) != te::AutomationMode::read)
        return "automation";
    if (pluginWindows.anyOpenOn (track))
        return "window";

    // One that can be played or recorded onto stays live; one only selected rests if it was asked to.
    const auto takesMidi = midiinput::takesMidi (track);
    if (takesMidi ? midiArmed.contains (track.itemID) : recording::isArmed (track))
        return "armed";
    if (takesMidi && ! asked && midiFollowsSelection() && track.itemID == midiCurrent)
        return "selected";

    for (auto* plugin : track.pluginList)
        if (auto* isolated = automation::isolatedOf (*plugin); isolated != nullptr && isolated->hasCrashed())
            return "crashed";
    return {};
}

bool Session::canRestUnheard (te::AudioTrack& track, const keptsound::Kept& kept)
{
    const auto meter = trackMeters.find (idOf (track));
    if (meter == trackMeters.end() || meter->second == nullptr || juce::Time::getMillisecondCounter() - meter->second->lastHeard < 300)
        return false;

    // Until playback has been built again. Across a loop's end the sound to come is elsewhere.
    constexpr double before = 0.2, ahead = 0.8;
    const auto& transport = project->getEdit().getTransport();
    const auto position = transport.getPosition().inSeconds();
    if (transport.looping && position + ahead > transport.getLoopRange().getEnd().inSeconds())
        return false;
    return keptsound::isSilent (kept, position - before, position + ahead);
}

juce::String Session::whyAwake (te::AudioTrack& track)
{
    if (! daw.getSettings().getBoolValue ("keepTrackSounds", true))
        return "off";
    if (! keptsound::canBeKept (track))
        return "never";

    const auto id = idOf (track);
    if (keptLive.count (id) > 0)
        return "live";
    if (const auto use = inUse (track, restAsked.count (id) > 0); use.isNotEmpty())
        return use;
    if (project->isUntitled() || knownDirty == true)
        return "unsaved";

    // Two renders of it differed, so it may only rest when asked to. (savedSong is read once it was about to rest.)
    if (restSaved == project->getSavedCount() && restSong == songSerial && restAsked.count (id) == 0)
    {
        const auto place = folders::tracksInOrder (project->getEdit()).indexOf (&track);
        if (const auto* saved = savedSong["tracks"].getArray(); saved != nullptr && juce::isPositiveAndBelow (place, saved->size()))
            if (const auto kept = keptsound::find (project->getBundle(), savedSong, saved->getReference (place));
                kept.has_value() && kept->current)
            {
                if (kept->compared && ! kept->steady)
                    return "uneven";
                if (kept->steady && project->getEdit().getTransport().isPlaying())
                    return "sounding";
            }
    }

    return project->getEdit().getTransport().isPlaying() ? "playing" : "soon";
}

void Session::restHeavyTracks()
{
    const auto now = juce::Time::getMillisecondCounter();
    const auto playing = project != nullptr && project->getEdit().getTransport().isPlaying();
    if (project == nullptr || (heavyTracks.empty() && restAsked.empty()) || project->isUntitled() || keeper.isBusy() || isExporting() || bouncing
        || project->getEdit().getTransport().isRecording()
        || (! playing && restAsked.empty() && now - lastPlayedTime < 3000) || now - lastChangeTime < 1000 // its last echoes ring out
        || ! daw.getSettings().getBoolValue ("keepTrackSounds", true))
        return;

    juce::Array<te::Track*> tracks = folders::tracksInOrder (project->getEdit());
    const auto mayRest = [&] (te::Track* t) -> te::AudioTrack*
    {
        auto* track = dynamic_cast<te::AudioTrack*> (t);
        const auto wasAsked = track != nullptr && restAsked.count (idOf (*track)) > 0;
        if (track == nullptr || (! wasAsked && (heavyTracks.count (idOf (*track)) == 0 || keptLive.count (idOf (*track)) > 0
                                                || now - (playing ? lastWokenTime : lastPlayedTime) < 3000)) || freeze::isFrozen (*track)
            || inUse (*track, wasAsked).isNotEmpty())
            return nullptr;
        return track;
    };

    if (std::none_of (tracks.begin(), tracks.end(), [&] (auto* t) { return mayRest (t) != nullptr; }))
        return;

    // The kept sounds are the saved song's: only while the open one is the same.
    if (songChangesChecked != songChanges || knownDirtySaves != project->getSavedCount())
        checkDirtyLater();
    if (knownDirty != false)
        return;

    if (restSaved != project->getSavedCount() || restSong != songSerial)
    {
        restSaved = project->getSavedCount();
        restSong = songSerial;
        savedSong = juce::JSON::parse (project->getBundle().getChildFile ("project.json"));
    }

    const auto* saved = savedSong["tracks"].getArray();
    if (saved == nullptr || saved->size() != tracks.size())
        return;

    for (int i = 0; i < tracks.size(); ++i)
        if (auto* track = mayRest (tracks[i]))
            if (const auto kept = keptsound::find (project->getBundle(), savedSong, saved->getReference (i)); kept.has_value() && kept->current
                && (kept->steady || restAsked.count (idOf (*track)) > 0) && (! playing || canRestUnheard (*track, *kept)))
            {
                const juce::ScopedValueSetter<bool> changing (changingRest, true);
                keptsound::rest (*track, *kept);
                if (midiinput::takesMidi (*track) && midiinput::isArmed (*track))
                    (void) midiinput::setArmed (*track, false); // its instrument doesn't play now
            }
}

/** Rest Now, on a track's menu: it rests as soon as its sound is kept, however light it is. */
juce::var Session::restNow (te::AudioTrack& track)
{
    if (keptsound::isResting (track))
        return ok();
    if (const auto problem = freeze::problemWith (track); problem.isNotEmpty())
        return fail (problem);
    if (! daw.getSettings().getBoolValue ("keepTrackSounds", true))
        return fail ("Kept sounds are switched off in Settings (Editing).");
    if (midiinput::takesMidi (track) ? midiArmed.contains (track.itemID) : recording::isArmed (track))
        return fail ("That track is armed for recording. Disarm it first.");
    if (automation::modeOf (track) != te::AutomationMode::read)
        return fail ("That track is set to write automation. Set it to Read first.");
    if (pluginWindows.anyOpenOn (track))
        return fail ("Close that track's plugin windows first.");

    // What it rests on is made from the song on the disk.
    checkDirtyLater();
    if (project->isUntitled() || knownDirty != false)
        return fail ("Save the song first: a track rests on the sound of the saved song.");

    const auto song = juce::JSON::parse (project->getBundle().getChildFile ("project.json"));
    const auto tracks = folders::tracksInOrder (project->getEdit());
    const auto place = tracks.indexOf (&track);
    if (const auto* saved = song["tracks"].getArray(); saved == nullptr || ! juce::isPositiveAndBelow (place, saved->size())
                                                       || ! keptsound::isWanted (saved->getReference (place)))
        return fail ("Only a track with clips and a plugin of your own can rest, and not one with a sidechain.");

    keptLive.erase (idOf (track));
    restAsked.insert (idOf (track));
    keptAtSave = -1; // looked over again now
    return ok ({ { "playing", project->getEdit().getTransport().isPlaying() } });
}

void Session::wake (te::AudioTrack& track, bool forNow)
{
    if (! forNow)
        restAsked.erase (idOf (track));
    if (! keptsound::isResting (track))
        return;

    const juce::ScopedValueSetter<bool> changing (changingRest, true);
    keptsound::wake (track);
    lastPlayedTime = lastWokenTime = juce::Time::getMillisecondCounter(); // it isn't put back at once
}

void Session::wakeAll()
{
    if (project != nullptr)
        for (auto* track : te::getAudioTracks (project->getEdit()))
            wake (*track, true);
}

void Session::wakeFor (te::AutomatableParameter& param)
{
    auto* plugin = param.getPlugin();
    auto* track = plugin != nullptr ? dynamic_cast<te::AudioTrack*> (plugin->getOwnerTrack()) : nullptr;
    if (track != nullptr && keptsound::isResting (*track) && freeze::pluginsCovered (*track).contains (plugin))
        wake (*track);
}

void Session::wakeWhereControlsMove (const std::function<void()>& change)
{
    struct Control { te::AutomatableParameter::Ptr param; float value; };
    std::vector<Control> before;
    for (auto* track : te::getAudioTracks (project->getEdit()))
        if (keptsound::isResting (*track))
            for (auto* plugin : freeze::pluginsCovered (*track))
                for (auto* param : plugin->getAutomatableParameters())
                    before.push_back ({ param, param->getCurrentExplicitValue() });

    change();

    for (const auto& c : before)
        if (! juce::exactlyEqual (c.param->getCurrentExplicitValue(), c.value))
            wakeFor (*c.param);
}

void Session::stopTransport()
{
    auto& transport = project->getEdit().getTransport();
    endAutomationGesture();
    daw.cancelResume(); // the user's stop wins over carrying on after an output switch

    if (transport.isRecording())
        beginEdit ("Record");

    transport.stop (false, false);
}

void Session::foldRecordings()
{
    auto& edit = project->getEdit();
    const auto pending = std::exchange (recordedClips, {});

    for (const auto& [trackId, clipId] : pending)
    {
        auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (edit, trackId));
        auto* clip = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (edit, clipId));

        if (track != nullptr && clip != nullptr && clip->getTrack() == track)
            (void) takes::addRecording (*track, *clip, &undo());
    }

    // MIDI recorded in takes mode: its passes, and what it covers on its track, become its takes.
    for (const auto& id : std::exchange (recordedMidiTakes, {}))
        if (auto* clip = dynamic_cast<te::MidiClip*> (te::findClipForID (edit, id)))
            miditakes::fromRecording (*clip, &undo());
}

void Session::writeTakesJournal()
{
    const auto tracks = te::getAudioTracks (project->getEdit());
    std::vector<recording::Take> takes;

    for (const auto& take : recordingTakes)
        for (int i = 0; i < tracks.size(); ++i)
            if (tracks[i]->itemID == take.track)
                takes.push_back ({ i, take.file });

    (void) recording::writeJournal (takes);
}

juce::var Session::liveTakes()
{
    // A waveform point every 50 ms, as the loudest sample in it (0..1).
    constexpr double pointsPerSecond = 20.0;
    juce::Array<juce::var> takes;

    for (auto& take : recordingTakes)
    {
        if (take.thumbnail == nullptr)
            continue;

        auto& thumb = *take.thumbnail->thumb;
        const auto length = thumb.getTotalLength();
        const auto points = (int) (length * pointsPerSecond);
        juce::Array<juce::var> levels;

        for (int i = take.peaksSent; i < points; ++i)
        {
            float low = 0, high = 0;
            thumb.getApproximateMinMax (i / pointsPerSecond, (i + 1) / pointsPerSecond, 0, low, high);
            levels.add (juce::jmin (1.0f, juce::jmax (std::abs (low), std::abs (high))));
        }

        takes.add (object ({ { "track", take.track.toString() },
                             { "start", take.thumbnail->punchInTime.inSeconds() },
                             { "length", length },
                             { "from", take.peaksSent },
                             { "peaks", levels } }));
        take.peaksSent = juce::jmax (take.peaksSent, points);
    }

    return takes;
}

juce::var Session::tick()
{
    if (project == nullptr)
        return {};

    songend::enforce (project->getEdit());
    auto& transport = project->getEdit().getTransport();
    const auto playing = transport.isPlaying();

    const auto left = meterClient.getAndClearAudioLevel (0).dB;
    const auto right = meterClient.getNumChannelsUsed() > 1 ? meterClient.getAndClearAudioLevel (1).dB : left;
    const auto audible = left > meterFloorDb || right > meterFloorDb;

    // A note came in on a MIDI keyboard or musical typing since the last tick (the MIDI light).
    const auto midiIn = midiActivityMeter.get() != nullptr && midiActivity.getAndClearMidiLevel().dB > -99.0f;

    const auto position = transport.getPosition().inSeconds();
    const auto moved = std::abs (position - lastTickPosition) > 1.0e-6;

    // Momentary and short-term loudness fall for up to 3 s after the sound stops: keep ticking
    // until they're gone, and once more after (the tick that says so), so the readout doesn't
    // keep the last values it was sent.
    auto& loudness = daw.getLoudnessMeter();
    const auto loudnessShowing = loudness.momentary().has_value() || loudness.shortTerm().has_value();
    const auto loudnessWasShowing = std::exchange (lastTickShowedLoudness, loudnessShowing);

    if (! playing && ! wasPlaying && ! audible && ! midiIn && recordingTakes.empty() && ! moved && ! loudnessShowing && ! loudnessWasShowing)
        return {};

    lastTickPosition = position;

    if (wasPlaying && ! playing)
    {
        // Automated controls stopped moving: the song state shows where they ended up.
        endAutomationGesture();
        triggerAsyncUpdate();
    }

    wasPlaying = playing;

    const auto lufs = [] (std::optional<double> v) { return v.has_value() ? juce::var (std::round (*v * 10.0) / 10.0) : juce::var(); };

    return object ({ { "playing", playing },
                     { "loudness", object ({ { "measured", daw.loudnessMeasured() },
                                             { "momentary", lufs (loudness.momentary()) },
                                             { "shortTerm", lufs (loudness.shortTerm()) },
                                             { "integrated", lufs (loudness.integrated()) },
                                             { "truePeak", lufs (loudness.truePeak()) } }) },
                     { "automation", playing ? automation::liveValues (project->getEdit()) : juce::var() },
                     { "recording", transport.isRecording() },
                     { "takes", liveTakes() },
                     { "levels", trackLevels() },
                     { "reduction", effects::reductions (project->getEdit()) },
                     { "position", position },
                     { "midiIn", midiIn },
                     { "peakDb", juce::Array<juce::var> { juce::jmax (meterFloorDb, left), juce::jmax (meterFloorDb, right) } } });
}

juce::var Session::trackLevels()
{
    auto* levels = new juce::DynamicObject();
    std::map<juce::String, std::unique_ptr<TrackMeter>> live;

    // Tracks and folders (a folder's meter sits after its fader, like a track's).
    for (auto* track : folders::tracksInOrder (project->getEdit()))
    {
        auto* audio = dynamic_cast<te::AudioTrack*> (track);
        auto* meterPlugin = audio != nullptr ? audio->getLevelMeterPlugin() : track->pluginList.findFirstPluginOfType<te::LevelMeterPlugin>();

        if (meterPlugin == nullptr)
            continue;

        const auto id = idOf (*track);
        auto meter = std::move (trackMeters[id]);

        if (meter == nullptr || meter->measurer.get() != &meterPlugin->measurer)
        {
            meter = std::make_unique<TrackMeter>();
            meterPlugin->measurer.addClient (meter->client);
            meter->measurer = &meterPlugin->measurer;
        }

        const auto left = meter->client.getAndClearAudioLevel (0).dB;
        const auto right = meter->client.getNumChannelsUsed() > 1 ? meter->client.getAndClearAudioLevel (1).dB : left;
        levels->setProperty (id, juce::Array<juce::var> { juce::jmax (meterFloorDb, left), juce::jmax (meterFloorDb, right) });
        if (left > -80.0f || right > -80.0f)
            meter->lastHeard = juce::Time::getMillisecondCounter();
        live[id] = std::move (meter);
    }

    trackMeters = std::move (live); // meters of deleted tracks are released here
    return juce::var (levels);
}

std::optional<juce::WebBrowserComponent::Resource> Session::getResource (const juce::String& path)
{
    if (project == nullptr)
        return std::nullopt;

    // /vocal/<track id>/<generation>.bin: what the Vocal Editor draws (TrackRenderer::getView).
    if (path.startsWith ("/vocal/"))
    {
        auto* track = findTrack (path.fromFirstOccurrenceOf ("/vocal/", false, false).upToFirstOccurrenceOf ("/", false, false));
        auto* vocal = track != nullptr ? vocals::pluginOf (*track) : nullptr;

        if (vocal == nullptr)
            return std::nullopt;

        const auto data = vocal->getRenderer().getView();
        const auto* bytes = static_cast<const std::byte*> (data.getData());
        return juce::WebBrowserComponent::Resource { { bytes, bytes + data.getSize() }, "application/octet-stream" };
    }

    if (! path.startsWith ("/peaks/"))
        return std::nullopt;

    const auto key = path.fromLastOccurrenceOf ("/", false, false).upToFirstOccurrenceOf (".", false, false);
    const auto file = peaks.fileFor (key, project->getCacheFolder());

    juce::MemoryBlock data;

    if (file == juce::File() || ! file.loadFileAsData (data))
        return std::nullopt;

    const auto* bytes = static_cast<const std::byte*> (data.getData());
    return juce::WebBrowserComponent::Resource { { bytes, bytes + data.getSize() }, "application/octet-stream" };
}

} // namespace label
