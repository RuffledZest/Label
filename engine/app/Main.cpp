#include <juce_gui_extra/juce_gui_extra.h>

#include "app/MainComponent.h"
#include "app/NativeWindow.h"
#include "app/Theme.h"

namespace label
{

class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow (const juce::String& name)
        : DocumentWindow (name, theme::surface0, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new MainComponent(), true);
        setResizable (true, true);
        setResizeLimits (960, 600, 10000, 10000);
        centreWithSize (getWidth(), getHeight());

        // Create the native window hidden, colour its title bar, then show it,
        // so it never appears with the default light title bar.
        addToDesktop();
        native::setTitleBarColours (*this, theme::surface1, theme::text);
        setVisible (true);
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

class Application final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return LABEL_PRODUCT_NAME; }
    const juce::String getApplicationVersion() override    { return LABEL_PRODUCT_VERSION; }
    bool moreThanOneInstanceAllowed() override             { return false; }

    void initialise (const juce::String&) override         { mainWindow = std::make_unique<MainWindow> (getApplicationName()); }
    void shutdown() override
    {
        // Hide first: tearing down the WebView while the window is on screen
        // exposes JUCE's white placeholder for a frame or two.
        if (mainWindow != nullptr)
            mainWindow->setVisible (false);

        mainWindow = nullptr;
    }
    void systemRequestedQuit() override
    {
        auto* content = mainWindow != nullptr ? dynamic_cast<MainComponent*> (mainWindow->getContentComponent()) : nullptr;

        if (content == nullptr || content->requestQuit())
            quit();
    }

private:
    std::unique_ptr<MainWindow> mainWindow;
};

} // namespace label

START_JUCE_APPLICATION (label::Application)
