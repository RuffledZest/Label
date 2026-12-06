#include "voicehost/VoiceHost.h"

#include <cstdlib>
#include <map>

namespace label::voicehost
{

juce::File helperExecutable()
{
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);

   #if JUCE_WINDOWS
    return exe.getSiblingFile ("LabelVoiceHost.exe");
   #elif JUCE_MAC
    // Inside the app bundle (Contents/Helpers), or next to a plain executable (the tests).
    if (const auto inBundle = exe.getParentDirectory().getParentDirectory().getChildFile ("Helpers/LabelVoiceHost"); inBundle.existsAsFile())
        return inBundle;

    return exe.getSiblingFile ("LabelVoiceHost");
   #else
    return exe.getSiblingFile ("LabelVoiceHost");
   #endif
}

//==============================================================================
/** One running helper: the pipe to it and the requests waiting for answers. */
class VoiceHost::Process final : private juce::ChildProcessCoordinator
{
public:
    static std::shared_ptr<Process> start (const juce::File& exe, juce::String& error, int& pid)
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

        if (! p->launchWorkerProcess (exe, commandLineId, startTimeoutMs, 0))
        {
            error = "The voice helper didn't start.";
            return {};
        }

        juce::ValueTree hello (ids::request);
        hello.setProperty (ids::type, ids::hello.toString(), nullptr);
        const auto reply = p->ask (hello, startTimeoutMs);

        if (! reply.isValid() || (int) reply[ids::version] != version)
        {
            error = reply.isValid() ? "The voice helper is from another version of Label: reinstall Label."
                                    : "The voice helper started but didn't answer.";
            return {};
        }

        pid = (int) reply[ids::pid];
        return p;
    }

    ~Process() override
    {
        killWorkerProcess();
    }

    /** The reply, or an invalid tree if the helper died or didn't answer in time. */
    juce::ValueTree ask (juce::ValueTree message, int timeoutMs)
    {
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
        const auto answered = sendMessageToWorker (encode (message)) && pending->done.wait (timeoutMs);

        const std::scoped_lock sl (pendingLock);
        waiting.erase (id);
        return answered ? pending->reply : juce::ValueTree();
    }

    bool hasDied() const noexcept    { return died.load(); }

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
    process = Process::start (executable, error, pid);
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
