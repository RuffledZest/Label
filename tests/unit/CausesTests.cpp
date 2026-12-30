// "What's causing this?" (engine/dsp/Causes): how the mix would measure without each track.
#include "TestHelpers.h"

#include "dsp/Causes.h"

using namespace label;

namespace
{
    constexpr double rate = 48000.0;
    constexpr juce::int64 length = 96000;

    causes::Source sine (double hz, double gain, juce::int64 from = 0, juce::int64 to = length)
    {
        return [=] (juce::AudioBuffer<float>& out, juce::int64 start)
        {
            for (int n = 0; n < out.getNumSamples(); ++n)
                if (const auto at = start + n; at >= from && at < to)
                    for (int ch = 0; ch < out.getNumChannels(); ++ch)
                        out.setSample (ch, n, (float) (gain * std::sin (juce::MathConstants<double>::twoPi * hz * (double) at / rate)));
        };
    }

    size_t indexOf (const juce::String& id)
    {
        for (size_t i = 0; i < causes::ranges().size(); ++i)
            if (id == causes::ranges()[i].id)
                return i;
        FAIL ("no such range");
        return 0;
    }
}

TEST_CASE ("causes: each range names the track that fills it, by what the mix loses without it")
{
    const auto report = causes::find ({ sine (250, 0.4), sine (300, 0.1), sine (3000, 0.2) }, length, rate);
    REQUIRE (report.has_value());

    // Mud: 0.4 and 0.1 (powers 0.16 and 0.01): without the first 12.3 dB less, without the second 0.26 dB.
    const auto& mud = report->ranges[indexOf ("mud")];
    CHECK (mud.db == doctest::Approx (10.0 * std::log10 (0.17)).epsilon (0.03));
    CHECK (mud.without[0] == doctest::Approx (10.0 * std::log10 (17.0)).epsilon (0.02));
    CHECK (mud.without[1] == doctest::Approx (10.0 * std::log10 (17.0 / 16.0)).epsilon (0.05));
    CHECK (std::abs (mud.without[2]) < 0.01);

    const auto& harsh = report->ranges[indexOf ("harsh")];
    CHECK (harsh.without[2] > 40.0);
    CHECK (std::abs (harsh.without[0]) < 0.1);
}

TEST_CASE ("causes: the peak names who makes it and when, however loud others are elsewhere")
{
    // The first is the loudest, but the peak is where the second and third meet, a second in.
    const auto report = causes::find ({ sine (100, 0.6, 0, 40000), sine (100, 0.5, 48000, 60000), sine (100, 0.45, 48000, 60000) }, length, rate);
    REQUIRE (report.has_value());
    CHECK (report->peak.db == doctest::Approx (20.0 * std::log10 (0.95)).epsilon (0.01));
    CHECK (report->peakSeconds == doctest::Approx (1.0).epsilon (0.02));
    CHECK (report->peak.without[0] == doctest::Approx (0.0));
    // Without either, the first one's 0.6 is the peak that's left.
    CHECK (report->peak.without[1] == doctest::Approx (20.0 * std::log10 (0.95 / 0.6)).epsilon (0.01));
}

TEST_CASE ("causes: tracks that cancel each other show as louder without one of them")
{
    const auto report = causes::find ({ sine (100, 0.5), sine (100, -0.4) }, length, rate);
    REQUIRE (report.has_value());
    const auto& boom = report->ranges[indexOf ("boom")];
    CHECK (boom.without[0] == doctest::Approx (20.0 * std::log10 (0.1 / 0.4)).epsilon (0.02));
    CHECK (boom.without[1] == doctest::Approx (20.0 * std::log10 (0.1 / 0.5)).epsilon (0.02));
}

TEST_CASE ("causes: silence has no cause, and it stops when asked")
{
    const auto quiet = causes::find ({ sine (100, 0.0), sine (200, 0.0) }, length, rate);
    REQUIRE (quiet.has_value());
    CHECK (quiet->peak.db == causes::silence);
    CHECK (quiet->peak.without[0] == 0.0);
    CHECK (quiet->ranges[0].without[1] == 0.0);

    CHECK_FALSE (causes::find ({ sine (100, 0.5) }, length, rate, [] { return true; }).has_value());
    // A stretch shorter than one window still counts.
    const auto brief = causes::find ({ sine (1000, 0.5) }, 1000, rate);
    REQUIRE (brief.has_value());
    CHECK (brief->ranges[indexOf ("honk")].without[0] > 40.0);
}
