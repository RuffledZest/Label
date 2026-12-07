#pragma once

#include "voicehost/Protocol.h"

#include <atomic>
#include <memory>
#include <mutex>

/** Label's side of the voice helper (M6 step 2; docs/plan-m6.md).

    The helper (LabelVoiceHost) runs DiffSinger's models in its own process. This class starts it
    the first time something asks, passes requests to it from any number of worker threads at once,
    and deals with it going wrong:

    - It crashes (a broken model): every request waiting on it fails with a message saying so, and
      the next request starts a fresh helper. Label keeps playing; a phrase that wasn't rendered is
      silent, as any phrase is until it renders.
    - It stops answering (a stuck model): the request that timed out ends the helper and fails, and
      the next request starts a fresh one.

    In plain C++ terms: the running helper is held by a shared_ptr, so a request keeps the helper it
    started with alive until it has its answer, even while another thread replaces a dead one. */
namespace label::voicehost
{

/** Where Label looks for the helper: next to the file holding its code (Label's executable, or the
    Label Vocal plugin's file inside a host), else next to the running executable; on macOS also in
    the bundle's Contents/Helpers. */
juce::File helperExecutable();

class VoiceHost final
{
public:
    /** `executable`: the helper to run (tests may point elsewhere). */
    explicit VoiceHost (juce::File executable = helperExecutable());
    ~VoiceHost();

    struct Result
    {
        juce::ValueTree reply;  // invalid if it failed
        juce::String error;     // why, in words for the user

        bool ok() const         { return reply.isValid() && error.isEmpty(); }
    };

    /** Sends a request (a ValueTree of type ids::request with a "type") and waits for its reply,
        starting the helper first if it isn't running. A worker thread's call: it blocks for up to
        `timeoutMs`, so never call it on the message thread or the audio thread. */
    Result request (juce::ValueTree message, int timeoutMs);

    /** Ends the helper (it starts again on the next request). Frees all the memory its models used. */
    void stop();

    bool isRunning() const;
    /** The helper's process id while it runs, else 0 (tests). */
    int processId() const;
    /** How many times a helper crashed or had to be ended since Label started. */
    int failures() const noexcept    { return failureCount.load(); }

    /** How long Label waits for a helper to start and say hello. */
    static constexpr int startTimeoutMs = 10000;

private:
    class Process;

    std::shared_ptr<Process> running (juce::String& error);
    void retire (const std::shared_ptr<Process>&);

    const juce::File executable;
    mutable std::mutex lock;
    std::shared_ptr<Process> process;
    int pid = 0;
    std::atomic<int> failureCount { 0 };
};

} // namespace label::voicehost
