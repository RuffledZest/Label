#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace label
{

class DawEngine;
class TestTone;

/** The only way the React UI talks to the engine.

    Wire format (mirrored in ui/src/bridge/protocol.ts — keep the two in sync):
      - Commands in:  JS calls the native function "label_invoke" with
                      { type: string, ...fields } and awaits a reply object.
      - Events out:   C++ emits named events ("label.meter", ...) that the
                      UI subscribes to.

    Everything here runs on the message (UI) thread. The audio thread is never
    touched directly; values cross over via atomics owned by the DSP classes.
*/
class Bridge final : private juce::Timer
{
public:
    Bridge (DawEngine&, TestTone&);
    ~Bridge() override;

    /** Adds Label's native function to the WebView options. */
    juce::WebBrowserComponent::Options addTo (juce::WebBrowserComponent::Options) ;

    /** Call once the WebView exists; events are emitted to it from then on. */
    void attach (juce::WebBrowserComponent& browser);

    /** Called when the UI reports that its first render is done. */
    std::function<void()> onUiReady;

private:
    juce::var handle (const juce::var& command);
    void timerCallback() override;

    DawEngine& daw;
    TestTone& tone;
    juce::WebBrowserComponent* webView = nullptr;
    float lastSentPeak = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Bridge)
};

} // namespace label
