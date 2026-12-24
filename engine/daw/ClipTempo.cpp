#include "daw/ClipTempo.h"
#include "daw/Tempo.h"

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

double minBpmToReverse (const te::Edit& edit)
{
    return 60.0 * 4.0 / tempo::denominatorOf (edit);
}

bool follows (const te::WaveAudioClip& clip)
{
    return clip.getAutoTempo();
}

namespace
{
    /** Quarter notes in one of the song's beats. A tempo counts quarter notes, but Tracktion plays a
        clip's beats on the song's, which are eighths in 6/8. */
    double quartersPerBeat (const te::WaveAudioClip& clip)
    {
        return 4.0 / tempo::denominatorOf (clip.edit);
    }

    double loopBpm (const te::WaveAudioClip& clip)
    {
        auto& c = const_cast<te::WaveAudioClip&> (clip);
        return c.getLoopInfo().getBpm (c.getAudioFile().getInfo()) * quartersPerBeat (clip);
    }
}

double bpmOf (const te::WaveAudioClip& clip)
{
    // Tracktion keeps a tempo for every clip, worked out when it was put on the track (so it
    // depends on the song's tempo then): only a following clip's is its own.
    // A clip played faster or slower (its own speed, daw/ClipStretch) would follow at the tempo
    // that keeps it sounding as it does.
    return follows (clip) ? loopBpm (clip) : fileBpm (clip).value_or (songBpmAt (clip) / clip.getSpeedRatio());
}

double speedOf (const te::WaveAudioClip& clip)
{
    return follows (clip) ? songBpmAt (clip) / bpmOf (clip) : clip.getSpeedRatio();
}

std::optional<double> fileBpm (const te::WaveAudioClip& clip)
{
    // Loop data in the file itself (an ACID chunk), not a tempo Tracktion read from its name
    // ("Kick 120bpm.wav" plays as recorded), and not a one-shot.
    const auto info = const_cast<te::WaveAudioClip&> (clip).getAudioFile().getInfo();
    if (! info.metadata.containsKey (juce::WavAudioFormat::acidBeats) || ! info.loopInfo.isLoopable())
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
    const auto nowScale = speedOf (clip);
    const auto fileLength = position.getLength().inSeconds() * nowScale;
    const auto fileOffset = position.getOffset().inSeconds() * nowScale;

    if (on)
    {
        const auto own = bpm.has_value() ? *bpm : bpmOf (clip);
        if (! inRange (own))
            return "A clip's tempo is between " + juce::String (minBpm, 0) + " and " + juce::String (maxBpm, 0) + " BPM.";

        // Its file's length in the song's beats at that tempo (LoopInfo::setBpm refuses some tempos and rounds
        // a short file up to a beat, which would leave the clip's length and its stretch apart).
        const auto before = clip.getLoopInfo().getNumBeats();
        clip.getLoopInfo().setNumBeats (own / quartersPerBeat (clip) * (double) info.lengthInSamples / info.sampleRate / 60.0);
        if (std::abs (loopBpm (clip) - own) > 0.01)
        {
            clip.getLoopInfo().setNumBeats (before);
            return "The clip's tempo couldn't be set to " + juce::String (own, 2) + " BPM.";
        }

        if (! following)
        {
            // Its own speed (daw/ClipStretch) is replaced by the tempo's.
            clip.setSpeedRatio (1.0);
            clip.setAutoTempo (true);
        }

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
