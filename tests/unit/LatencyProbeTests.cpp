// Key-to-sound latency (daw/LatencyProbe): what it reports from its measurements, and that it says
// so when there's nothing to measure through. The measurement itself needs a running audio device
// and an instrument: tests/e2e/midi-latency-test.mjs.
#include "TestHelpers.h"
#include "daw/LatencyProbe.h"

using namespace label;

TEST_CASE ("Latency probe: the middle and the worst of its notes")
{
    latency::Result r;
    CHECK (r.median() == 0.0);
    CHECK (r.worst() == 0.0);

    r.engineMs = { 14.0, 9.0, 31.0, 12.0, 10.0 };
    CHECK (r.median() == doctest::Approx (12.0));
    CHECK (r.worst() == doctest::Approx (31.0));
}

TEST_CASE ("Latency probe: no audio output, no measurement (and it says why)")
{
    auto alive = std::make_shared<bool> (true);
    juce::String error = "not called";
    latency::measure (test::engine(), [] { return (tracktion::engine::LevelMeasurer*) nullptr; }, 10.0, 72, 3, alive,
                      [&] (latency::Result r) { error = r.error; });
    CHECK (error == "No audio output is open.");
}
