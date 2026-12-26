#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace label::vocal
{

/** The phrases waiting to be rendered, of every vocal track: the next one is the one you'd hear
    first from the playhead, not the first of the song.

    Plain terms: a thread pool runs its jobs in the order they came. Here the threads
    (RenderThreads) ask for a phrase whenever they're free, so moving the playhead counts at once
    for everything that hasn't started. */
class RenderQueue
{
public:
    struct Phrase
    {
        double start = 0, end = 0;                      // timeline seconds
        bool slow = false;                              // the voice helper sings it, one at a time
        std::shared_ptr<std::atomic<bool>> cancelled;   // set: dropped without being rendered
        std::function<void()> render;
    };

    /** Of the slow ones, this many leave the queue at once: one being sung and one ready to follow.
        The rest could only wait in line behind them, in an order the playhead no longer changes. */
    static constexpr int maxSlow = 2;

    /** Any thread. Follow it with RenderThreads::wake(). */
    void add (Phrase);
    /** All of them at once: no render thread sees only the first few and sings those before a more
        urgent one that was still on its way. */
    void add (std::vector<Phrase>);

    /** Render threads. Renders the most urgent phrase, and the next, until none can be started. */
    void work();

    /** Any thread. Where the song is, or will play from (seconds). */
    void setPlayhead (double seconds) noexcept    { playhead = seconds; }

    /** Drops what is waiting, for good: the owner is closing. */
    void close();

private:
    bool take (Phrase&);

    std::mutex lock;
    std::vector<Phrase> waiting;    // in the order asked
    int slowNow = 0;
    bool closed = false;
    std::atomic<double> playhead { 0.0 };
};

/** The threads that render a queue's phrases.

    Not a juce::ThreadPool: when one closes, it gives each thread half a second to end and then
    kills it, idle or not. These have a low priority (the audio and the window go first), so on a
    PC whose every core is busy they can take longer than that, and Windows never recovers from a
    thread killed on its way out: every other thread that ends, and every DLL that loads, waits
    for ever (25 Dec 2026: seen as a program that didn't quit). These are waited for. */
class RenderThreads
{
public:
    RenderThreads (RenderQueue&, int count, juce::Thread::Priority);
    /** Closes the queue and waits for the threads, however long the phrases being rendered take:
        cancel those first. They get a normal priority for it. */
    ~RenderThreads();

    /** Any thread. There's a phrase in the queue. */
    void wake();

private:
    struct Worker;
    RenderQueue& queue;
    std::vector<std::unique_ptr<Worker>> workers;

    JUCE_DECLARE_NON_COPYABLE (RenderThreads)
};

} // namespace label::vocal
