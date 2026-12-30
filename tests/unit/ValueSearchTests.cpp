#include "TestHelpers.h"

#include "daw/ValueSearch.h"

#include <cmath>

using namespace label;

namespace
{
    juce::String decibels (float v)     { return juce::String (-24.0 + 36.0 * v, 1) + " dB"; }
    /** 20 Hz to 20 kHz, as many equalizers write it. */
    juce::String frequency (float v)
    {
        const auto hz = 20.0 * std::pow (1000.0, (double) v);
        return hz < 1000.0 ? juce::String (hz, 0) + " Hz" : juce::String (hz / 1000.0, 2) + " kHz";
    }
    const auto never = [] { return false; };
}

TEST_CASE ("value search: a shown value is read with its unit")
{
    valuesearch::Reading r;
    REQUIRE (valuesearch::read ("1.20 kHz", r));
    CHECK (r.scaled == doctest::Approx (1200));
    CHECK (r.unit == "hz");
    REQUIRE (valuesearch::read (juce::String::fromUTF8 ("\xe2\x88\x92""12.5 dB"), r));
    CHECK (r.number == doctest::Approx (-12.5));
    REQUIRE (valuesearch::read ("250ms", r));
    CHECK (r.scaled == doctest::Approx (0.25));
    REQUIRE (valuesearch::read ("1/8", r));
    CHECK (r.number == doctest::Approx (0.125));
    REQUIRE (valuesearch::read ("-inf dB", r));
    CHECK (r.number < -200);
    CHECK_FALSE (valuesearch::read ("Low Pass", r));
}

TEST_CASE ("value search: a smooth control is set to what it should read")
{
    auto f = valuesearch::find (decibels, "-7.3 dB", 0, never);
    REQUIRE_MESSAGE (f.ok, f.error);
    CHECK (f.shown == "-7.3 dB");
    CHECK (f.value == doctest::Approx ((24.0 - 7.3) / 36.0).epsilon (0.01));

    // Across a change of unit, and asked for in the other one.
    f = valuesearch::find (frequency, "3500 Hz", 0, never);
    REQUIRE_MESSAGE (f.ok, f.error);
    CHECK (f.shown == "3.50 kHz");
    f = valuesearch::find (frequency, "0.25 kHz", 0, never);
    REQUIRE_MESSAGE (f.ok, f.error);
    CHECK (f.shown == "250 Hz");

    // One that falls as it goes up.
    f = valuesearch::find ([] (float v) { return juce::String (100.0 - 100.0 * v, 1) + " %"; }, "30%", 0, never);
    REQUIRE_MESSAGE (f.ok, f.error);
    CHECK (f.value == doctest::Approx (0.7).epsilon (0.01));
}

TEST_CASE ("value search: a named choice, in full or in part")
{
    const juce::StringArray types { "Low Pass", "High Pass", "Band Pass", "Notch" };
    const auto textOf = [&] (float v) { return types[juce::roundToInt (v * 3)]; };

    auto f = valuesearch::find (textOf, "high pass", 4, never);
    REQUIRE (f.ok);
    CHECK (f.value == doctest::Approx (1.0 / 3.0));
    CHECK (valuesearch::find (textOf, "band", 4, never).shown == "Band Pass");

    f = valuesearch::find (textOf, "pass", 4, never); // three of them
    CHECK_FALSE (f.ok);
    CHECK (f.error.contains ("Low Pass, High Pass, Band Pass, Notch"));
}

TEST_CASE ("value search: a stepped control goes to its nearest step")
{
    const juce::StringArray ratios { "1:1", "2:1", "4:1", "8:1", "20:1" };
    const auto textOf = [&] (float v) { return ratios[juce::roundToInt (v * 4)]; };
    CHECK (valuesearch::find (textOf, "4:1", 5, never).value == doctest::Approx (0.5));
    CHECK (valuesearch::find (textOf, "5", 5, never).shown == "4:1");
}

TEST_CASE ("value search: out of reach, in another unit, or too slow says so")
{
    auto f = valuesearch::find (decibels, "-60 dB", 0, never);
    CHECK_FALSE (f.ok);
    CHECK (f.error.contains ("-24.0 dB to 12.0 dB"));
    CHECK_FALSE (valuesearch::find (decibels, "300 Hz", 0, never).ok);

    int asked = 0;
    f = valuesearch::find ([&] (float v) { ++asked; return decibels (v); }, "0 dB", 0, [&] { return asked >= 3; });
    CHECK_FALSE (f.ok);
    CHECK (asked == 3);
    CHECK (f.error.contains ("too long"));
}
