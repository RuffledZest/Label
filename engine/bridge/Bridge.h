#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace label
{

class DawEngine;
class Session;

/** The only way the React UI talks to the engine.

    Wire format (mirrored in ui/src/bridge/protocol.ts — keep the two in sync):
      - Commands in:  JS calls the native function "label_invoke" with
                      { type: string, ...fields } and awaits a reply object.
                      Replies may arrive later (e.g. after a file dialog).
      - Events out:   C++ emits named events ("project.state", "transport.tick", ...).
      - Drops in:     JS posts "label.drop" with the dropped File objects attached;
                      the JUCE patch in patches/juce adds their paths.

    Everything here runs on the message (UI) thread.
*/
class Bridge final : private juce::Timer
{
public:
    explicit Bridge (DawEngine&);
    ~Bridge() override;

    void setSession (Session*);

    /** Adds Label's native function and event listeners to the WebView options. */
    juce::WebBrowserComponent::Options addTo (juce::WebBrowserComponent::Options);

    /** Call once the WebView exists; events are emitted to it from then on. */
    void attach (juce::WebBrowserComponent& browser);

    void emit (const juce::Identifier& event, const juce::var& payload);

    /** The same, for a payload that is already JSON text (the song's state): sent as it is,
        escaped in one pass (bridge/EventScript.h). The page gets the same object as from emit. */
    void emitJson (const juce::Identifier& event, const juce::String& json);

    /** Called when the UI reports that its first render is done. */
    std::function<void()> onUiReady;

    bool isUiReady() const noexcept     { return uiReady; }

private:
    void handle (const juce::var& command, std::function<void (juce::var)> reply);
    void timerCallback() override;

    DawEngine& daw;
    Session* session = nullptr;
    juce::WebBrowserComponent* webView = nullptr;
    bool uiReady = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Bridge)
};

} // namespace label
