#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "bridge/Bridge.h"
#include "bridge/EmbeddedUI.h"
#include "daw/DawEngine.h"
#include "daw/Session.h"

namespace label
{

/** Fills the main window with the WebView that hosts the React UI, and owns
    the engine behind it. */
class MainComponent final : public juce::Component
{
public:
    MainComponent();
    ~MainComponent() override;

    void resized() override;

    /** Gives the page the keyboard, where it had it before: the element last used in it keeps it. */
    void focusPage();

    /** Returns true if the app can quit now. Otherwise the UI is asking the user
        about unsaved work and will confirm the quit itself. */
    bool requestQuit();

    /** Quitting without asking (Ctrl+C in a terminal, or the system ending Label): unsaved
        changes go to the recovery file, offered back at the next start. */
    void prepareToQuitWithoutAsking();

    /** Opens a song named on the command line (e.g. "Label.exe "C:\Songs\My Song.label""). */
    void openFromCommandLine (const juce::String& commandLine);

private:
    /** Draws the window at the user's size (daw/UiSize.h), or as near it as the window has room
        for. Returns that size in percent. */
    int applyUiSize();
    int uiSizeShown = 100;

    // C++ destroys members bottom-to-top: the WebView (which calls into the
    // bridge and session) goes first, the audio engine last.
    DawEngine daw;
    EmbeddedUI embeddedUI;
    Bridge bridge { daw };
    Session session { daw,
                      [this] (const juce::Identifier& event, const juce::var& payload) { bridge.emit (event, payload); },
                      [this] (const juce::Identifier& event, const juce::String& json) { bridge.emitJson (event, json); } };
    std::unique_ptr<juce::WebBrowserComponent> webView;

    /** Launch without a white flash. Two things paint white while WebView2 starts:
        JUCE's placeholder for the browser, and Chromium's first frame. So the WebView
        stays hidden behind a solid cover until the UI says it has rendered. */
    struct StartupCover final : juce::Component
    {
        StartupCover();
        void paint (juce::Graphics&) override;

        /** Shown instead of the UI when the web view can't run (e.g. WebKitGTK missing on Linux). */
        juce::String problem;
    };

    StartupCover startupCover;
    void revealWebView();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace label
