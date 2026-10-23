#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <map>
#include <mutex>

namespace label
{

namespace te = tracktion::engine;

/** The user's third-party plugins (VST3 and CLAP): scanning, listing and creating them.

    Scanning looks inside each plugin file from a helper program (isolation::HelperScanner), on
    a background thread, so a plugin that crashes or hangs while being checked can't take Label
    down or freeze its window. Such a file is skipped from then on (JUCE's blocklist, saved with
    the plugin list) until the user asks to try the skipped plugins again. Without the helper
    program, files are checked inside Label as before: one per tick of the message thread, with
    JUCE's "dead man's pedal" file so a plugin that crashed Label is skipped next time.

    The list of found plugins is kept by Tracktion's PluginManager and saved in its settings, so
    a scan only needs to happen when plugins are added.
*/
class PluginLibrary final : private juce::Timer,
                            private juce::Thread
{
public:
    /** A file a scan gave up on, and why (in words for the user). */
    struct Skipped
    {
        juce::String file, reason;
    };

    explicit PluginLibrary (te::Engine&);
    ~PluginLibrary() override;

    /** Folders scanned by default: the system VST3 and CLAP folders. */
    static juce::FileSearchPath defaultFolders();

    /** Starts scanning; onProgress (name being scanned, 0..1), onDone (number found, files
        skipped by this scan), both on the message thread. retrySkipped: clears the blocklist
        first, so files skipped before are checked again. */
    void scan (const juce::FileSearchPath& folders,
               std::function<void (const juce::String&, float)> onProgress,
               std::function<void (int, const std::vector<Skipped>&)> onDone,
               bool retrySkipped = false);
    bool isScanning() const noexcept    { return scanning.load(); }

    /** Stops a scan after (or during) the file being checked; onDone is still called. */
    void cancelScan();

    /** How long one file may take before it counts as hung (tests shorten it). */
    void setScanTimeout (int milliseconds)  { scanTimeoutMs = milliseconds; }

    /** [{ id, name, vendor, instrument, format }] for every known plugin. */
    juce::var describeAll() const;

    /** [{ file, name, reason }] for every file on the blocklist (reason if this run knows it). */
    juce::var describeSkipped() const;

    /** Creates a known plugin by id; nullptr (and an error message) if it can't be loaded. */
    te::Plugin::Ptr create (te::Edit&, const juce::String& id, juce::String& error) const;

    std::optional<juce::PluginDescription> find (const juce::String& id) const;

private:
    void timerCallback() override;
    void run() override;
    void finish();
    std::unique_ptr<juce::PluginDirectoryScanner> makeScanner();
    bool scanNext (juce::String& name);
    float progress() const;

    te::Engine& engine;
    std::unique_ptr<juce::PluginDirectoryScanner> scanner;   // for formatsToScan[formatIndex]
    std::vector<juce::AudioPluginFormat*> formatsToScan;
    size_t formatIndex = 0;
    juce::FileSearchPath scanFolders;
    juce::File pedal;
    bool inHelper = true;
    std::function<void (const juce::String&, float)> progressCallback;
    std::function<void (int, const std::vector<Skipped>&)> doneCallback;
    std::atomic<bool> scanning { false };
    int scanTimeoutMs = 60000;

    mutable std::mutex skippedLock;
    std::map<juce::String, juce::String> reasons;   // every file skipped since launch: why
    std::vector<Skipped> skippedThisScan;

    // Async calls from the scanning thread check this before touching the library.
    std::shared_ptr<PluginLibrary*> self = std::make_shared<PluginLibrary*> (this);
};

} // namespace label
