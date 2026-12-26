#include "daw/AudioQuantize.h"

#include "daw/ClipLoop.h"
#include "daw/ClipTempo.h"
#include "daw/Takes.h"
#include "daw/Tempo.h"
#include "daw/WarpMarkers.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace label::audioquantize
{

namespace
{
    double beatAt (const te::Edit& edit, double seconds)
    {
        return edit.tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (seconds)).inBeats();
    }

    double secondsAt (const te::Edit& edit, double beat)
    {
        return edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds();
    }

    /** Between a clip's own time (as warp markers' `at`) and the song's beats, as the clip plays. */
    struct Placing
    {
        explicit Placing (const te::WaveAudioClip& c) : clip (c), follows (cliptempo::follows (c))
        {
            const auto position = clip.getPosition();
            if (follows)
            {
                // Its beats play on the song's, from where it starts.
                beatsPerSecond = cliptempo::bpmOf (clip) / 60.0 * tempo::denominatorOf (clip.edit) / 4.0;
                origin = clip.getStartBeat().inBeats() - clip.getOffsetInBeats().inBeats();
            }
            else
            {
                speed = cliptempo::speedOf (clip);
                origin = (position.getStart() - position.getOffset()).inSeconds();
            }
        }

        double beatOf (double own) const { return follows ? origin + own * beatsPerSecond : beatAt (clip.edit, origin + own / speed); }
        double ownOf (double beat) const { return follows ? (beat - origin) / beatsPerSecond : (secondsAt (clip.edit, beat) - origin) * speed; }

        const te::WaveAudioClip& clip;
        const bool follows;
        double beatsPerSecond = 1.0, speed = 1.0, origin = 0.0;
    };

    /** The grid line nearest a beat: lines start again at every bar (a bar of 7/8 in quarters has a short last one). */
    double nearestLine (const te::Edit& edit, double beat, double step)
    {
        const auto bar = edit.tempoSequence.toBarsAndBeats (tracktion::TimePosition::fromSeconds (secondsAt (edit, beat)));
        const auto start = beat - bar.beats.inBeats();
        const auto line = start + std::round ((beat - start) / step) * step;
        const auto next = start + bar.numerator;
        return line > next || std::abs (next - beat) < std::abs (line - beat) ? next : line;
    }

    /** Where `value` goes through a list of (from, to) points in order: straight lines between them. */
    double through (const std::vector<Move>& points, double value)
    {
        for (size_t i = 1; i < points.size(); ++i)
            if (value <= points[i].from || i + 1 == points.size())
            {
                const auto& a = points[i - 1];
                const auto& b = points[i];
                return b.from > a.from ? a.to + (value - a.from) * (b.to - a.to) / (b.from - a.from) : b.to;
            }
        return value;
    }
}

juce::String problemWith (const te::WaveAudioClip& clip)
{
    if (takes::folderIdOf (clip).isNotEmpty())
        return "Take folders can't be quantized. Flatten them first (in the Takes editor).";
    if (cliploop::loops (clip))
        return clip.getName() + " repeats. Choose Stop Repeating or Separate Repeats in its menu first.";
    if (clip.getIsReversed())
        return clip.getName() + " is reversed: a reversed clip can't have warp markers.";

    // It will follow the tempo at the tempo that keeps its speed (warp::begin), which has a range.
    if (! cliptempo::follows (clip))
        if (const auto own = clip.edit.tempoSequence.getBpmAt (clip.getPosition().getStart()) / cliptempo::speedOf (clip); own < cliptempo::minBpm || own > cliptempo::maxBpm)
            return "A clip's tempo is between " + juce::String (cliptempo::minBpm, 0) + " and " + juce::String (cliptempo::maxBpm, 0) + " BPM.";
    return {};
}

std::vector<Move> plan (const std::vector<Source>& sources, double step, double strength)
{
    if (sources.empty() || step <= 0.0)
        return {};

    const auto& edit = sources.front().clip->edit;
    std::vector<double> hits; // seconds in the song

    for (const auto& [clip, times] : sources)
    {
        const Placing placing (*clip);
        const auto played = clip->getPosition().time;
        for (const auto hit : times)
            if (const auto t = secondsAt (edit, placing.beatOf (warp::atOf (*clip, hit))); t >= played.getStart().inSeconds() - 1.0e-3 && t < played.getEnd().inSeconds())
                hits.push_back (t);
    }

    std::sort (hits.begin(), hits.end());

    // The hit closest to each line is the one that goes there.
    std::map<juce::int64, Move> lines; // by the line's place, to a thousandth of a beat
    const auto stepBeats = step * tempo::denominatorOf (edit) / 4.0;
    auto last = -1.0e9;

    for (const auto t : hits)
    {
        if (t - last < sameHitSeconds)
            continue;
        last = t;

        const Move move { beatAt (edit, t), nearestLine (edit, beatAt (edit, t), stepBeats) };
        const auto [found, isNew] = lines.try_emplace ((juce::int64) std::llround (move.to * 1000.0), move);
        if (! isNew && std::abs (move.to - move.from) < std::abs (found->second.to - found->second.from))
            found->second = move;
    }

    std::vector<Move> moves;
    for (const auto& [place, move] : lines)
        moves.push_back ({ move.from, move.from + (move.to - move.from) * juce::jlimit (0.0, 1.0, strength) });
    return moves;
}

double furthest (const te::Edit& edit, const std::vector<Move>& moves)
{
    double most = 0.0;
    for (const auto& move : moves)
        most = std::max (most, std::abs (secondsAt (edit, move.to) - secondsAt (edit, move.from)));
    return most;
}

juce::String apply (te::WaveAudioClip& clip, const std::vector<Move>& moves)
{
    // Which moments of its file the moves are about, before following the tempo changes where any plays.
    const auto length = te::AudioFile (clip.edit.engine, clip.getOriginalFile()).getLength();
    struct Pin { double source, own, to; };
    std::vector<Pin> pins;
    {
        const Placing before (clip);
        for (const auto& move : moves)
        {
            const auto own = before.ownOf (move.from);
            if (const auto source = warp::sourceOf (clip, own); source > warp::minGap && source < length - warp::minGap)
                pins.push_back ({ source, own, move.to });
        }
    }

    if (pins.empty())
        return {};
    if (const auto error = warp::begin (clip); error.isNotEmpty())
        return error;

    const Placing after (clip);
    std::vector<warp::Marker> markers;
    std::vector<Move> ways { { 0.0, 0.0 } }; // the clip's own time, before and after
    for (const auto& pin : pins)
    {
        markers.push_back ({ pin.source, after.ownOf (pin.to) });
        ways.push_back ({ pin.own, markers.back().at });
    }
    ways.push_back ({ length, length });

    // Its own markers move with the audio around them; one on a hit is the hit's.
    for (const auto& marker : warp::markersOf (clip))
        if (std::none_of (pins.begin(), pins.end(), [&] (const Pin& pin) { return std::abs (pin.source - marker.source) < 2.0 * warp::minGap; }))
            markers.push_back ({ marker.source, through (ways, marker.at) });

    std::sort (markers.begin(), markers.end(), [] (const auto& a, const auto& b) { return a.source < b.source; });
    warp::replace (clip, markers);
    return {};
}

} // namespace label::audioquantize
