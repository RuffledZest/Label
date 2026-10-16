#include "app/MainComponent.h"
#include "app/NativeWindow.h"
#include "app/Theme.h"

namespace label
{

namespace
{
    juce::File webViewDataFolder()
    {
        return juce::File::getSpecialLocation (juce::File::windowsLocalAppData)
                   .getChildFile (LABEL_PRODUCT_NAME)
                   .getChildFile ("WebView");
    }
}

MainComponent::MainComponent()
{
    // Audio: no inputs yet, stereo out. On Windows "Windows Audio" is WASAPI (shared mode).
    deviceManager.initialiseWithDefaultDevices (0, 2);
   #if JUCE_WINDOWS
    deviceManager.setCurrentAudioDeviceType ("Windows Audio", true);
   #endif
    deviceManager.addAudioCallback (&tone);

    using Options = juce::WebBrowserComponent::Options;

    // Both are needed: the first covers WebView2's very first paint, the second its later default.
    native::setWebViewStartupBackground (theme::surface0);

    auto options = Options{}
                       .withBackend (Options::Backend::webview2)
                       .withWinWebView2Options (Options::WinWebView2{}
                                                    .withUserDataFolder (webViewDataFolder())
                                                    .withBackgroundColour (theme::surface0)
                                                    .withStatusBarDisabled())
                       .withNativeIntegrationEnabled()
                       .withKeepPageLoadedWhenBrowserIsHidden()
                       .withResourceProvider ([this] (const juce::String& url) { return embeddedUI.get (url); });

    webView = std::make_unique<juce::WebBrowserComponent> (bridge.addTo (options));
    bridge.attach (*webView);
    bridge.onUiReady = [this] { revealWebView(); };
    addChildComponent (*webView); // hidden; JUCE still creates and loads the browser
    addAndMakeVisible (startupCover);

    // Never leave the window blank if the UI fails to load or report in.
    juce::Timer::callAfterDelay (3000, [safe = juce::Component::SafePointer (this)]
    {
        if (safe != nullptr)
            safe->revealWebView();
    });

   #if defined (LABEL_UI_DEV_SERVER_URL)
    webView->goToURL (LABEL_UI_DEV_SERVER_URL);
   #else
    webView->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
   #endif

    setSize (1280, 800);
}

MainComponent::~MainComponent()
{
    deviceManager.removeAudioCallback (&tone);
    deviceManager.closeAudioDevice();
}

void MainComponent::resized()
{
    webView->setBounds (getLocalBounds());
    startupCover.setBounds (getLocalBounds());
}

void MainComponent::revealWebView()
{
    if (webView->isVisible())
        return;

    webView->setVisible (true);
    startupCover.setVisible (false);
}

MainComponent::StartupCover::StartupCover()
{
    setOpaque (true);
    setInterceptsMouseClicks (false, false);
}

void MainComponent::StartupCover::paint (juce::Graphics& g)
{
    g.fillAll (theme::surface0);
}

} // namespace label
