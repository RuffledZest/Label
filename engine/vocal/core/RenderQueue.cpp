#include "vocal/core/RenderQueue.h"

#include <algorithm>
#include <iterator>
#include <utility>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace label::vocal
{

namespace
{
    /** Gives a thread its fair share of a busy PC. Windows hardly runs one of a low priority while
        others want every core. (JUCE lets only the thread itself change it, and it isn't running.
        Elsewhere low-priority threads only run slower.) */
    void hurry ([[maybe_unused]] const juce::Thread& thread)
    {
       #if JUCE_WINDOWS
        if (const auto handle = OpenThread (THREAD_SET_LIMITED_INFORMATION, FALSE, (DWORD) (juce::pointer_sized_uint) thread.getThreadId()))
        {
            SetThreadPriority (handle, THREAD_PRIORITY_NORMAL);
            CloseHandle (handle);
        }
       #endif
    }
}

void RenderQueue::add (Phrase phrase)
{
    const std::scoped_lock sl (lock);
    if (! closed)
        waiting.push_back (std::move (phrase));
}

void RenderQueue::add (std::vector<Phrase> phrases)
{
    const std::scoped_lock sl (lock);
    if (! closed)
        std::move (phrases.begin(), phrases.end(), std::back_inserter (waiting));
}

bool RenderQueue::take (Phrase& next)
{
    const std::scoped_lock sl (lock);

    std::erase_if (waiting, [] (const Phrase& p) { return p.cancelled != nullptr && p.cancelled->load(); });

    // What hasn't ended by the playhead comes first, then what's before it, each in song order.
    const auto from = playhead.load();
    const auto urgency = [from] (const Phrase& p) { return std::pair (p.end <= from, p.start); };

    auto best = waiting.end();
    for (auto it = waiting.begin(); it != waiting.end(); ++it)
        if (! (it->slow && slowNow >= maxSlow) && (best == waiting.end() || urgency (*it) < urgency (*best)))
            best = it;

    if (best == waiting.end())
        return false;

    next = std::move (*best);
    waiting.erase (best);
    slowNow += next.slow ? 1 : 0;
    return true;
}

void RenderQueue::work()
{
    // A worker that finds only slow phrases it may not start ends here. They aren't forgotten: the
    // workers singing the others come back for them.
    for (Phrase phrase; take (phrase); phrase = {})
    {
        phrase.render();

        if (phrase.slow)
        {
            const std::scoped_lock sl (lock);
            --slowNow;
        }
    }
}

void RenderQueue::close()
{
    std::vector<Phrase> dropped; // freed after the lock is released
    const std::scoped_lock sl (lock);
    closed = true;
    dropped.swap (waiting);
}

struct RenderThreads::Worker final : juce::Thread
{
    explicit Worker (RenderQueue& q) : Thread ("Vocal render"), queue (q) {}

    void run() override
    {
        // A wake-up while it works isn't lost: the wait after it returns at once.
        while (! threadShouldExit())
        {
            queue.work();
            wait (-1);
        }
    }

    RenderQueue& queue;
};

RenderThreads::RenderThreads (RenderQueue& q, int count, juce::Thread::Priority priority) : queue (q)
{
    for (int i = 0; i < count; ++i)
    {
        workers.push_back (std::make_unique<Worker> (queue));
        workers.back()->startThread (priority);
    }
}

RenderThreads::~RenderThreads()
{
    queue.close();

    // Someone waits for this (Label is quitting, or a host closes the plugin): what's left of a
    // cancelled phrase is short, but at a low priority it could take minutes on a busy PC.
    for (auto& w : workers)
    {
        w->signalThreadShouldExit();
        if (w->isThreadRunning())
            hurry (*w);
    }
    wake();

    for (auto& w : workers)
        w->stopThread (-1);
}

void RenderThreads::wake()
{
    for (auto& w : workers)
        w->notify();
}

} // namespace label::vocal
