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

} // namespace label::vocal
