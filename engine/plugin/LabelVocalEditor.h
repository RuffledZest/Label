#pragma once

#include "bridge/EmbeddedUI.h"
#include "plugin/PluginBridge.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>

namespace label::plugin
{

class LabelVocalProcessor;

/**
    Label Vocal's window (M7 step 4): Label's own UI in a WebView, in its "plugin" mode, which
    shows only the Vocal Editor (ui/src/plugin). The UI is built into the plugin, as into Label
    (EmbeddedUI), and talks to the plugin through PluginBridge.

    The WebView exists only while the window is open (hosts delete a plugin's editor when its
    window closes), so closed Label Vocals cost no browser memory. It keeps its data in Label's
    local folder (PluginWebView), never next to the host's program, which may not be writable.

    The window can be resized; its size is kept with the host's project.
*/
class LabelVocalEditor final : public juce::AudioProcessorEditor
{
public:
    explicit LabelVocalEditor (LabelVocalProcessor&);
    ~LabelVocalEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int defaultWidth = 1100, defaultHeight = 680;

private:
    void reveal();

    LabelVocalProcessor& vocal;
    EmbeddedUI embeddedUI;
    PluginBridge bridge;
    std::unique_ptr<juce::WebBrowserComponent> webView;
    juce::String problem;   // why the UI can't show (no WebView2), drawn instead
    bool constructed = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabelVocalEditor)
};

} // namespace label::plugin
