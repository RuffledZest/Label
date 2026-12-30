#include <juce_gui_extra/juce_gui_extra.h>

#include "app/FullSpeed.h"
#include "app/MainComponent.h"
#include "app/NativeWindow.h"
#include "app/SingleInstance.h"
#include "app/Theme.h"
#include "crash/CrashNote.h"
#include "daw/AppFolders.h"
#include "daw/Log.h"
#include "isolation/IsolatedPlugin.h"

#if JUCE_LINUX || JUCE_BSD
 #include <csignal>
 #if JUCE_LINUX
  #include <sys/prctl.h>
 #endif
#endif

namespace label
{

#if JUCE_LINUX || JUCE_BSD
namespace
{
    // Set by Ctrl+C (SIGINT) or the system's request to end (SIGTERM); a signal handler may only
    // set a flag, so a timer on the message thread acts on it.
    volatile std::sig_atomic_t quitSignal = 0;

    extern "C" void onQuitSignal (int sig) { quitSignal = sig; }
}
#endif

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
        isolation::setMainWindow (getWindowHandle()); // plugins' windows stay above it
        native::setTitleBarColours (*this, theme::surface1, theme::text);
        setVisible (true);
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

    /** Switched to with Alt+Tab or the taskbar: Windows gives the keyboard to this window, not to the page
        in it, so Space and every other key did nothing until a click in the page. */
    void focusGained (FocusChangeType) override
    {
        // Once Windows is done bringing the window forward: a change of focus on the way can be lost.
        juce::MessageManager::callAsync ([window = SafePointer<MainWindow> (this)]
        {
            if (window != nullptr && window->hasKeyboardFocus (false))
                if (auto* content = dynamic_cast<MainComponent*> (window->getContentComponent()))
                    content->focusPage();
        });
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
        fullspeed::ask();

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

       #if JUCE_LINUX || JUCE_BSD
        // JUCE quits at once on Ctrl+C, skipping Label's own quit (and SIGTERM ended the process
        // outright). Both now keep unsaved changes for recovery and close Label properly.
        std::signal (SIGINT, onQuitSignal);
        std::signal (SIGTERM, onQuitSignal);
        signalWatch.startTimer (200);
       #endif

        // If Label ever crashes, leave a note saying where, for the owner of this computer to send in
        // (Help → Report a Problem… adds it). Unsaved work is covered by crash recovery.
        crashnote::install (crashnote::folder (appFolderName()), LABEL_PRODUCT_NAME);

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
       #if JUCE_LINUX || JUCE_BSD
        signalWatch.stopTimer();
       #endif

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

    struct SignalWatch final : juce::Timer
    {
        void timerCallback() override
        {
            if (quitSignal == 0)
                return;

            stopTimer();
            logLine (juce::String (quitSignal == SIGINT ? "Ctrl+C" : "asked to end (SIGTERM)") + ": quitting without asking");

            if (auto* app = dynamic_cast<Application*> (juce::JUCEApplication::getInstance()))
            {
                if (auto* content = app->getContent())
                    content->prepareToQuitWithoutAsking();

                app->quit();
            }
        }
    };

    SignalWatch signalWatch;
   #endif
};

} // namespace label

START_JUCE_APPLICATION (label::Application)
