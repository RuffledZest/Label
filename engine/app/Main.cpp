#include <juce_gui_extra/juce_gui_extra.h>

#include "app/MainComponent.h"
#include "app/NativeWindow.h"
#include "app/SingleInstance.h"
#include "app/Theme.h"
#include "daw/AppFolders.h"

#if JUCE_LINUX
 #include <sys/prctl.h>
#endif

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
   #if JUCE_LINUX || JUCE_BSD
    // JUCE can't pass the command line on to the running app on Linux: SingleInstance does.
    bool moreThanOneInstanceAllowed() override             { return true; }
   #else
    bool moreThanOneInstanceAllowed() override             { return false; }
   #endif

    void initialise (const juce::String& commandLine) override
    {
       #if JUCE_LINUX
        // Started from an AppImage the process is called "AppRun"; name it so ps, pkill and
        // system monitors find it.
        prctl (PR_SET_NAME, LABEL_PRODUCT_NAME, 0, 0, 0);
       #endif

       #if JUCE_LINUX || JUCE_BSD
        singleInstance = std::make_unique<SingleInstance> ([this] (const juce::String& line) { anotherInstanceStarted (line); });

        if (singleInstance->handOff (commandLine))
        {
            // Say so: otherwise a second launch looks like nothing happened.
            juce::Logger::writeToLog (LABEL_PRODUCT_NAME " is already running, so this start was handed to it "
                                      "(its window comes to the front). To start afresh, close that one first.");
            singleInstance = nullptr;
            quit(); // the running Label opens it
            return;
        }
       #endif

        juce::Logger::writeToLog (LABEL_PRODUCT_NAME " " LABEL_PRODUCT_VERSION " starting on "
                                  + juce::SystemStats::getOperatingSystemName());

        // If Label ever crashes, leave a note saying where (Crashes\<time>.txt in Label's data
        // folder), so the owner can send it in. Unsaved work is covered by crash recovery.
        juce::SystemStats::setApplicationCrashHandler ([] (void*)
        {
            const auto folder = localDataFolder().getChildFile ("Crashes");
            folder.createDirectory();
            folder.getChildFile (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + ".txt")
                  .replaceWithText (juce::String (LABEL_PRODUCT_NAME " " LABEL_PRODUCT_VERSION " crashed.\n\n")
                                    + juce::SystemStats::getStackBacktrace());
        });

        mainWindow = std::make_unique<MainWindow> (getApplicationName());

        if (auto* content = getContent())
            content->openFromCommandLine (commandLine);
    }

    /** Label is single-instance: opening a song while it runs comes here. */
    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        if (mainWindow == nullptr)
            return;

        if (mainWindow->isMinimised())
            mainWindow->setMinimised (false);

        mainWindow->toFront (true);

        if (auto* content = getContent())
            content->openFromCommandLine (commandLine);
    }
    void shutdown() override
    {
        // Hide first: tearing down the WebView while the window is on screen
        // exposes JUCE's white placeholder for a frame or two.
        if (mainWindow != nullptr)
            mainWindow->setVisible (false);

        mainWindow = nullptr;
       #if JUCE_LINUX || JUCE_BSD
        singleInstance = nullptr;
       #endif
    }
    void systemRequestedQuit() override
    {
        auto* content = getContent();

        if (content == nullptr || content->requestQuit())
            quit();
    }

private:
    MainComponent* getContent() const
    {
        return mainWindow != nullptr ? dynamic_cast<MainComponent*> (mainWindow->getContentComponent()) : nullptr;
    }

    std::unique_ptr<MainWindow> mainWindow;
   #if JUCE_LINUX || JUCE_BSD
    std::unique_ptr<SingleInstance> singleInstance;
   #endif
};

} // namespace label

START_JUCE_APPLICATION (label::Application)
