// Which phrase is rendered next (vocal/core/RenderQueue): what's heard first from the playhead, and
// slow voices without a line the playhead can't change.
#include "TestHelpers.h"
#include "vocal/core/RenderQueue.h"
#include "vocal/core/VocalRenderer.h"

#include <algorithm>
#include <condition_variable>
#include <thread>

using namespace label;
using namespace label::test;
using vocal::RenderQueue;
using vocal::RenderThreads;

namespace
{
    /** Phrases of one second that write down their start when they're rendered. */
    struct Rendered
    {
        std::mutex lock;
        juce::StringArray order;

        RenderQueue::Phrase phrase (double start, bool slow = false, std::function<void()> meanwhile = {})
        {
            RenderQueue::Phrase p;
            p.start = start;
            p.end = start + 1.0;
            p.slow = slow;
            p.cancelled = std::make_shared<std::atomic<bool>> (false);
            p.render = [this, start, meanwhile]
            {
                {
                    const std::scoped_lock sl (lock);
                    order.add (juce::String (juce::roundToInt (start)));
                }
                if (meanwhile)
                    meanwhile();
            };
            return p;
        }

        juce::String said()
        {
            const std::scoped_lock sl (lock);
            return order.joinIntoString (" ");
        }
    };

    /** Holds threads until it's opened. */
    struct Gate
    {
        std::mutex lock;
        std::condition_variable changed;
        bool open = false;
        std::atomic<int> waiting { 0 };

        void wait()
        {
            std::unique_lock ul (lock);
            ++waiting;
            changed.wait (ul, [this] { return open; });
        }

        void release()
        {
            {
                const std::scoped_lock sl (lock);
                open = true;
            }
            changed.notify_all();
        }
    };
}

TEST_CASE ("render queue: from the playhead on first, then what's before it")
{
    Rendered done;
    RenderQueue queue;
    for (const auto start : { 0.0, 10.0, 20.0, 30.0, 40.0 })
        queue.add (done.phrase (start));

    queue.setPlayhead (20.5); // inside the phrase at 20: it's still heard
    queue.work();
    CHECK (done.said() == "20 30 40 0 10");
}

TEST_CASE ("render queue: moving the playhead counts for everything that hasn't started")
{
    Rendered done;
    RenderQueue queue;
    queue.add (done.phrase (0.0));
    queue.add (done.phrase (10.0, false, [&] { queue.setPlayhead (40.0); }));
    queue.add (done.phrase (20.0));
    queue.add (done.phrase (40.0));
    queue.work();
    CHECK (done.said() == "0 10 40 20");
}

TEST_CASE ("render queue: a cancelled phrase is dropped, and nothing starts once it's closed")
{
    Rendered done;
    RenderQueue queue;
    auto unwanted = done.phrase (0.0);
    unwanted.cancelled->store (true);
    queue.add (std::move (unwanted));
    queue.add (done.phrase (10.0));
    queue.work();
    CHECK (done.said() == "10");

    queue.add (done.phrase (20.0));
    queue.close();
    queue.add (done.phrase (30.0));
    queue.work();
    CHECK (done.said() == "10");
}

TEST_CASE ("render queue: slow phrases leave two at a time, the others pass them, and none is forgotten")
{
    Rendered done;
    RenderQueue queue;
    Gate gate;
    for (int i = 0; i < 5; ++i)
        queue.add (done.phrase (i * 10.0, true, [&] { gate.wait(); }));

    std::vector<std::thread> workers;
    for (int i = 0; i < 4; ++i)
        workers.emplace_back ([&] { queue.work(); });

    // Two are being sung; the other workers found nothing they may start.
    const auto two = waitFor ([&] { return gate.waiting.load() == 2; }, 10000);
    CHECK (two);
    CHECK (done.said().length() == juce::String ("0 10").length());

    // A quick phrase doesn't wait for them, and the playhead still chooses among the rest.
    queue.add (done.phrase (100.0));
    queue.work();
    CHECK (done.said().endsWith (" 100"));
    queue.setPlayhead (40.0);

    gate.release();
    for (auto& w : workers)
        w.join();
    const auto order = juce::StringArray::fromTokens (done.said(), " ", {});
    REQUIRE (order.size() == 6);
    CHECK (order.contains ("20"));
    CHECK (order.contains ("30"));
    CHECK (order.indexOf ("40") < order.indexOf ("30"));
}

TEST_CASE ("render threads: every phrase is rendered once, and closing waits for the ones being rendered")
{
    Rendered done;
    std::atomic<int> finished { 0 };
    Gate gate;

    {
        RenderQueue queue;
        RenderThreads threads (queue, 4, juce::Thread::Priority::normal);

        // Added from several threads while the workers come and go: no wake-up is lost.
        std::vector<std::thread> adding;
        for (int t = 0; t < 4; ++t)
            adding.emplace_back ([&, t]
            {
                for (int i = 0; i < 100; ++i)
                {
                    queue.add (done.phrase (t * 100 + i, false, [&finished] { ++finished; }));
                    threads.wake();
                    if (i % 10 == 0)
                        juce::Thread::sleep (1);
                }
            });
        for (auto& t : adding)
            t.join();
        const auto all = waitFor ([&] { return finished == 400; }, 30000);
        CHECK (all);
        CHECK (juce::StringArray::fromTokens (done.said(), " ", {}).size() == 400);

        // One that takes longer than JUCE's pool would wait before killing its thread, and one
        // that's still waiting for its turn when it closes.
        finished = 0;
        for (int i = 0; i < 4; ++i)
            queue.add (done.phrase (1000 + i, false, [&] { gate.wait(); juce::Thread::sleep (800); ++finished; }));
        threads.wake();
        const auto busy = waitFor ([&] { return gate.waiting == 4; }, 30000);
        CHECK (busy);
        queue.add (done.phrase (2000, false, [&finished] { finished += 100; }));
        threads.wake();
        gate.release();
        // (Closing drops the last one unless a thread got to it first, which takes 800 ms.)
    }

    CHECK (finished == 4);
}

TEST_CASE ("render queue: a track's phrases after the playhead are ready first")
{
    /** Notes which phrases it was given, in order; holds them until it's let go. */
    struct Singer final : vocal::PhraseSinger
    {
        juce::String identity() const override    { return "queue test"; }
        bool singsQuickly() const override         { return false; }

        vocal::RenderedPhrase sing (const vocal::Phrase& phrase, const vocal::Expression&, vocal::RenderQuality,
                                    juce::StringArray&, juce::String&, const std::atomic<bool>*) const override
        {
            {
                const std::scoped_lock sl (lock);
                given.push_back (phrase.front().start);
            }
            gate.wait();
            vocal::RenderedPhrase out;
            out.start = phrase.front().start;
            out.audio.setSize (1, 4410);
            out.audio.clear();
            return out;
        }

        std::vector<double> soFar() const
        {
            const std::scoped_lock sl (lock);
            return given;
        }

        mutable Gate gate;
        mutable std::mutex lock;
        mutable std::vector<double> given;
    };

    juce::SharedResourcePointer<vocal::VocalEngine> engineShared;
    engineShared->setPlayhead (60.0);

    auto singer = std::make_shared<Singer>();
    std::vector<vocal::VocalNote> notes;
    for (int i = 0; i < 12; ++i)
        notes.push_back ({ i * 10.0, i * 10.0 + 1.0, 60 + i, "a" });

    vocal::TrackRenderer renderer;
    renderer.setScore (singer, notes, {}, vocal::RenderQuality::full);

    // However slowly the phrases are handed over, the first ones taken are those from the playhead on,
    // not the song's first. (By start: which of two threads writes its own down first is chance.)
    const auto taken = waitFor ([&] { return singer->soFar().size() >= RenderQueue::maxSlow; }, 30000);
    auto first = singer->soFar();
    singer->gate.release();
    const auto ready = waitFor ([&] { return renderer.getStatus().isReady(); }, 30000);
    engineShared->setPlayhead (0.0);

    REQUIRE (taken);
    REQUIRE (ready);
    std::sort (first.begin(), first.end());
    CHECK (first == std::vector<double> { 60.0, 70.0 });
    CHECK (singer->soFar().size() == 12);
}

TEST_CASE ("vocal renderer: says which phrases are silent, and whether they're waiting or failed")
{
    /** Holds every phrase until it's let go; can't sing the lyric "x". */
    struct Singer final : vocal::PhraseSinger
    {
        juce::String identity() const override    { return "silence test"; }

        vocal::RenderedPhrase sing (const vocal::Phrase& phrase, const vocal::Expression&, vocal::RenderQuality,
                                    juce::StringArray&, juce::String& error, const std::atomic<bool>*) const override
        {
            gate.wait();
            vocal::RenderedPhrase out;
            out.start = phrase.front().start;

            if (phrase.front().lyric == "x")
            {
                error = "It can't sing that.";
                return out;
            }

            out.audio.setSize (1, 4410);
            out.audio.clear();
            return out;
        }

        mutable Gate gate;
    };

    using Silence = vocal::TrackRenderer::Silence;
    auto singer = std::make_shared<Singer>();
    vocal::TrackRenderer renderer;
    int told = 0;
    renderer.onStatusChanged = [&told] { ++told; };
    renderer.setScore (singer, { { 1.0, 1.5, 60, "a" }, { 1.5, 2.0, 62, "a" }, { 5.0, 6.0, 60, "x" } }, {}, vocal::RenderQuality::full);

    // Nothing sung yet: each phrase from its first note to its last.
    const auto waiting = renderer.getStatus().silent;
    const auto before = told;
    singer->gate.release();
    CHECK (waiting == std::vector<Silence> { { 1.0, 2.0, false }, { 5.0, 6.0, false } });

    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    const auto after = renderer.getStatus().silent;
    CHECK (after == std::vector<Silence> { { 5.0, 6.0, true } });
    CHECK (told > before);

    const auto flat = vocal::TrackRenderer::toVar (after);
    REQUIRE (flat.size() == 3);
    CHECK ((double) flat[0] == 5.0);
    CHECK ((double) flat[1] == 6.0);
    CHECK ((int) flat[2] == 1);
}
