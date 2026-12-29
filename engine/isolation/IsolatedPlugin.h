#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <tracktion_engine/tracktion_engine.h>
#include "isolation/Protocol.h"

namespace label::isolation
{

namespace te = tracktion::engine;

class HelperProcess;

/** A third-party plugin running in its own helper program (LabelPluginHost), seen by Tracktion
    as an ordinary plugin instance.

    In plain terms: this object stands in for the real plugin. It forwards audio, MIDI,
    transport and parameter changes to the helper through shared memory, and saves, restores and
    shows the plugin's window through messages. Parameter changes travel with the block they
    were made before (Tracktion plays an automated plugin in short pieces, setting its values
    before each), so automation moves the plugin in step with the audio however far behind the
    helper runs. If the plugin crashes, only the helper dies:
    this stand-in goes silent, reports the crash (setCrashListener), and restart() brings the
    plugin back with its last settings. See docs/design-plugin-isolation.md.

    Audio runs one block behind: the plugin's latency grows by one block, which Tracktion's
    delay compensation lines up with the other tracks. MIDI the plugin sends out comes back the
    same block behind, for the next plugin on the track. Not passed on (yet): programs (VST3
    plugins keep presets in their own state). */
class IsolatedPlugin final : public juce::AudioPluginInstance,
                             private juce::Timer
{
public:
    /** Starts a helper and loads the plugin in it. nullptr (with a message) if the helper can't
        start or the plugin won't load there. */
    static std::unique_ptr<IsolatedPlugin> create (const juce::PluginDescription&, double sampleRate, int blockSize,
                                                   juce::String& error);

    ~IsolatedPlugin() override;

    /** True once the helper has died (the plugin crashed or hung), until restart(). */
    bool hasCrashed() const noexcept;

    /** Starts a fresh helper with the plugin's last settings. Message thread only. */
    juce::Result restart();

    /** Opens the plugin's own window (in the helper's process). */
    bool showEditor();

    /** Tests only: a key pressed in the plugin's window that the plugin has no use for. */
    void keyForTesting (const juce::KeyPress&);

    /** Blocks the helper didn't finish in time (each one was played as silence). */
    int lateBlocks() const noexcept     { return late.load(); }
    void resetLateBlocks() noexcept     { late.store (0); }

    /** How much of a block's time the plugin takes in its helper (1: all of it); 0 if it has died. */
    float load() const noexcept;

    /** Tests only: makes the helper crash, as a buggy plugin would. */
    void crashForTesting();

    /** Tests only: moves a parameter as the plugin's own window would, or with no such parameter
        says that other settings changed. */
    void editForTesting (int parameter, float value);

    /** Tests only: the helper's process id (0 if it never answered). */
    int helperProcessId() const;

    /** The plugin's settings as of its last real change: one the user made in its own window
        (a control moved with the plugin's begin/end of an edit, or a preset it loaded itself;
        kept within a couple of seconds, or now if one is pending), or settings Label gave it
        (setStateInformation). Automation playing doesn't change it, nor do values the plugin
        reports on its own without an edit (meters, linked controls), so a song whose plugin is
        automated saves the same settings however far it played (automation::stableStateOf).
        Message thread. */
    juce::MemoryBlock settledState();

    /** The parameter the user last began moving in the plugin's own window (-1 before any),
        for adding its automation lane (mixing step 7). */
    int lastTouchedParameter() const noexcept              { return lastTouched; }

    //==============================================================================
    const juce::String getName() const override             { return description.name; }
    void fillInPluginDescription (juce::PluginDescription& d) const override   { d = description; }
    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioPluginInstance::processBlock;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    double getTailLengthSeconds() const override             { return tailSeconds; }
    bool acceptsMidi() const override                        { return midiIn; }
    bool producesMidi() const override                       { return midiOut; }
    juce::AudioProcessorEditor* createEditor() override      { return nullptr; } // the helper shows it: showEditor()
    bool hasEditor() const override                          { return editor; }
    int getNumPrograms() override                            { return 1; }
    int getCurrentProgram() override                         { return 0; }
    void setCurrentProgram (int) override                    {}
    const juce::String getProgramName (int) override         { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    /** Rendering offline (a bounce) or live: passed on to the plugin in the helper (setOffline),
        and offline each block waits for the helper. Tracktion calls it from its render thread
        before preparing; it waits for the helper's answer, so never call it on the audio thread. */
    void setNonRealtime (bool) noexcept override;

    //==============================================================================
    // Used by the parameters (any thread).
    label::isolation::Parameter* sharedParameter (int index) const noexcept;
    /** Label set a parameter (automation, the mixer): sent to the helper with the next block. */
    void wantValue (int index, float value) noexcept;
    juce::String parameterText (int index, float value);
    float parameterValue (int index, const juce::String& text);

private:
    IsolatedPlugin (const juce::PluginDescription&, std::unique_ptr<HelperProcess>, const juce::ValueTree& info);

    void timerCallback() override;
    void adopt (const juce::ValueTree& info);
    void keepState();
    void takeReportedValues (HelperProcess&);
    static BusesProperties busesFor (const juce::ValueTree& info);

    juce::PluginDescription description;
    std::unique_ptr<HelperProcess> helper;              // the live one
    std::vector<std::unique_ptr<HelperProcess>> dead;  // crashed ones, kept until we go (the audio thread may hold one)
    std::atomic<HelperProcess*> forAudio { nullptr };

    double tailSeconds = 0;
    bool midiIn = false, midiOut = false, editor = false, crashReported = false;
    int inputs = 0, outputs = 0, pluginLatency = 0;
    double preparedRate = 0;
    int preparedBlock = 0, behind = 0;  // behind: samples of delay added (one block)
    juce::MemoryBlock lastState;
    // The value Label last set for each parameter and how many times it was set (every set is
    // sent, even of the value sent last: the plugin may have moved it itself since), and a count
    // of all sets, read by the audio thread to send them with each block (processBlock).
    std::unique_ptr<std::atomic<float>[]> wanted;
    std::unique_ptr<std::atomic<std::uint32_t>[]> wantedSets;
    int numWanted = 0;
    std::atomic<std::uint32_t> wantedVersion { 0 };
    juce::MemoryBlock settled;      // settledState()
    bool settledKnown = false;
    bool settledStale = false;      // the user changed the plugin in its window since settled was taken
    int lastTouched = -1;
    juce::CriticalSection stateLock;
    std::atomic<int> late { 0 };
    std::atomic<bool> offlineGaveUp { false };   // this render waited the longest once already
    std::vector<std::uint32_t> seenChanges;
    std::vector<GestureReplay> gestures;   // per parameter: what Tracktion has been told

    /** Ends, in Tracktion, the gestures the helper left open (it crashed, or is being replaced). */
    void closeOpenGestures();
    std::uint32_t seenPluginChanges = 0, seenDisplayChanges = 0, seenSettingsChanges = 0;
    std::int32_t seenLatency = 0;
    bool stateChanged = false;      // the plugin changed itself since keepState()
    bool editedInWindow = false;    // an edit in its window the edit listener hasn't heard of
    int ticksSinceKept = 0;

    JUCE_DECLARE_WEAK_REFERENCEABLE (IsolatedPlugin)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IsolatedPlugin)
};

/** A plugin's name for the "Run inside Label" switch: format, maker and name. (Its identifier
    string and even its file path change once Tracktion has loaded it inside Label: the path then
    points into the .vst3 bundle. So neither can be the key.) */
juce::String switchKey (const juce::PluginDescription&);

/** The third-party formats that run in helpers: VST3 and CLAP. */
bool isIsolatedFormat (const juce::String& formatName);

/** Called on the message thread when an isolated plugin's helper dies. */
void setCrashListener (std::function<void (IsolatedPlugin&)>);

/** Called on the message thread when a parameter other than the last one is moved in an
    isolated plugin's own window (IsolatedPlugin::lastTouchedParameter). */
void setTouchListener (std::function<void (IsolatedPlugin&)>);

/** Called on the message thread once an edit made in an isolated plugin's own window is kept
    (within a couple of seconds): there is something new to save. Not for automation playing. */
void setEditListener (std::function<void (IsolatedPlugin&)>);

/** Called on the message thread for a key pressed in an isolated plugin's own window that the plugin
    left alone (Space in most of them). */
void setKeyListener (std::function<void (const juce::KeyPress&)>);

/** Label's window (its native handle), which plugins' windows stay above. */
void setMainWindow (void* handle);
std::int64_t mainWindow();

/** Where the helper program is (next to the app), or a non-existent file. */
juce::File helperExecutable();

/** Looks inside plugin files from a helper, so a plugin that crashes or hangs while being
    scanned ends the helper, not Label. JUCE's KnownPluginList calls it for every file a scan
    checks; a file it gives up on (false) goes on the list's blocklist and is skipped until the
    user asks to try again.

    One helper checks file after file; after a crash a fresh one tries the file once more, in
    case the crash was left behind by the file before. A file that takes longer than `timeoutMs`
    counts as hung. VST3 and CLAP; without the helper program, files are scanned inside Label (the
    caller must then be on the message thread, as JUCE's scanning expects). */
class HelperScanner final : public juce::KnownPluginList::CustomScanner
{
public:
    /** Called (on the scanning thread) for a file given up on: its path and why, in words. */
    using FailureCallback = std::function<void (const juce::String& file, const juce::String& reason)>;

    HelperScanner (FailureCallback, int timeoutMs);
    ~HelperScanner() override;

    bool findPluginTypesFor (juce::AudioPluginFormat&, juce::OwnedArray<juce::PluginDescription>&,
                             const juce::String& fileOrIdentifier) override;
    void scanFinished() override;

private:
    /** The scanning thread was asked to stop (juce::Thread or a thread-pool job). */
    bool givingUp() const       { return juce::Thread::currentThreadShouldExit() || shouldExit(); }

    FailureCallback onFailed;
    const int timeoutMs;
    std::unique_ptr<HelperProcess> helper;
};

/** Makes `engine` know CLAP plugins, and load third-party VST3 and CLAP plugins through helpers, except those `runsInside`
    says to load into Label itself (the "Run inside Label" switch), and except when the helper
    program is missing. */
void install (te::Engine& engine, std::function<bool (const juce::PluginDescription&)> runsInside);

} // namespace label::isolation
