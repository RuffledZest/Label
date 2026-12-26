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

    /** Markers kept for a clip whose file was missing when the song opened: saved again as they
        were, put back when the song next opens with the file there. Not part of the undo history. */
    const juce::Identifier keptProperty ("labelKeptWarp");

    /** The clip's warp manager, its state made first outside the undo history. Tracktion's
        manager makes its state (WARPTIME, its marker list and the file's two ends) through the
        undo manager the first time a clip asks for it, and is kept for the clip's life: undone,
        that state left the clip but the manager didn't, and later markers went into a list no
        longer in the clip. Made here, the state never leaves; marker changes stay undoable. */
    te::WarpTimeManager& managerFor (te::WaveAudioClip& clip)
    {
        auto warpTime = clip.state.getChildWithName (te::IDs::WARPTIME);
        if (! warpTime.isValid())
        {
            warpTime = juce::ValueTree (te::IDs::WARPTIME);
            clip.state.appendChild (warpTime, nullptr);
        }

        auto list = warpTime.getChildWithName (te::IDs::WARPMARKERS);
        if (! list.isValid())
        {
            list = juce::ValueTree (te::IDs::WARPMARKERS);
            warpTime.appendChild (list, nullptr);
        }

        if (list.getNumChildren() == 0)
        {
            // As Tracktion's own first use makes them: the file's start and end, pinned.
            const auto length = fileLength (clip);
            list.appendChild (te::createValueTree (te::IDs::WARPMARKER, te::IDs::sourceTime, 0.0, te::IDs::warpTime, 0.0), nullptr);
            list.appendChild (te::createValueTree (te::IDs::WARPMARKER, te::IDs::sourceTime, length, te::IDs::warpTime, length), nullptr);
            if (length > 0.0)
                warpTime.setProperty (te::IDs::warpEndMarkerTime, length, nullptr);
        }

        return clip.getWarpTimeManager();
    }

    std::vector<Marker> keptOf (const te::WaveAudioClip& clip)
    {
        std::vector<Marker> out;
        if (auto* list = clip.state[keptProperty].getArray())
            for (const auto& pair : *list)
                if (auto* m = pair.getArray(); m != nullptr && m->size() == 2)
                    out.push_back ({ (double) (*m)[0], (double) (*m)[1] });
        return out;
    }

    /** The markers that can be: in order, inside the file, each stretch (the last one to the file's end
        too) within the speeds a stretch can play at. */
    std::vector<Marker> playable (const std::vector<Marker>& markers, double length)
    {
        const auto inRange = [] (const Marker& a, const Marker& b)
        {
            const auto speed = (b.source - a.source) / (b.at - a.at);
            return b.at > a.at && speed >= minSpeed - 1.0e-9 && speed <= maxSpeed + 1.0e-9;
        };
        const Marker end { length, length };
        std::vector<Marker> kept;
        for (const auto& marker : markers)
        {
            const auto previous = kept.empty() ? Marker {} : kept.back();
            if (marker.source > previous.source + minGap && marker.source < length - minGap && inRange (previous, marker))
                kept.push_back (marker);
        }
        while (! kept.empty() && ! inRange (kept.back(), end))
            kept.pop_back();
        return kept;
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

double sourceOf (const te::WaveAudioClip& clip, double own)
{
    if (auto* m = managerOf (clip))
        return m->warpTimeToSourceTime (at (own)).inSeconds();
    return own;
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

juce::String begin (te::WaveAudioClip& clip)
{
    if (clip.getWarpTime())
        return {};

    // Tracktion warps only clips that follow the tempo: at the own tempo that keeps the
    // clip's speed, nothing changes.
    if (! cliptempo::follows (clip))
    {
        const auto songBpm = clip.edit.tempoSequence.getBpmAt (clip.getPosition().getStart());
        if (auto error = cliptempo::setFollows (clip, true, songBpm / cliptempo::speedOf (clip)); error.isNotEmpty())
            return error;
    }

    managerFor (clip);
    clip.setWarpTime (true);
    return {};
}

std::variant<int, juce::String> add (te::WaveAudioClip& clip, double source)
{
    if (auto error = checkAdd (clip, source); error.isNotEmpty())
        return error;
    if (auto error = begin (clip); error.isNotEmpty())
        return error;

    auto& m = managerFor (clip);
    const auto where = m.sourceTimeToWarpTime (at (source));
    return m.insertMarker ({ at (source), where }) - 1;
}

int replace (te::WaveAudioClip& clip, const std::vector<Marker>& markers)
{
    const auto kept = playable (markers, fileLength (clip));
    if (kept.empty())
        clear (clip);
    else if (auto* m = managerOf (clip))
    {
        m->removeAllMarkers();
        for (const auto& marker : kept)
            m->insertMarker ({ at (marker.source), at (marker.at) });
    }
    return (int) (markers.size() - kept.size());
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

std::vector<Marker> savedOf (const te::WaveAudioClip& clip)
{
    if (isOn (clip))
        return markersOf (clip);
    return keptOf (clip);
}

int restore (te::WaveAudioClip& clip, const std::vector<Marker>& markers)
{
    // (Tracktion remembers a file's length by its path, so a file gone since it was read still
    // has one: it's missing if it isn't there.)
    const auto length = clip.getOriginalFile().existsAsFile() ? fileLength (clip) : 0.0;
    if (length <= 0.0)
    {
        // The file is missing: nothing to warp, but the markers are kept for the next save.
        if (! markers.empty())
        {
            juce::Array<juce::var> list;
            for (const auto& marker : markers)
                list.add (juce::Array<juce::var> { marker.source, marker.at });
            clip.state.setProperty (keptProperty, list, nullptr);
        }
        return 0;
    }

    const auto kept = playable (markers, length);
    const auto leftOut = (int) (markers.size() - kept.size());
    if (kept.empty())
        return leftOut;

    managerFor (clip);
    clip.setWarpTime (true);
    auto& m = managerFor (clip);
    for (const auto& marker : kept)
        m.insertMarker ({ at (marker.source), at (marker.at) });
    return leftOut;
}

} // namespace label::warp
