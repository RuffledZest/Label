#pragma once

#include "daw/DawEngine.h"
#include "daw/PeakCache.h"
#include "daw/Project.h"
#include "daw/Recovery.h"

#include <juce_gui_extra/juce_gui_extra.h>

namespace label
{

/** The app's working state: the open project, its transport, autosave and
    recovery, and every command the UI can send. All on the message thread.

    The UI never edits state directly. It sends commands; Session applies them to
    the Tracktion Edit (one undo step each) and broadcasts the resulting
    "project.state" snapshot. That keeps one source of truth, here.
*/
class Session final : private juce::ValueTree::Listener,
                      private juce::AsyncUpdater,
                      private juce::Timer,
                      private te::TransportControl::Listener
{
public:
    using Reply = std::function<void (juce::var)>;
    using Emit = std::function<void (const juce::Identifier& event, const juce::var& payload)>;

    Session (DawEngine&, Emit);
    ~Session() override;

    /** Handles one "project.* / transport.* / track.* / clip.* / edit.* / tempo.*" command.
        Some replies are async (they wait for a file dialog). */
    void handle (const juce::String& type, const juce::var& command, Reply reply);

    /** Files dropped on the timeline (paths from the WebView patch). */
    void handleDrop (const juce::var& payload);

    /** Called ~30 times a second: playhead + master meter, or null var when idle. */
    juce::var tick();

    /** Serves /peaks/<key>.bin to the WebView. */
    std::optional<juce::WebBrowserComponent::Resource> getResource (const juce::String& path);

    /** True if quitting now would lose work (the UI then asks the user). */
    bool hasUnsavedChanges();

    /** Clean shutdown: the user has decided about their work. */
    void prepareToQuit (bool keepUnsavedChanges);

    juce::var describeRecovery() const;
    juce::var snapshot();

    /** Called when the user confirms quitting from the UI dialog. */
    std::function<void()> onQuitConfirmed;

private:
    using Clip = te::Clip;

    // Commands
    juce::var openProject (std::unique_ptr<Project>);
    void chooseAndOpen (Reply);
    void chooseAndSaveAs (Reply, std::function<void()> afterSave = {});
    void chooseAndImport (te::AudioTrack*, tracktion::TimePosition, Reply);
    juce::var importFiles (const juce::Array<juce::File>&, te::AudioTrack*, tracktion::TimePosition);
    juce::var recover (bool restore);

    te::AudioTrack* findTrack (const juce::var& id) const;
    Clip* findClip (const juce::var& id) const;
    juce::UndoManager& undo() const                   { return project->getEdit().getUndoManager(); }
    void beginEdit (const juce::String& name);

    // State broadcasting + autosave
    void valueTreeChanged();
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override       { valueTreeChanged(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { valueTreeChanged(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override         { valueTreeChanged(); }
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void writeRecoveryIfNeeded();
    void playbackContextChanged() override;
    void attachMeter();
    void detachMeter();

    DawEngine& daw;
    Emit emit;
    PeakCache peaks;
    std::unique_ptr<Project> project;
    std::optional<recovery::Snapshot> pendingRecovery;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File bundleToDeleteOnExit;

    juce::String lastSnapshotText, lastRecoveryText;
    juce::uint32 lastChangeTime = 0;
    bool wasPlaying = false;

    te::LevelMeasurer::Client meterClient;
    te::EditPlaybackContext* meteredContext = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
};

} // namespace label
