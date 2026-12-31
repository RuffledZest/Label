// The delay between Label and the ear, as measured per sound output, and the click to measure it with
// (engine/daw/SoundDelay).
#include "TestHelpers.h"
#include "daw/SoundDelay.h"

using namespace label;

TEST_CASE ("sound delay: kept for each output on its own, and forgotten again")
{
    test::TempFolder temp;
    const auto file = temp.dir.getChildFile ("Label.settings");

    {
        juce::PropertiesFile settings (file, {});
        CHECK_FALSE (sounddelay::get (settings, "Windows Audio", "Buds").has_value());

        sounddelay::set (settings, "Windows Audio", "Buds", 320.0);
        sounddelay::set (settings, "Windows Audio", "Speakers (Realtek(R) Audio)", 24.5);
        sounddelay::set (settings, "ASIO", "Buds", 0.0);
    }

    juce::PropertiesFile settings (file, {}); // the next launch
    CHECK (sounddelay::get (settings, "Windows Audio", "Buds") == 320.0);
    CHECK (sounddelay::get (settings, "Windows Audio", "Speakers (Realtek(R) Audio)") == 24.5);
    CHECK (sounddelay::get (settings, "ASIO", "Buds") == 0.0); // measured as none is still measured

    sounddelay::set (settings, "Windows Audio", "Buds", std::nullopt);
    CHECK_FALSE (sounddelay::get (settings, "Windows Audio", "Buds").has_value());
    CHECK (sounddelay::get (settings, "ASIO", "Buds").has_value());
}

TEST_CASE ("sound delay: a damaged or impossible value does no harm")
{
    test::TempFolder temp;
    juce::PropertiesFile settings (temp.dir.getChildFile ("Label.settings"), {});

    sounddelay::set (settings, "A", "B", 90000.0);
    CHECK (sounddelay::get (settings, "A", "B") == sounddelay::longestMs);
    sounddelay::set (settings, "A", "B", -5.0);
    CHECK (sounddelay::get (settings, "A", "B") == 0.0);

    settings.setValue ("soundDelays", "not json");
    CHECK_FALSE (sounddelay::get (settings, "A", "B").has_value());
    settings.setValue ("soundDelays", R"({"A|B":"soon"})");
    CHECK_FALSE (sounddelay::get (settings, "A", "B").has_value());
    sounddelay::set (settings, "A", "B", 10.0);
    CHECK (sounddelay::get (settings, "A", "B") == 10.0);
}

TEST_CASE ("sound delay: the click comes once a period, says when, and is quiet between")
{
    sounddelay::Click click;
    click.audioDeviceAboutToStart (nullptr); // 48 kHz
    CHECK (click.newest().number == 0);

    constexpr int block = 480, rate = 48000;
    juce::AudioBuffer<float> out (2, block);
    std::vector<int> starts;
    std::vector<double> reported;
    int loudBlocks = 0;
    std::uint32_t seen = 0;

    for (int b = 0; b < rate * 4 / block; ++b)
    {
        const auto before = juce::Time::getMillisecondCounterHiRes();
        click.audioDeviceIOCallbackWithContext (nullptr, 0, out.getArrayOfWritePointers(), 2, block, {});
        const auto peak = out.getMagnitude (0, block);
        CHECK (peak < 0.5f);
        CHECK (out.getMagnitude (0, 0, block) == out.getMagnitude (1, 0, block));
        loudBlocks += peak > 0.001f ? 1 : 0;

        if (const auto now = click.newest(); now.number != seen)
        {
            seen = now.number;
            starts.push_back (b * block);
            reported.push_back (now.atMs - before);
        }
    }

    REQUIRE (starts.size() == 4); // at 0.25 s and each 1.2 s after
    for (size_t i = 1; i < starts.size(); ++i)
        CHECK (std::abs (starts[i] - starts[i - 1] - rate * sounddelay::Click::periodMs / 1000) <= block);
    for (const auto late : reported)
        CHECK (late >= 0.0);
    CHECK (loudBlocks <= 4 * 4); // each is over in 30 ms
}

TEST_CASE ("sound delay: an output that isn't there isn't a Bluetooth one")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    CHECK_FALSE (sounddelay::isBluetooth ("No such output"));
}
