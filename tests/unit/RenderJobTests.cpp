#include "TestHelpers.h"

using namespace label;
using namespace label::test;

namespace
{
    /** A render job that renders nothing and records when it is deleted. */
    struct EmptyRenderJob final : te::RenderManager::Job
    {
        EmptyRenderJob (te::Engine& e, const juce::File& proxyFile, std::atomic<bool>& d)
            : te::RenderManager::Job (e, te::AudioFile (e, proxyFile)), deleted (d) {}

        ~EmptyRenderJob() override { deleted = true; }

        // The memory of a deleted job is kept until the test ends, so that without the fix the
        // test can fail cleanly (the pool only compares or reads the base of a deleted job here).
        static void operator delete (void* p) { parked().push_back (p); }
        static std::vector<void*>& parked() { static std::vector<void*> p; return p; }
        static void freeParked() { for (auto* p : parked()) ::operator delete (p); parked().clear(); }

        bool setUpRender() override     { return true; }
        bool renderNextBlock() override { return true; }
        bool completeRender() override  { return true; }

        std::atomic<bool>& deleted;
    };
}

// macOS CI crashed twice (12 and 13 Dec 2026) in ThreadPool::runNextJob after "JUCE Assertion
// failure in juce_ThreadPool.cpp:71" (a job deleted while still in a pool). A Tracktion render
// job (a clip's proxy render) cancelled while it waits in the pool's queue was deleted without
// leaving the queue, and a pool thread later ran the deleted job.
// patches/tracktion_engine/0002-render-job-cancelled-in-queue.patch takes it out of the queue first.
TEST_CASE ("render job: one cancelled while it waits in the pool leaves the pool before it's deleted")
{
    auto& e = engine();
    auto& pool = e.getBackgroundJobs().getPool();
    TempFolder temp;

    // Keep every pool thread busy, so the render job stays in the queue.
    BusyBackgroundThreads busy;
    REQUIRE (busy.allBusy());

    std::atomic<bool> deleted { false };
    te::RenderManager::Job::Ptr job (new EmptyRenderJob (e, temp.dir.getChildFile ("proxy.wav"), deleted));
    auto* raw = job.get();

    // The job adds itself to the pool from a message.
    REQUIRE (waitFor ([&] { return pool.contains (raw); }));
    CHECK_FALSE (raw->isRunning());

    // Its last outside reference goes, which cancels it; it is deleted once the cancellation
    // message arrives.
    job = nullptr;
    REQUIRE (waitFor ([&] { return deleted.load(); }));
    CHECK_FALSE (pool.contains (raw));

    // Without the fix the pool would now run the deleted job: take it out first.
    pool.removeJob (raw, false, 0);
    busy.release();
    CHECK (waitFor ([&] { return pool.getNumJobs() == 0; }, 10000));
    EmptyRenderJob::freeParked();
}
