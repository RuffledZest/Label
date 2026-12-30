#include "app/MainComponent.h"
#include "app/DarkWebView.h"
#include "app/NativeWindow.h"
#include "app/Theme.h"
#include "daw/AppFolders.h"
#include "daw/Log.h"
#include "daw/UiSize.h"

#if JUCE_LINUX
 #include <dlfcn.h>
#endif

namespace label
{

namespace
{
    juce::File webViewDataFolder()
    {
        return localDataFolder().getChildFile ("WebView");
    }

    /** Why the web view can't run on this computer, or empty if it can. On Linux JUCE draws the
        UI with WebKitGTK, loaded at run time; when a library is missing JUCE leaves the window
        white and says nothing. The names are the ones JUCE opens (patches/juce/0003). */
    juce::String webViewProblem()
    {
       #if JUCE_LINUX
        const auto loads = [] (const char* name)
        {
            // RTLD_NODELETE: JUCE opens the same libraries right after; never unload GTK.
            if (auto* handle = dlopen (name, RTLD_LAZY | RTLD_LOCAL | RTLD_NODELETE))
            {
                dlclose (handle);
                return true;
            }

            return false;
        };

        juce::StringArray missing;

        for (auto* name : { "libgtk-3.so.0", "libglib-2.0.so.0" })
            if (! loads (name))
                missing.add (name);

        const auto webkit41 = loads ("libwebkit2gtk-4.1.so.0") && loads ("libjavascriptcoregtk-4.1.so.0") && loads ("libsoup-3.0.so.0");
        const auto webkit40 = ! webkit41 && loads ("libwebkit2gtk-4.0.so.37") && loads ("libjavascriptcoregtk-4.0.so.18") && loads ("libsoup-2.4.so.1");

        if (! webkit41 && ! webkit40)
            missing.add ("WebKitGTK 4.1 (libwebkit2gtk-4.1.so.0)");

        if (! missing.isEmpty())
            return LABEL_PRODUCT_NAME " can't show its window: it needs " + missing.joinIntoString (", ")
                   + ", which this computer doesn't have.\n\n"
                     "Install it, then start " LABEL_PRODUCT_NAME " again:\n"
                     "Ubuntu, Mint, Debian:  sudo apt install libwebkit2gtk-4.1-0\n"
                     "Fedora:  sudo dnf install webkit2gtk4.1\n"
                     "Arch:  sudo pacman -S webkit2gtk-4.1";
       #endif

        return {};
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

    session.onUiSize = [this] { return applyUiSize(); };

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

    webView = std::make_unique<DarkWebView> (bridge.addTo (options));
    bridge.attach (*webView);
    bridge.onUiReady = [this]
    {
        logLine ("window loaded");
        revealWebView();
    };
    webView->setWantsKeyboardFocus (true); // JUCE leaves this off, and focusPage would do nothing
    addChildComponent (*webView); // hidden; JUCE still creates and loads the browser
    addAndMakeVisible (startupCover);

    // A web view that can't run would leave the window white: say why, in the window and the log.
    startupCover.problem = webViewProblem();

    if (startupCover.problem.isNotEmpty())
        logLine (startupCover.problem.replace (":\n", ": ").replace ("\n\n", " ").replace ("\n", "; "));

    // Never leave the window blank if the UI fails to load or report in.
    juce::Timer::callAfterDelay (3000, [safe = juce::Component::SafePointer (this)]
    {
        if (safe != nullptr)
            safe->revealWebView();
    });

    juce::Timer::callAfterDelay (15000, [safe = juce::Component::SafePointer (this)]
    {
        if (safe != nullptr && ! safe->bridge.isUiReady())
            logLine ("the window still hasn't loaded after 15 s");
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

        if (juce::File::isAbsolutePath (arg) && Session::isSong (juce::File (arg)))
            return session.requestOpen (juce::File (arg));
    }
}

void MainComponent::prepareToQuitWithoutAsking()
{
    session.prepareToQuit (true);
}

bool MainComponent::requestQuit()
{
    if (! session.wouldLoseWork())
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

void MainComponent::focusPage()
{
    // Hidden until the page has loaded: it can't take the keyboard yet.
    if (webView->isShowing())
        webView->grabKeyboardFocus();
}

void MainComponent::resized()
{
    webView->setBounds (getLocalBounds());
    startupCover.setBounds (getLocalBounds());
    applyUiSize();
}

int MainComponent::applyUiSize()
{
    const auto shown = uisize::shown (session.uiSize, getWidth(), getHeight());

    if (std::exchange (uiSizeShown, shown) != shown)
        webView->setZoomFactor (shown / 100.0);

    return shown;
}

void MainComponent::revealWebView()
{
    if (webView->isVisible() || startupCover.problem.isNotEmpty())
        return;

    webView->setVisible (true);
    startupCover.setVisible (false);

    // The window had the keyboard before the page could take it.
    if (auto* window = getTopLevelComponent(); window->hasKeyboardFocus (true) && native::isInFront (*window))
        focusPage();
}

MainComponent::StartupCover::StartupCover()
{
    setOpaque (true);
    setInterceptsMouseClicks (false, false);
}

void MainComponent::StartupCover::paint (juce::Graphics& g)
{
    g.fillAll (theme::surface0);

    if (problem.isNotEmpty())
    {
        g.setColour (theme::text);
        g.setFont (juce::FontOptions (16.0f));
        g.drawFittedText (problem, getLocalBounds().reduced (48).withSizeKeepingCentre (std::min (640, getWidth() - 96), 240),
                          juce::Justification::centredLeft, 12);
        return;
    }

    // Label's mark (ui/src/components/Mark.tsx), so a slow first start doesn't look like a dead window.
    const auto unit = 56.0f / 144.0f;
    const auto corner = getLocalBounds().toFloat().getCentre().translated (-62.0f * unit, -72.0f * unit);
    const auto bar = [&] (float x, float y, float w, float h, juce::Colour colour)
    {
        g.setColour (colour);
        g.fillRoundedRectangle (corner.x + x * unit, corner.y + y * unit, w * unit, h * unit, 13.0f * unit);
    };
    bar (0.0f, 0.0f, 42.0f, 144.0f, juce::Colour (0xfff3f0e9));
    bar (52.0f, 102.0f, 72.0f, 42.0f, juce::Colour (0xffe8b04a));
}

} // namespace label
