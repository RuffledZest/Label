#include "daw/ClipTempo.h"

namespace label::cliptempo
{

namespace
{
    double songBpmAt (const te::WaveAudioClip& clip)
    {
        return clip.edit.tempoSequence.getBpmAt (clip.getPosition().getStart());
    }

    bool inRange (double bpm)
    {
        return bpm >= minBpm && bpm <= maxBpm;
    }
}

bool follows (const te::WaveAudioClip& clip)
{
    return clip.getAutoTempo();
}

double bpmOf (const te::WaveAudioClip& clip)
{
    auto& c = const_cast<te::WaveAudioClip&> (clip);
    return c.getLoopInfo().getBpm (c.getAudioFile().getInfo());
}

double speedOf (const te::WaveAudioClip& clip)
{
    return follows (clip) ? songBpmAt (clip) / bpmOf (clip) : 1.0;
}

std::optional<double> fileBpm (const te::WaveAudioClip& clip)
{
    const auto info = const_cast<te::WaveAudioClip&> (clip).getAudioFile().getInfo();
    if (info.loopInfo.getNumBeats() <= 0)
        return {};

    const auto bpm = info.loopInfo.getBpm (info);
    return inRange (bpm) ? std::optional<double> (bpm) : std::nullopt;
}

juce::String setFollows (te::WaveAudioClip& clip, bool on, std::optional<double> bpm)
{
    if (bpm.has_value() && ! inRange (*bpm))
        return "A clip's tempo is between " + juce::String (minBpm, 0) + " and " + juce::String (maxBpm, 0) + " BPM.";

    const auto info = clip.getAudioFile().getInfo();
    if (info.sampleRate <= 0.0 || info.lengthInSamples <= 0)
        return "The clip's file can't be read, so it can't follow the tempo.";

    const auto song = songBpmAt (clip);
    const auto following = clip.getAutoTempo();

    // The stretch of the file the clip plays now, in the file's own seconds.
    const auto position = clip.getPosition();
    const auto nowScale = following ? song / bpmOf (clip) : 1.0;
    const auto fileLength = position.getLength().inSeconds() * nowScale;
    const auto fileOffset = position.getOffset().inSeconds() * nowScale;

    if (on)
    {
        const auto own = bpm.has_value() ? *bpm : (following ? bpmOf (clip) : fileBpm (clip).value_or (song));
        if (! inRange (own))
            return "A clip's tempo is between " + juce::String (minBpm, 0) + " and " + juce::String (maxBpm, 0) + " BPM.";

        clip.getLoopInfo().setBpm (own, info);
        if (! following)
            clip.setAutoTempo (true);

        // A file played at `own` lasts own / song times as long at the song's tempo.
        const auto scale = own / song;
        clip.setPosition ({ { position.getStart(), position.getStart() + tracktion::TimeDuration::fromSeconds (fileLength * scale) },
                            tracktion::TimeDuration::fromSeconds (fileOffset * scale) });
        return {};
    }

    if (! following)
        return {};

    clip.setAutoTempo (false);
    clip.setPosition ({ { position.getStart(), position.getStart() + tracktion::TimeDuration::fromSeconds (fileLength) },
                        tracktion::TimeDuration::fromSeconds (fileOffset) });
    return {};
}

bool followIfLoop (te::WaveAudioClip& clip)
{
    if (! fileBpm (clip).has_value())
        return false;

    return setFollows (clip, true).isEmpty();
}

} // namespace label::cliptempo
