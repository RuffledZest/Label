#include "app/MainComponent.h"
#include "app/NativeWindow.h"
#include "app/Theme.h"
#include "daw/AppFolders.h"

namespace label
{

namespace
{
    juce::File webViewDataFolder()
    {
        return localDataFolder().getChildFile ("WebView");
    }
}

MainComponent::MainComponent()
{
    bridge.setSession (&session);
    session.onQuitConfirmed = [this]
    {
        session.prepareToQuit (false);
        juce::JUCEApplication::getInstance()->quit();
    };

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
                       .withResourceProvider ([this] (const juce::String& url)
                                              {
                                                  if (auto resource = session.getResource (url))
                                                      return resource;

                                                  return embeddedUI.get (url);
                                              }
                                             #if defined (LABEL_UI_DEV_SERVER_URL)
                                              , juce::String (LABEL_UI_DEV_SERVER_URL) // the Vite page fetches peaks cross-origin
                                             #endif
                                              );

   #if JUCE_DEBUG
    // End-to-end tests (tests/e2e): a debug build started with LABEL_TEST_DRIVER=ws://127.0.0.1:<port>
    // tells the page where the test runner listens, and the page connects out to it
    // (ui/src/testing/testDriver.ts). WebKitGTK on Linux has no DevTools port like WebView2's.
    // Release builds never do this.
    if (const auto driver = juce::SystemStats::getEnvironmentVariable ("LABEL_TEST_DRIVER", {}); driver.startsWith ("ws://127.0.0.1:"))
        options = options.withUserScript ("window.__LABEL_TEST_DRIVER__ = " + juce::JSON::toString (driver) + ";");
   #endif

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
    bridge.setSession (nullptr);
}

void MainComponent::openFromCommandLine (const juce::String& commandLine)
{
    for (auto arg : juce::StringArray::fromTokens (commandLine, true))
    {
        arg = arg.unquoted().trim();

        if (juce::File::isAbsolutePath (arg) && Session::songBundleFor (juce::File (arg)) != juce::File())
            return session.requestOpen (juce::File (arg));
    }
}

bool MainComponent::requestQuit()
{
    if (! session.hasUnsavedChanges())
    {
        session.prepareToQuit (false);
        return true;
    }

    // No working UI to ask with: keep the work in the recovery file and quit.
    if (! bridge.isUiReady())
    {
        session.prepareToQuit (true);
        return true;
    }

    bridge.emit ("app.quitRequested", juce::var (new juce::DynamicObject()));
    return false;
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
