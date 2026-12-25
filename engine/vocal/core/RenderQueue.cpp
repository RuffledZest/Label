#include "vocal/core/RenderQueue.h"

#include <algorithm>
#include <utility>

namespace label::vocal
{

void RenderQueue::add (Phrase phrase)
{
    const std::scoped_lock sl (lock);
    if (! closed)
        waiting.push_back (std::move (phrase));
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

} // namespace label::vocal
