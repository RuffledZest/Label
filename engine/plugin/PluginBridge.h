#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include <optional>

namespace label::plugin
{

class LabelVocalProcessor;

/**
    The plugin window's side of the bridge: how Label's React UI, in its "plugin" mode, talks to one
    Label Vocal (M7 step 4). The same wire format as Label's own bridge (engine/bridge/Bridge.h,
    ui/src/bridge/client.ts unchanged), but the commands edit the plugin's part instead of a
    Tracktion song, so it needs no DAW engine.

    Commands it answers (ui/src/bridge/protocol.ts): ui.ready, plugin.state, clip.setNotes,
    clip.setCurve, clip.setLyrics, track.audition, vocal.setVoice, vocal.setSpeaker, vocal.setLanguage,
    vocal.setExpression, vocal.setVocodersFolder, vocal.vocodersFolder, vocal.importMidi, vocal.sounds,
    edit.undo, edit.redo. The track and clip ids the editor sends are ignored: a plugin has one part.

    Events: "plugin.state" (the part, the voice and rendering, whenever they change),
    "transport.tick" (the host's playhead, ~30 times a second while it moves), "app.notice".
    Resources: /vocal/part/<generation>.bin, the rendered view (TrackRenderer::getView).

    Message thread only.
*/
class PluginBridge final : private juce::Timer
{
public:
    explicit PluginBridge (LabelVocalProcessor&);
    ~PluginBridge() override;

    /** Adds the native function and event listeners to the WebView's options. */
    juce::WebBrowserComponent::Options addTo (juce::WebBrowserComponent::Options);

    /** Call once the WebView exists; events go to it from then on. */
    void attach (juce::WebBrowserComponent&);

    /** The rendered view the Vocal Editor draws, or nothing for other paths. */
    std::optional<juce::WebBrowserComponent::Resource> getResource (const juce::String& path);

    /** Called when the UI reports its first render is done. */
    std::function<void()> onUiReady;
    bool isUiReady() const noexcept                 { return uiReady; }

    /** One command from the UI; `reply` is called exactly once, maybe later (a file dialog). */
    void handle (const juce::var& command, std::function<void (juce::var)> reply);

    /** Everything the plugin's editor shows (the "plugin.state" payload). */
    juce::var describe() const;

    /** Every event emitted, also when no WebView is attached (for tests). */
    std::function<void (const juce::Identifier&, const juce::var&)> onEmit;

private:
    void emit (const juce::Identifier& event, const juce::var& payload);
    void stateChanged();
    void timerCallback() override;
    void handleDrop (const juce::var& payload);
    void chooseVoice (std::function<void (juce::var)> reply);
    void chooseVocodersFolder (std::function<void (juce::var)> reply);
    void chooseMidi (std::function<void (juce::var)> reply);
    juce::var setVoice (const juce::File&);
    juce::var importMidi (const juce::File&);
    juce::var describeVoice() const;

    LabelVocalProcessor& vocal;
    juce::WebBrowserComponent* webView = nullptr;
    bool uiReady = false;
    std::unique_ptr<juce::FileChooser> chooser;

    // What the last state and tick said, to send them only when something changed.
    juce::String lastStatus;
    double lastSeconds = -1;
    bool lastPlaying = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (PluginBridge)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginBridge)
};

} // namespace label::plugin
