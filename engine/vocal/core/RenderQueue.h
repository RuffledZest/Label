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

    Plain terms: a thread pool runs its jobs in the order they came. So the pool isn't given
    phrases, only workers, and a worker asks here for a phrase whenever it is free. Moving the
    playhead therefore counts at once for everything that hasn't started. */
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

    /** Any thread. Follow it with a pool job that calls work(). */
    void add (Phrase);

    /** Pool threads. Renders the most urgent phrase, and the next, until none can be started. */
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

} // namespace label::vocal
