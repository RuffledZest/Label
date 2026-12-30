#include "daw/ValueSearch.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace label::valuesearch
{
namespace
{
    juce::String plain (const juce::String& s)
    {
        return s.replaceCharacter ((juce::juce_wchar) 0x2212, '-').removeCharacters (" \t").toLowerCase();
    }

    constexpr int coarse = 65;      // values asked for first on a smooth control
    constexpr int mostSteps = 257;  // a control with more is searched as a smooth one
}

bool read (const juce::String& shown, Reading& out)
{
    const auto s = plain (shown);
    auto at = 0;
    while (at < s.length() && ! juce::CharacterFunctions::isDigit (s[at]) && ! s.substring (at).startsWith ("inf"))
        ++at;
    if (at >= s.length())
        return false;

    const auto negative = at > 0 && s[at - 1] == '-';

    if (s.substring (at).startsWith ("inf"))
    {
        out.number = out.scaled = negative ? -1000.0 : 1000.0; // -inf dB: below anything a fader reads
        out.unit = s.substring (at + 3);
        return true;
    }

    auto end = at;
    while (end < s.length() && (juce::CharacterFunctions::isDigit (s[end]) || s[end] == '.' || s[end] == ','))
        ++end;

    auto number = s.substring (at, end).removeCharacters (",").getDoubleValue();
    if (s[end] == '/' && s.substring (end + 1).getDoubleValue() > 0) // a note length: 1/8
    {
        number /= s.substring (end + 1).getDoubleValue();
        ++end;
        while (end < s.length() && juce::CharacterFunctions::isDigit (s[end]))
            ++end;
    }

    out.number = out.scaled = negative ? -number : number;
    // What is before the number is part of its unit too: "L20" and "R20" aren't the same.
    out.unit = s.substring (0, negative ? at - 1 : at).removeCharacters ("+") + s.substring (end);

    if (out.unit == "khz" || out.unit == "k")   { out.scaled *= 1000.0; out.unit = out.unit == "k" ? "" : "hz"; }
    else if (out.unit == "ms")                  { out.scaled *= 0.001; out.unit = "s"; }
    else if (out.unit == "sec")                 out.unit = "s";
    return true;
}

Found find (const std::function<juce::String (float)>& textOf, const juce::String& wanted, int steps,
            const std::function<bool()>& shouldStop)
{
    struct Point { float value; juce::String shown; };

    const auto count = steps >= 2 && steps <= mostSteps ? steps : coarse;
    std::vector<Point> points;
    const auto stopped = [&] { return shouldStop != nullptr && shouldStop(); };
    const Found tooSlow { false, 0, {}, "The plugin took too long to answer. Try again, or set a value from 0 to 1." };

    for (int i = 0; i < count; ++i)
    {
        if (stopped())
            return tooSlow;
        const auto value = (float) i / (float) (count - 1);
        points.push_back ({ value, textOf (value).trim() });
    }

    // Word for word, which is how a named choice is given ("Low Pass", "1/8", "4:1").
    const auto want = plain (wanted);
    for (const auto& p : points)
        if (want.isNotEmpty() && plain (p.shown) == want)
            return { true, p.value, p.shown, {} };

    const auto choices = [&]
    {
        juce::StringArray all;
        for (const auto& p : points)
            if (p.shown.isNotEmpty())
                all.addIfNotAlreadyThere (p.shown);
        if (all.size() <= 24)
            return all.joinIntoString (", ");
        return all[0] + " to " + all[all.size() - 1];
    };

    Reading target;
    if (! read (wanted, target))
    {
        // Part of a name, if only one choice has it.
        juce::StringArray having;
        const Point* only = nullptr;
        for (const auto& p : points)
            if (want.isNotEmpty() && plain (p.shown).contains (want))
            {
                if (having.isEmpty())
                    only = &p;
                having.addIfNotAlreadyThere (p.shown);
            }

        if (having.size() == 1)
            return { true, only->value, only->shown, {} };
        return { false, 0, {}, "It can't read \"" + wanted + "\". It reads: " + choices() + "." };
    }

    // How far a value reads from the wanted one; nothing if it is in another unit.
    const auto distance = [&] (const juce::String& shown) -> std::optional<double>
    {
        Reading r;
        if (! read (shown, r))
            return {};
        if (target.unit.isEmpty())
            return r.number - target.number;
        if (r.unit.isEmpty())
            return r.number - target.number;
        if (r.unit != target.unit)
            return {};
        return r.scaled - target.scaled;
    };

    std::optional<Point> best;
    auto bestError = std::numeric_limits<double>::max();
    const auto consider = [&] (const Point& p, std::optional<double> d)
    {
        if (d.has_value() && std::abs (*d) < bestError)
        {
            bestError = std::abs (*d);
            best = p;
        }
    };

    std::vector<std::optional<double>> away;
    for (const auto& p : points)
    {
        away.push_back (distance (p.shown));
        consider (p, away.back());
    }

    if (! best.has_value())
        return { false, 0, {}, "It can't read \"" + wanted + "\". It reads: " + choices() + "." };

    // Between two neighbours that read either side of it: halve the way there.
    auto between = false;
    for (size_t i = 0; i + 1 < points.size() && ! between; ++i)
    {
        if (! away[i].has_value() || ! away[i + 1].has_value() || *away[i] * *away[i + 1] > 0)
            continue;

        between = true;
        if (count == steps)
            break; // it has no values in between

        auto low = points[i].value, high = points[i + 1].value;
        const auto rising = *away[i] < *away[i + 1];
        for (int n = 0; n < 20 && bestError > 0; ++n)
        {
            if (stopped())
                return tooSlow;
            const auto middle = (low + high) * 0.5f;
            const Point p { middle, textOf (middle).trim() };
            const auto d = distance (p.shown);
            consider (p, d);
            if (! d.has_value())
                break;
            ((*d < 0) == rising ? low : high) = middle;
        }
    }

    // Beyond either end: say what it goes to rather than quietly stopping there.
    if (! between && bestError > 0)
        return { false, 0, {}, "It can't read \"" + wanted + "\". It goes from " + points.front().shown + " to " + points.back().shown + "." };

    return { true, best->value, best->shown, {} };
}

} // namespace label::valuesearch
