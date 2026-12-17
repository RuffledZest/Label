#include "daw/WarpMarkers.h"

#include "daw/ClipTempo.h"

namespace label::warp
{

namespace
{
    tracktion::TimePosition at (double seconds) { return tracktion::TimePosition::fromSeconds (seconds); }

    /** The clip's warp markers, or null when warp time is off. Never makes the warp state of a
        clip that has none (Tracktion adds it to the clip's state on first use). */
    te::WarpTimeManager* managerOf (const te::WaveAudioClip& clip)
    {
        if (! clip.getWarpTime())
            return nullptr;
        return &clip.getWarpTimeManager();
    }

    double fileLength (const te::WaveAudioClip& clip)
    {
        return te::AudioFile (clip.edit.engine, clip.getOriginalFile()).getLength();
    }
}

bool isOn (const te::WaveAudioClip& clip)
{
    auto* m = managerOf (clip);
    return m != nullptr && m->getMarkers().size() > 2;
}

std::vector<Marker> markersOf (const te::WaveAudioClip& clip)
{
    std::vector<Marker> out;
    if (auto* m = managerOf (clip))
    {
        const auto& all = m->getMarkers();
        for (int i = 1; i < all.size() - 1; ++i)
            out.push_back ({ all[i]->sourceTime.inSeconds(), all[i]->warpTime.inSeconds() });
    }
    return out;
}

double atOf (const te::WaveAudioClip& clip, double source)
{
    if (auto* m = managerOf (clip))
        return m->sourceTimeToWarpTime (at (source)).inSeconds();
    return source;
}

juce::String checkAdd (const te::WaveAudioClip& clip, double source)
{
    if (clip.getIsReversed())
        return "A reversed clip can't have warp markers.";

    const auto length = fileLength (clip);
    if (length <= 0.0)
        return "The clip's file can't be read.";
    if (source < minGap || source > length - minGap)
        return "A warp marker goes inside the file, not at its start or end.";

    for (const auto& marker : markersOf (clip))
        if (std::abs (marker.source - source) < minGap)
            return "There's a warp marker there already.";

    return {};
}

std::variant<int, juce::String> add (te::WaveAudioClip& clip, double source)
{
    if (auto error = checkAdd (clip, source); error.isNotEmpty())
        return error;

    if (! clip.getWarpTime())
    {
        // Tracktion warps only clips that follow the tempo: at the own tempo that keeps the
        // clip's speed, nothing changes.
        if (! cliptempo::follows (clip))
        {
            const auto songBpm = clip.edit.tempoSequence.getBpmAt (clip.getPosition().getStart());
            if (auto error = cliptempo::setFollows (clip, true, songBpm / cliptempo::speedOf (clip)); error.isNotEmpty())
                return error;
        }

        clip.setWarpTime (true);
    }

    auto& m = clip.getWarpTimeManager();
    const auto where = m.sourceTimeToWarpTime (at (source));
    return m.insertMarker ({ at (source), where }) - 1;
}

double move (te::WaveAudioClip& clip, int index, double newAt)
{
    auto* m = managerOf (clip);
    if (m == nullptr || index < 0 || index + 2 >= m->getMarkers().size())
        return newAt;

    const auto& all = m->getMarkers();
    const auto& before = *all[index];
    const auto& marker = *all[index + 1];
    const auto& after = *all[index + 2];

    // A stretch of the file `s` seconds long plays over s / speed seconds.
    const auto sourceBefore = (marker.sourceTime - before.sourceTime).inSeconds();
    const auto sourceAfter = (after.sourceTime - marker.sourceTime).inSeconds();
    const auto lowest = std::max (before.warpTime.inSeconds() + sourceBefore / maxSpeed,
                                  after.warpTime.inSeconds() - sourceAfter / minSpeed);
    const auto highest = std::min (before.warpTime.inSeconds() + sourceBefore / minSpeed,
                                   after.warpTime.inSeconds() - sourceAfter / maxSpeed);
    const auto where = lowest <= highest ? juce::jlimit (lowest, highest, newAt) : marker.warpTime.inSeconds();

    return m->moveMarker (index + 1, at (where)).inSeconds();
}

void remove (te::WaveAudioClip& clip, int index)
{
    auto* m = managerOf (clip);
    if (m == nullptr || index < 0 || index + 2 >= m->getMarkers().size())
        return;

    m->removeMarker (index + 1);
    if (m->getMarkers().size() <= 2)
        clear (clip);
}

void clear (te::WaveAudioClip& clip)
{
    if (auto* m = managerOf (clip))
    {
        m->removeAllMarkers();
        clip.setWarpTime (false);
    }
}

void restore (te::WaveAudioClip& clip, const std::vector<Marker>& markers)
{
    const auto length = fileLength (clip);
    std::vector<Marker> kept;
    for (const auto& marker : markers)
    {
        const auto previous = kept.empty() ? Marker {} : kept.back();
        if (marker.source > previous.source + minGap && marker.at > previous.at && marker.source < length - minGap && marker.at < length)
            kept.push_back (marker);
    }

    if (kept.empty())
        return;

    clip.setWarpTime (true);
    auto& m = clip.getWarpTimeManager();
    for (const auto& marker : kept)
        m.insertMarker ({ at (marker.source), at (marker.at) });
}

} // namespace label::warp
