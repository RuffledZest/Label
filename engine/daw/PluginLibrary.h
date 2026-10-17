#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** The user's third-party plugins (VST3): scanning, listing and creating them.

    Scanning runs a plugin at a time on a timer, so the window stays responsive.
    JUCE writes the plugin being scanned to a "dead man's pedal" file first; if a
    plugin crashes the app while being scanned, it is skipped on the next scan.
    (Scanning in a separate process, so a crash can't take the app down at all,
    is planned for the Pro milestone.)

    The list of found plugins is kept by Tracktion's PluginManager and saved in
    its settings, so a scan only needs to happen when plugins are added.
*/
class PluginLibrary final : private juce::Timer
{
public:
    explicit PluginLibrary (te::Engine&);
    ~PluginLibrary() override;

    /** Folders scanned by default: the system VST3 folders. */
    static juce::FileSearchPath defaultFolders();

    /** Starts scanning; onProgress (name being scanned, 0..1), onDone (number found). */
    void scan (const juce::FileSearchPath& folders,
               std::function<void (const juce::String&, float)> onProgress,
               std::function<void (int)> onDone);
    bool isScanning() const noexcept    { return scanner != nullptr; }

    /** [{ id, name, vendor, instrument, format }] for every known plugin. */
    juce::var describeAll() const;

    /** Creates a known plugin by id; nullptr (and an error message) if it can't be loaded. */
    te::Plugin::Ptr create (te::Edit&, const juce::String& id, juce::String& error) const;

    std::optional<juce::PluginDescription> find (const juce::String& id) const;

private:
    void timerCallback() override;

    te::Engine& engine;
    std::unique_ptr<juce::PluginDirectoryScanner> scanner;
    std::function<void (const juce::String&, float)> progressCallback;
    std::function<void (int)> doneCallback;
};

} // namespace label
