#include "daw/PluginWindows.h"
#include "daw/Freeze.h"
#include "isolation/IsolatedPlugin.h"

namespace label
{

struct PluginWindows::Window final : juce::DocumentWindow,
                                    private te::SelectableListener,
                                    private juce::AudioProcessorListener,
                                    private juce::AsyncUpdater
{
    Window (te::ExternalPlugin& p, juce::AudioProcessorEditor* editor, std::function<void (Window*)> onClose, std::function<void()> onEdit)
        : DocumentWindow (p.getName(), juce::Colour (0xff141417), DocumentWindow::closeButton),
          plugin (&p), closeCallback (std::move (onClose)), editCallback (std::move (onEdit))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
        setAlwaysOnTop (true); // stays above the main window, like plugin windows in other DAWs
        setVisible (true);
        p.addSelectableListener (this);
        if (auto* instance = p.getAudioPluginInstance())
            instance->addListener (this);
    }

    ~Window() override
    {
        if (auto* p = dynamic_cast<te::ExternalPlugin*> (plugin.get()))
        {
            p->removeSelectableListener (this);
            if (auto* instance = p->getAudioPluginInstance())
                instance->removeListener (this);
        }
        cancelPendingUpdate();
    }

    // What the user did in it (any thread). Not every value that moves: automation moves them too.
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { triggerAsyncUpdate(); }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
    {
        if (details.nonParameterStateChanged || details.programChanged)
            triggerAsyncUpdate();
    }

    void handleAsyncUpdate() override
    {
        if (editCallback != nullptr)
            editCallback();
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
    std::function<void()> editCallback;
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
    }, [this] { if (onEdit != nullptr) onEdit(); }));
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
