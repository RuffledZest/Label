#include "app/MainComponent.h"

namespace label
{

namespace
{
    // Matches --surface-0 in ui/src/styles.css so the window never flashes white while the page loads.
    const juce::Colour windowBackground { 0xff0c0c0e };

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

    auto options = Options{}
                       .withBackend (Options::Backend::webview2)
                       .withWinWebView2Options (Options::WinWebView2{}
                                                    .withUserDataFolder (webViewDataFolder())
                                                    .withBackgroundColour (windowBackground)
                                                    .withStatusBarDisabled())
                       .withNativeIntegrationEnabled()
                       .withKeepPageLoadedWhenBrowserIsHidden()
                       .withResourceProvider ([this] (const juce::String& url) { return embeddedUI.get (url); });

    webView = std::make_unique<juce::WebBrowserComponent> (bridge.addTo (options));
    bridge.attach (*webView);
    addAndMakeVisible (*webView);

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
}

} // namespace label
