#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** Native windows for third-party plugins' own editors (VST3 interfaces are native
    UI, not web pages). One window per plugin; closing the plugin closes its window. */
class PluginWindows final
{
public:
    PluginWindows();   // defined in the .cpp, where Window is a complete type
    ~PluginWindows();

    /** Opens (or brings forward) the plugin's editor. Returns false if it has none. */
    bool open (te::Plugin&);

    /** Closes windows whose plugin was removed or deleted, or frozen into its track (daw/Freeze)
        (call after every change to the song). */
    void closeOrphans();

    void closeAll();

    /** Whether a plugin of this track has its window open. */
    bool anyOpenOn (const te::Track&) const;

    /** An edit was made in the window of a plugin that runs inside Label (message thread). Those
        in helpers say so themselves (isolation::setEditListener). */
    std::function<void()> onEdit;

    /** A key pressed in such a window that the plugin left alone (isolation::setKeyListener for helpers'). */
    std::function<void (const juce::KeyPress&)> onKey;

private:
    struct Window;
    std::vector<std::unique_ptr<Window>> windows;
};

} // namespace label
