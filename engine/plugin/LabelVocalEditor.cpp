#include "plugin/LabelVocalEditor.h"
#include "plugin/LabelVocalProcessor.h"
#include "app/Theme.h"
#include "daw/AppFolders.h"
#include <cstdlib>

namespace label::plugin
{

namespace
{
    using Options = juce::WebBrowserComponent::Options;

    Options webViewOptions()
    {
        return Options{}
           #if JUCE_WINDOWS
            // Only here: elsewhere JUCE has one web view (WKWebView, WebKitGTK), and
            // areOptionsSupported refuses any other by name.
            .withBackend (Options::Backend::webview2)
           #endif
            .withWinWebView2Options (Options::WinWebView2{}
                                         // Its own folder: WebView2 shares a folder only between
                                         // programs that open it with the same settings, and Label may
                                         // be running too.
                                         .withUserDataFolder (localDataFolder().getChildFile ("PluginWebView"))
                                         .withBackgroundColour (theme::surface0)
                                         .withStatusBarDisabled())
            .withNativeIntegrationEnabled()
            .withKeepPageLoadedWhenBrowserIsHidden();
    }
}

LabelVocalEditor::LabelVocalEditor (LabelVocalProcessor& p)
    : AudioProcessorEditor (p), vocal (p), bridge (p)
{
    // The saved size first: setting the limits resizes the (still empty) editor, and every resize
    // after construction is kept as the window's size.
    const auto saved = vocal.getWindowSize();
    setOpaque (true);
    setResizable (true, true);
    setResizeLimits (640, 420, 4096, 3072);
    setSize (saved.x > 0 ? saved.x : defaultWidth, saved.y > 0 ? saved.y : defaultHeight);

   #if JUCE_DEBUG && JUCE_WINDOWS
    // End-to-end tests (tests/e2e/plugin-editor-test.mjs) reach this window's page through
    // WebView2's DevTools port. Label's own window may hold the port the tests gave Label (a
    // helper inherits Label's environment), so the plugin is given its own. Debug builds only.
    if (const auto port = juce::SystemStats::getEnvironmentVariable ("LABEL_PLUGIN_CDP_PORT", {}); port.containsOnly ("0123456789") && port.isNotEmpty())
        _putenv_s ("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", ("--remote-debugging-port=" + port).toRawUTF8());
   #endif

    auto options = bridge.addTo (webViewOptions())
                       .withResourceProvider ([this] (const juce::String& url)
                                              {
                                                  if (auto resource = bridge.getResource (url))
                                                      return resource;

                                                  return embeddedUI.get (url);
                                              });

    if (! juce::WebBrowserComponent::areOptionsSupported (options))
    {
        problem = "Label Vocal's editor needs Microsoft Edge WebView2, which this computer doesn't have.\n\n"
                  "Install the \"WebView2 Runtime\" from Microsoft's website, then open this window again.";
        return;
    }

    webView = std::make_unique<juce::WebBrowserComponent> (options);
    bridge.attach (*webView);
    bridge.onUiReady = [this] { reveal(); };
    addChildComponent (*webView); // hidden until the UI has drawn (no white flash); JUCE still loads it

    // Never leave the window blank if the UI fails to report in.
    juce::Timer::callAfterDelay (3000, [safe = juce::Component::SafePointer (this)]
    {
        if (safe != nullptr)
            safe->reveal();
    });

    webView->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
    constructed = true;
    resized();
}

LabelVocalEditor::~LabelVocalEditor()
{
    bridge.onUiReady = nullptr;
}

void LabelVocalEditor::reveal()
{
    if (webView != nullptr && ! webView->isVisible())
        webView->setVisible (true);
}

void LabelVocalEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::surface0);

    if (problem.isNotEmpty())
    {
        g.setColour (theme::text);
        g.setFont (15.0f);
        g.drawFittedText (problem, getLocalBounds().reduced (48), juce::Justification::centred, 8);
    }
}

void LabelVocalEditor::resized()
{
    if (webView != nullptr)
        webView->setBounds (getLocalBounds());

    // Only sizes the user (or host) chose, not the ones construction goes through.
    if (constructed)
        vocal.setWindowSize ({ getWidth(), getHeight() });
}

} // namespace label::plugin
