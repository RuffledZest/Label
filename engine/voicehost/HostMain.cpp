// LabelVoiceHost: runs DiffSinger voices for Label, so a model that crashes or hangs ends this
// small program and not Label (docs/plan-m6.md, step 2). Label starts it when a DiffSinger track
// first needs it, talks to it through a pipe (voicehost/Protocol.h), and it ends as soon as Label
// goes away. No window: a console program Label starts hidden.
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include "vocal/diffsinger/Voice.h"
#include "voicehost/Protocol.h"

#include <map>
#include <mutex>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <crtdbg.h>
#else
 #include <unistd.h>
#endif

namespace
{
    /** Where the helper writes why it died: next to Label's own crash reports. */
    void writeReport (const juce::String& what)
    {
        auto file = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                        .getChildFile ("Label").getChildFile ("Crashes")
                        .getChildFile ("voice-helper-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".txt");
        file.getParentDirectory().createDirectory();
        file.replaceWithText (what + "\n\n" + juce::SystemStats::getStackBacktrace());
    }

   #if JUCE_WINDOWS && JUCE_DEBUG
    /** The debug runtime's checks would open a dialog and freeze the helper: report and end instead. */
    int reportAndExit (int type, char* message, int*)
    {
        if (type == _CRT_WARN)
            return FALSE;

        writeReport ("Debug runtime: " + juce::String (message != nullptr ? message : ""));
        TerminateProcess (GetCurrentProcess(), 3);
        return TRUE;
    }
   #endif

    int processId()
    {
       #if JUCE_WINDOWS
        return (int) GetCurrentProcessId();
       #else
        return (int) getpid();
       #endif
    }
}

namespace label::voicehost
{

class Host final : public juce::ChildProcessWorker
{
public:
    juce::WaitableEvent finished;

    ~Host() override
    {
        jobs.removeAllJobs (true, 2000);
    }

    void handleConnectionLost() override
    {
        // Label quit, crashed or gave up on us (a stuck request): nobody needs these voices now.
        finished.signal();

        // A model stuck on the job thread would keep main() from ever returning: end regardless.
        juce::Thread::launch ([]
        {
            juce::Thread::sleep (3000);
            juce::Process::terminate();
        });
    }

    void handleMessageFromCoordinator (const juce::MemoryBlock& data) override
    {
        const auto message = decode (data);
        const auto type = message[ids::type].toString();

        // Quick requests are answered on the pipe's thread; work goes to the job thread, so a
        // long or stuck model never keeps the pipe from answering.
        if (type == ids::hello.toString() || type == ids::echo.toString())
            return handle (message);

        jobs.addJob ([this, message] { handle (message); });
    }

private:
    void handle (const juce::ValueTree& request)
    {
        const auto type = request[ids::type].toString();
        juce::ValueTree answer (ids::reply);

        try
        {
            if (type == ids::hello.toString())
            {
                answer.setProperty (ids::version, version, nullptr);
                answer.setProperty (ids::pid, processId(), nullptr);
            }
            else if (type == ids::echo.toString())
            {
                answer.setProperty (ids::data, request[ids::data], nullptr);
            }
            else if (type == ids::load.toString())
            {
                const juce::File folder (request[ids::voice].toString());
                const auto language = request[ids::language].toString();
                auto voice = std::make_shared<const vocal::diffsinger::Voice> (vocal::diffsinger::loadVoice (folder, language.toStdString()));
                answer.setProperty (ids::name, juce::String::fromUTF8 (voice->name.c_str()), nullptr);

                const std::scoped_lock sl (voicesLock);
                voices[keyOf (folder, language)] = std::move (voice);
            }
            else if (type == ids::unload.toString())
            {
                const std::scoped_lock sl (voicesLock);
                voices.erase (keyOf (juce::File (request[ids::voice].toString()), request[ids::language].toString()));
            }
            else if (type == ids::loaded.toString())
            {
                const std::scoped_lock sl (voicesLock);

                for (const auto& [key, voice] : voices)
                {
                    juce::ValueTree v (ids::voice);
                    v.setProperty (ids::voice, key, nullptr);
                    v.setProperty (ids::name, juce::String::fromUTF8 (voice->name.c_str()), nullptr);
                    answer.appendChild (v, nullptr);
                }
            }
            else if (type == ids::crashForTesting.toString())
            {
                // As a broken model would.
                volatile int* nowhere = nullptr;
                *nowhere = 1;
            }
            else if (type == ids::hangForTesting.toString())
            {
                // As a stuck model would: never answers. Label ends the helper when it gives up.
                for (;;)
                    juce::Thread::sleep (1000);
            }
            else
            {
                answer.setProperty (ids::error, "The voice helper doesn't know \"" + type + "\" (an older helper?).", nullptr);
            }
        }
        catch (const std::exception& e)
        {
            answer.setProperty (ids::error, juce::String::fromUTF8 (e.what()), nullptr);
        }

        answer.setProperty (ids::id, request[ids::id], nullptr);
        sendMessageToCoordinator (encode (answer));
    }

    static juce::String keyOf (const juce::File& folder, const juce::String& language)
    {
        return folder.getFullPathName() + "|" + language;
    }

    // One job at a time for now: step 5 decides how many phrases render at once (ORT has its own threads).
    juce::ThreadPool jobs { juce::ThreadPoolOptions{}.withThreadName ("Label voice job").withNumberOfThreads (1) };
    std::mutex voicesLock;
    std::map<juce::String, std::shared_ptr<const vocal::diffsinger::Voice>> voices;
};

} // namespace label::voicehost

int main (int argc, char* argv[])
{
   #if JUCE_WINDOWS
    // A crash ends this process quietly: Label tells the user, not Windows.
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    #if JUCE_DEBUG
     _CrtSetReportHook (reportAndExit);
    #endif
   #endif

    juce::SystemStats::setApplicationCrashHandler ([] (void*) { writeReport ("Crashed."); });

    const juce::ScopedJuceInitialiser_GUI juceStatics; // JUCE's statics (the pipe doesn't use the message thread)

    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

    label::voicehost::Host host;

    if (! host.initialiseFromCommandLine (args.joinIntoString (" "), label::voicehost::commandLineId, 10000))
        return 1; // started by hand, not by Label

    host.finished.wait (-1);
    return 0;
}
