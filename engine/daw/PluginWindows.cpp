#include "daw/PluginWindows.h"
#include "daw/Freeze.h"
#include "isolation/IsolatedPlugin.h"

namespace label
{

struct PluginWindows::Window final : juce::DocumentWindow,
                                    private te::SelectableListener
{
    Window (te::ExternalPlugin& p, juce::AudioProcessorEditor* editor, std::function<void (Window*)> onClose)
        : DocumentWindow (p.getName(), juce::Colour (0xff141417), DocumentWindow::closeButton),
          plugin (&p), closeCallback (std::move (onClose))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
        setAlwaysOnTop (true); // stays above the main window, like plugin windows in other DAWs
        setVisible (true);
        p.addSelectableListener (this);
    }

    ~Window() override
    {
        if (auto* p = plugin.get())
            p->removeSelectableListener (this);
    }

    void selectableObjectChanged (te::Selectable*) override {}

    // The plugin is being deleted (removed, track deleted, undo, another song opened):
    // its editor must go now, while the plugin instance still exists.
    void selectableObjectAboutToBeDeleted (te::Selectable*) override
    {
        clearContentComponent();
        setVisible (false);
        closeButtonPressed(); // removes this window asynchronously
    }

    void closeButtonPressed() override
    {
        // Deferred: closing deletes this window.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Window> (this), cb = closeCallback]
        {
            if (safe != nullptr)
                cb (safe.getComponent());
        });
    }

    juce::WeakReference<te::Selectable> plugin;
    std::function<void (Window*)> closeCallback;
};

PluginWindows::PluginWindows() = default;

PluginWindows::~PluginWindows()
{
    closeAll();
}

bool PluginWindows::open (te::Plugin& plugin)
{
    auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin);
    auto* instance = external != nullptr ? external->getAudioPluginInstance() : nullptr;

    if (instance == nullptr || ! instance->hasEditor())
        return false;

    if (auto* isolated = dynamic_cast<isolation::IsolatedPlugin*> (instance))
        return isolated->showEditor();

    for (auto& w : windows)
    {
        if (w->plugin.get() == &plugin)
        {
            w->toFront (true);
            return true;
        }
    }

    auto* editor = instance->createEditorIfNeeded();

    if (editor == nullptr)
        return false;

    windows.push_back (std::make_unique<Window> (*external, editor, [this] (Window* closing)
    {
        std::erase_if (windows, [closing] (const auto& w) { return w.get() == closing; });
    }));
    return true;
}

void PluginWindows::closeOrphans()
{
    // A removed plugin usually stays alive (Tracktion keeps it for undo), so "deleted" is not
    // enough: a plugin whose state is no longer attached to the song has been removed too.
    std::erase_if (windows, [] (const auto& w)
    {
        auto* p = dynamic_cast<te::Plugin*> (w->plugin.get());
        // A frozen plugin (daw/Freeze) can't be changed until its track is unfrozen.
        return p == nullptr || ! p->state.getParent().isValid() || freeze::isFrozen (*p);
    });
}

void PluginWindows::closeAll()
{
    windows.clear();
}

} // namespace label
