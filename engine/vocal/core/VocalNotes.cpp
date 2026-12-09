#include "vocal/core/VocalNotes.h"

namespace label::vocal
{

float Curve::valueAt (double t) const
{
    if (points.empty() || t < points.front().first || t > points.back().first)
        return 0.0f;

    // The first point after t; t lies between it and the one before.
    const auto after = std::upper_bound (points.begin(), points.end(), t, [] (double time, const auto& p) { return time < p.first; });

    if (after == points.end())
        return points.back().second;

    const auto& [t1, v1] = *after;
    const auto& [t0, v0] = *std::prev (after);
    return t1 > t0 ? v0 + (v1 - v0) * (float) ((t - t0) / (t1 - t0)) : v1;
}

Curve Curve::slice (double from, double to) const
{
    Curve result;

    if (points.empty())
        return result;

    // One point either side of the range keeps the lines that cross its edges.
    auto first = std::lower_bound (points.begin(), points.end(), from, [] (const auto& p, double time) { return p.first < time; });
    auto last = std::upper_bound (points.begin(), points.end(), to, [] (double time, const auto& p) { return time < p.first; });

    if (first != points.begin())
        --first;

    if (last != points.end())
        ++last;

    // A curve that ends before the range or starts after it is 0 throughout it.
    if (std::prev (last)->first >= from && first->first <= to)
        result.points.assign (first, last);

    return result;
}

Expression Expression::slice (double from, double to) const
{
    Expression result;
    result.strength = strength;

    for (size_t i = 0; i < curves.size(); ++i)
        result.curves[i] = curves[i].slice (from, to);

    return result;
}

std::vector<SoundEdit> SoundEdits::forLyric (const juce::String& noteLyric) const
{
    return noteLyric.trim() == lyric.trim() ? sounds : std::vector<SoundEdit>();
}

namespace
{
    float clampOffset (double ms)
    {
        return std::isfinite (ms) ? (float) juce::jlimit ((double) -maxSoundOffsetMs, (double) maxSoundOffsetMs, ms) : 0.0f;
    }

    /** Aliases are short; a longer string isn't one (and isn't kept). */
    juce::String cleanSound (const juce::String& s)
    {
        const auto trimmed = s.trim();
        return trimmed.length() <= 64 ? trimmed : juce::String();
    }
}

void writeSoundEdits (const SoundEdits& edits, juce::DynamicObject& note)
{
    auto sounds = edits.sounds;

    if (sounds.size() > maxSoundsPerNote)
        sounds.resize (maxSoundsPerNote);

    while (! sounds.empty() && sounds.back().isAutomatic())
        sounds.pop_back();

    if (sounds.empty())
        return;

    juce::Array<juce::var> list;

    for (const auto& e : sounds)
    {
        auto* o = new juce::DynamicObject();

        if (const auto sound = cleanSound (e.sound); sound.isNotEmpty())
            o->setProperty ("sound", sound);

        if (const auto lead = clampOffset (e.leadMs); lead != 0)
            o->setProperty ("lead", lead);

        if (const auto overlap = clampOffset (e.overlapMs); overlap != 0)
            o->setProperty ("overlap", overlap);

        list.add (juce::var (o));
    }

    note.setProperty ("sounds", list);
    note.setProperty ("soundsFor", edits.lyric.trim());
}

SoundEdits readSoundEdits (const juce::var& note)
{
    SoundEdits edits;
    const auto* list = note["sounds"].getArray();

    if (list == nullptr)
        return edits;

    const auto number = [] (const juce::var& v) { return v.isDouble() || v.isInt() || v.isInt64() ? (double) v : 0.0; };

    for (const auto& e : *list)
    {
        if (edits.sounds.size() >= maxSoundsPerNote)
            break;

        edits.sounds.push_back ({ e["sound"].isString() ? cleanSound (e["sound"].toString()) : juce::String(),
                                  clampOffset (number (e["lead"])), clampOffset (number (e["overlap"])) });
    }

    while (! edits.sounds.empty() && edits.sounds.back().isAutomatic())
        edits.sounds.pop_back();

    if (! edits.sounds.empty())
        edits.lyric = note["soundsFor"].toString().trim();

    return edits;
}

} // namespace label::vocal
