#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"

namespace label::clipstretch
{

namespace
{
    constexpr auto bestMode = te::TimeStretcher::signalsmithDefault;
    constexpr auto fasterMode = te::TimeStretcher::signalsmithCheaper;

    /** Tracktion stretches a clip whose speed isn't 1 only with a stretcher chosen; without one it
        resamples (the pitch moves with the speed). */
    void chooseStretcher (te::WaveAudioClip& clip)
    {
        const auto mode = clip.getTimeStretchMode();
        if (mode != bestMode && mode != fasterMode)
            clip.setTimeStretchMode (bestMode);
    }

    juce::String speedRange()
    {
        return "A clip's speed is between " + juce::String (minSpeed * 100.0, 0) + "% and " + juce::String (maxSpeed * 100.0, 0) + "%.";
    }
}

double speedOf (const te::WaveAudioClip& clip)
{
    return cliptempo::follows (clip) ? 1.0 : clip.getSpeedRatio();
}

double pitchOf (const te::WaveAudioClip& clip)
{
    return (double) clip.getPitchChange();
}

Quality qualityOf (const te::WaveAudioClip& clip)
{
    return clip.getTimeStretchMode() == fasterMode ? Quality::faster : Quality::best;
}

juce::String nameOf (Quality q)
{
    return q == Quality::faster ? "faster" : "best";
}

std::optional<Quality> qualityNamed (const juce::String& name)
{
    if (name == "best")   return Quality::best;
    if (name == "faster") return Quality::faster;
    return std::nullopt;
}

juce::String checkSpeed (const te::WaveAudioClip& clip, double speed)
{
    if (cliptempo::follows (clip))
        return juce::String::fromUTF8 ("The clip follows the song's tempo: its speed comes from the tempo. Set the tempo it was played at (Clip Tempo\xe2\x80\xa6) instead.");

    if (! (speed >= minSpeed - 1.0e-9 && speed <= maxSpeed + 1.0e-9))
        return speedRange();

    return {};
}

juce::String setSpeed (te::WaveAudioClip& clip, double speed)
{
    if (const auto error = checkSpeed (clip, speed); error.isNotEmpty())
        return error;

    speed = juce::jlimit (minSpeed, maxSpeed, speed);
    const auto old = clip.getSpeedRatio();
    if (std::abs (old - speed) < 1.0e-9)
        return {};

    // The same part of the file: at the new speed it lasts old / new times as long.
    const auto position = clip.getPosition();
    const auto scale = old / speed;

    chooseStretcher (clip);
    clip.setSpeedRatio (speed);
    clip.setPosition ({ { position.getStart(), position.getStart() + position.getLength() * scale }, position.getOffset() * scale });
    return {};
}

juce::String checkStretch (const te::WaveAudioClip& clip, tracktion::TimeRange range)
{
    const auto oldLength = clip.getPosition().getLength().inSeconds();
    const auto newLength = range.getLength().inSeconds();

    if (oldLength <= 0.0 || newLength < 0.01 || range.getStart() < tracktion::TimePosition())
        return "A clip can't be stretched to nothing.";

    const auto scale = newLength / oldLength;

    if (cliptempo::follows (clip))
    {
        // Its own tempo is set through its file's length (cliptempo::setFollows).
        const auto info = const_cast<te::WaveAudioClip&> (clip).getAudioFile().getInfo();
        if (info.sampleRate <= 0.0 || info.lengthInSamples <= 0)
            return "The clip's file can't be read, so it can't be stretched while it follows the tempo.";

        // Longer on the timeline at the same song tempo: its file was played faster than taken.
        const auto bpm = cliptempo::bpmOf (clip) * scale;
        if (bpm < cliptempo::minBpm - 1.0e-9 || bpm > cliptempo::maxBpm + 1.0e-9)
            return "That stretch would take the clip's own tempo outside "
                   + juce::String (cliptempo::minBpm, 0) + " to " + juce::String (cliptempo::maxBpm, 0) + " BPM.";
        return {};
    }

    const auto speed = clip.getSpeedRatio() / scale;
    if (speed < minSpeed - 1.0e-9 || speed > maxSpeed + 1.0e-9)
        return "That stretch would take the clip's speed outside " + juce::String (minSpeed * 100.0, 0) + "% to "
               + juce::String (maxSpeed * 100.0, 0) + "%.";
    return {};
}

juce::String stretchTo (te::WaveAudioClip& clip, tracktion::TimeRange range)
{
    if (const auto error = checkStretch (clip, range); error.isNotEmpty())
        return error;

    const auto position = clip.getPosition();
    const auto scale = range.getLength().inSeconds() / position.getLength().inSeconds();

    if (cliptempo::follows (clip))
    {
        const auto bpm = juce::jlimit (cliptempo::minBpm, cliptempo::maxBpm, cliptempo::bpmOf (clip) * scale);
        if (const auto error = cliptempo::setFollows (clip, true, bpm); error.isNotEmpty())
            return error;
    }
    else
    {
        const auto speed = clip.getSpeedRatio() / scale;
        chooseStretcher (clip);
        clip.setSpeedRatio (juce::jlimit (minSpeed, maxSpeed, speed));
    }

    // Exactly the range asked for (the tempo or speed above gives it, up to rounding), and the
    // offset scaled with it so the clip starts at the same moment of its file.
    clip.setPosition ({ range, position.getOffset() * scale });
    return {};
}

juce::String checkPitch (double semitones)
{
    if (! (std::abs (semitones) <= maxSemitones + 1.0e-9))
        return "A clip's pitch change is between -" + juce::String (maxSemitones, 0) + " and +" + juce::String (maxSemitones, 0) + " semitones.";
    return {};
}

juce::String setPitch (te::WaveAudioClip& clip, double semitones)
{
    if (const auto error = checkPitch (semitones); error.isNotEmpty())
        return error;

    semitones = juce::jlimit (-maxSemitones, maxSemitones, semitones);

    // Hundredths of a semitone (cents) are as fine as it goes; tiny leftovers count as none.
    const auto rounded = std::round (semitones * 100.0) / 100.0;

    if (rounded != 0.0)
        chooseStretcher (clip);

    clip.setPitchChange ((float) rounded);
    return {};
}

void setQuality (te::WaveAudioClip& clip, Quality q)
{
    clip.setTimeStretchMode (q == Quality::faster ? fasterMode : bestMode);
}

} // namespace label::clipstretch
