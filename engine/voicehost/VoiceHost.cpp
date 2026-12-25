#include "voicehost/VoiceHost.h"

#include "isolation/HelperPid.h"

#include <algorithm>
#include <cstdlib>
#include <map>

namespace label::voicehost
{

juce::File helperExecutable()
{
   #if JUCE_WINDOWS
    const char* name = "LabelVoiceHost.exe";
   #else
    const char* name = "LabelVoiceHost";
   #endif

    // The file holding this code: Label's executable, or the Label Vocal plugin's file (a plugin
    // runs inside another program, so its helper is next to the plugin, not the host: inside the
    // VST3 bundle, beside the .clap).
    const auto code = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);

   #if JUCE_MAC
    // Inside a bundle (an app's or a plugin's Contents/Helpers), or next to a plain executable (the tests).
    for (const auto& file : { code, exe })
        if (const auto inBundle = file.getChildFile ("Contents/Helpers").getChildFile (name); inBundle.existsAsFile())
            return inBundle;
   #endif

    if (const auto nextToCode = code.getSiblingFile (name); nextToCode.existsAsFile())
        return nextToCode;

    return exe.getSiblingFile (name);
}

//==============================================================================
/** One running helper: the pipe to it and the requests waiting for answers. */
class VoiceHost::Process final : private juce::ChildProcessCoordinator
{
public:
    /** `closing`: set from another thread, it stops waiting for the helper to answer. */
    static std::shared_ptr<Process> start (const juce::File& exe, juce::String& error, int& pid, const std::atomic<bool>& closing)
    {
        if (! exe.existsAsFile())
        {
            error = "The voice helper (" + exe.getFileName() + ") is missing from Label's folder.";
            return {};
        }

        // The helper inherits Label's environment: ONNX Runtime's telemetry is off in it from its
        // first instant (voicehost/Onnx.h). Label itself never loads ONNX Runtime.
       #if JUCE_WINDOWS
        _putenv_s ("ORT_DISABLE_TELEMETRY", "1");
       #else
        setenv ("ORT_DISABLE_TELEMETRY", "1", 1);
       #endif

        std::shared_ptr<Process> p (new Process());

        if (! p->launchWorkerProcess (exe, commandLineId, silenceTimeoutMs, 0))
        {
            error = "The voice helper didn't start.";
            return {};
        }

        juce::ValueTree hello (ids::request);
        hello.setProperty (ids::type, ids::hello.toString(), nullptr);
        const auto reply = p->ask (hello, startTimeoutMs, &closing);

        if (! reply.isValid() || (int) reply[ids::version] != version)
        {
            error = reply.isValid() ? "The voice helper is from another version of Label: reinstall Label."
                                    : "The voice helper started but didn't answer.";
            return {};
        }

        pid = (int) reply[ids::pid];
        p->child.set (pid);
        p->greeted = true;
        return p;
    }

    ~Process() override
    {
        killWorkerProcess();

        // On macOS and Linux the helper never learns that the pipe closed: JUCE opens a pipe's
        // reading end for writing too (so it never reads end-of-file), and reports a lost
        // connection or the "kill" message on a message thread, which the helper doesn't run. So
        // Label ends it here, and collects it, or it lingers: still running after stop(), or as a
        // zombie after a crash.
        child.endAndCollect (0);
    }

    /** The reply, or an invalid tree if the helper died or didn't answer in time. */
    juce::ValueTree ask (juce::ValueTree message, int timeoutMs, const std::atomic<bool>* giveUp = nullptr)
    {
        noticeIfEnded(); // writing to one that has ended would wait for it to connect again

        if (died.load())
            return {};

        auto pending = std::make_shared<Pending>();
        int id;
        {
            const std::scoped_lock sl (pendingLock);
            id = ++lastId;
            waiting[id] = pending;
        }

        message.setProperty (ids::id, id, nullptr);
        const auto data = encode (message);
        bool sent;
        {
            // One message at a time: JUCE lets threads write to the pipe at once, and on macOS a
            // pipe takes only 512 bytes in one piece, so two requests' bytes interleaved and the
            // helper could read neither (VoiceHostTests, "many threads at once").
            const std::scoped_lock sl (sendLock);
            sent = sendMessageToWorker (data);
        }
        auto answered = false;

        // In slices, so it also stops when the helper has ended.
        if (sent)
            for (auto left = timeoutMs; left > 0 && ! answered && ! (giveUp != nullptr && giveUp->load()); left -= 50)
            {
                answered = pending->done.wait (juce::jmin (50, left));
                if (! answered)
                    noticeIfEnded();
            }

        const std::scoped_lock sl (pendingLock);
        waiting.erase (id);
        return answered ? pending->reply : juce::ValueTree();
    }

    bool hasDied() const noexcept    { return died.load(); }

    /** Asks the system whether the helper has ended: the pipe tells late or never (HelperProcess in
        IsolatedPlugin.cpp says why). */
    void noticeIfEnded()
    {
        if (! died.load() && greeted.load() && child.collectIfEnded())
            handleConnectionLost();
    }

    /** Gives up on the helper: every request waiting gets no answer now, as if it had crashed. (The
        process ends when the last request holding it lets go.) */
    void abandon()    { handleConnectionLost(); }

private:
    Process() = default;

    struct Pending
    {
        juce::WaitableEvent done;
        juce::ValueTree reply;
    };

    void handleMessageFromWorker (const juce::MemoryBlock& data) override
    {
        const auto message = decode (data);

        if (! message.hasType (ids::reply))
            return;

        const std::scoped_lock sl (pendingLock);

        if (const auto found = waiting.find ((int) message[ids::id]); found != waiting.end())
        {
            found->second->reply = message;
            found->second->done.signal();
        }
    }

    void handleConnectionLost() override
    {
        // Crashed, or ended: nobody waiting will get an answer now.
        died = true;
        const std::scoped_lock sl (pendingLock);

        for (auto& [id, pending] : waiting)
            pending->done.signal();
    }

    std::atomic<bool> died { false };
    std::atomic<bool> greeted { false }; // it said hello, so its process id is known
    isolation::HelperPid child;
    std::mutex sendLock;
    std::mutex pendingLock;
    std::map<int, std::shared_ptr<Pending>> waiting;
    int lastId = 0;
};

//==============================================================================
VoiceHost::VoiceHost (juce::File exe) : executable (std::move (exe)) {}

VoiceHost::~VoiceHost()
{
    stop();
}

std::shared_ptr<VoiceHost::Process> VoiceHost::running (juce::String& error)
{
    const std::scoped_lock sl (lock);

    if (closing)
    {
        error = "Label is closing.";
        return {};
    }

    if (process != nullptr && ! process->hasDied())
        return process;

    // A helper that died was retired by the request that saw it; one that died between requests is replaced here.
    if (process != nullptr)
    {
        ++failureCount;
        // Saying goodbye to a dead pipe can take seconds: not on this thread's time. The reference
        // is moved into the thread, so it is released there (JUCE's launched thread drops its
        // function before it ends).
        juce::Thread::launch ([dead = std::move (process)] {});
    }

    pid = 0;
    process = Process::start (executable, error, pid, turnsClosed);
    return process;
}

void VoiceHost::retire (const std::shared_ptr<Process>& p)
{
    std::shared_ptr<Process> doomed;
    {
        const std::scoped_lock sl (lock);

        if (process != p)
            return; // another thread already replaced it

        ++failureCount;
        doomed = std::move (process);
        pid = 0;
    }

    // Ends it (a hung helper too: it quits when its pipe closes), off the caller's time.
    juce::Thread::launch ([doomed = std::move (doomed)] {});
}

VoiceHost::Result VoiceHost::request (juce::ValueTree message, int timeoutMs)
{
    Result result;
    auto p = running (result.error);

    if (p == nullptr)
        return result;

    const auto type = message[ids::type].toString();
    auto reply = p->ask (std::move (message), timeoutMs);

    if (reply.isValid())
    {
        if (reply.hasProperty (ids::error))
            result.error = reply[ids::error].toString();
        else
            result.reply = reply;

        return result;
    }

    // No answer: it crashed, or it is stuck. Either way it's replaced on the next request.
    const auto crashed = p->hasDied();
    retire (p);
    result.error = crashed ? "The voice helper crashed while working on this (" + type + "). It starts again on the next try."
                           : "The voice helper took more than " + juce::String (timeoutMs / 1000.0, 1)
                               + " s to answer (" + type + "), so Label ended it. It starts again on the next try.";
    return result;
}

VoiceHost::Result VoiceHost::requestInTurn (juce::ValueTree message, int timeoutMs, const std::atomic<bool>* cancel)
{
    const auto cancelled = [&] { return (cancel != nullptr && cancel->load()) || turnsClosed.load(); };
    {
        std::unique_lock ul (turnLock);
        const auto ticket = nextTicket++;
        turns.push_back (ticket);

        // Cancelling only sets a flag (nobody is told), so look at it every little while.
        while (turnTaken || turns.front() != ticket)
        {
            if (cancelled())
            {
                turns.erase (std::find (turns.begin(), turns.end(), ticket));
                turnChanged.notify_all();
                return { {}, turnsClosed.load() ? "Label is closing." : "Not needed any more." };
            }

            turnChanged.wait_for (ul, std::chrono::milliseconds (50));
        }

        turns.pop_front();
        turnTaken = true;
    }

    Result result;

    if (cancelled())
        result.error = turnsClosed.load() ? "Label is closing." : "Not needed any more.";
    else
        result = request (std::move (message), timeoutMs);

    {
        const std::scoped_lock sl (turnLock);
        turnTaken = false;
    }
    turnChanged.notify_all();
    return result;
}

void VoiceHost::stop()
{
    std::shared_ptr<Process> doomed;
    {
        const std::scoped_lock sl (lock);
        doomed = std::move (process);
        pid = 0;
    }
    // Destroyed here: at shutdown Label waits for its helper to be told to go.
}

void VoiceHost::shutdown()
{
    turnsClosed = true; // first: a thread starting a helper holds `lock` until this stops it
    std::shared_ptr<Process> doomed;
    {
        const std::scoped_lock sl (lock);
        closing = true;
        doomed = std::move (process);
        pid = 0;
    }

    turnChanged.notify_all();

    if (doomed != nullptr)
        doomed->abandon();
}

bool VoiceHost::isRunning() const
{
    const std::scoped_lock sl (lock);
    return process != nullptr && ! process->hasDied();
}

int VoiceHost::processId() const
{
    const std::scoped_lock sl (lock);
    return process != nullptr && ! process->hasDied() ? pid : 0;
}

} // namespace label::voicehost
