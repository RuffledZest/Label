#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include "bridge/Bridge.h"
#include "bridge/EmbeddedUI.h"
#include "dsp/TestTone.h"

namespace label
{

/** Fills the main window with the WebView that hosts the React UI, and owns
    the audio device for now (M1 hands that job to Tracktion Engine). */
class MainComponent final : public juce::Component
{
public:
    MainComponent();
    ~MainComponent() override;

    void resized() override;

private:
    // C++ destroys members bottom-to-top, so the WebView (which calls into the
    // bridge) goes first and the audio device (which calls into the tone) last.
    juce::AudioDeviceManager deviceManager;
    TestTone tone;
    EmbeddedUI embeddedUI;
    Bridge bridge { deviceManager, tone };
    std::unique_ptr<juce::WebBrowserComponent> webView;

    /** Launch without a white flash. Two things paint white while WebView2 starts:
        JUCE's placeholder for the browser, and Chromium's first frame. So the WebView
        stays hidden behind a solid cover until the UI says it has rendered. */
    struct StartupCover final : juce::Component
    {
        StartupCover();
        void paint (juce::Graphics&) override;
    };

    StartupCover startupCover;
    void revealWebView();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace label
