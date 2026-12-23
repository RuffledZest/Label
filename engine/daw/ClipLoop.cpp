#include "daw/ClipLoop.h"
#include "daw/ClipEdits.h"
#include "daw/MidiTakes.h"
#include "daw/Takes.h"
#include "daw/Vocals.h"
#include "daw/WarpMarkers.h"

namespace label::cliploop
{

using tracktion::BeatDuration;
using tracktion::BeatPosition;
using tracktion::TimeDuration;
using tracktion::TimePosition;

namespace
{
    constexpr double same = 1.0e-6;

    double beatsPerSecond (const te::Clip& clip)
    {
        return clip.edit.tempoSequence.getBeatsPerSecondAt (clip.getPosition().getStart());
    }

    /** The clip's offset in the loop's own unit. */
    double offsetOf (const te::Clip& clip)
    {
        const auto seconds = clip.getPosition().getOffset().inSeconds();
        return inBeats (clip) ? seconds * beatsPerSecond (clip) : seconds;
    }

    TimeDuration asOffset (const te::Clip& clip, double value)
    {
        return TimeDuration::fromSeconds (inBeats (clip) ? value / beatsPerSecond (clip) : value);
    }

    /** How long the clip is, in the loop's own unit. */
    double lengthOf (const te::Clip& clip)
    {
        const auto range = clip.getPosition().time;
        if (! inBeats (clip))
            return range.getLength().inSeconds();
        const auto& tempo = clip.edit.tempoSequence;
        return (tempo.toBeats (range.getEnd()) - tempo.toBeats (range.getStart())).inBeats();
    }

    /** The time this far (in the loop's unit) from a time in the song. */
    TimePosition after (const te::Clip& clip, TimePosition from, double distance)
    {
        if (! inBeats (clip))
            return from + TimeDuration::fromSeconds (distance);
        const auto& tempo = clip.edit.tempoSequence;
        return tempo.toTime (tempo.toBeats (from) + BeatDuration::fromBeats (distance));
    }

    void setPass (te::Clip& clip, double start, double length)
    {
        if (inBeats (clip))
            clip.setLoopRangeBeats ({ BeatPosition::fromBeats (start), BeatDuration::fromBeats (length) });
        else
            clip.setLoopRange ({ TimePosition::fromSeconds (start), TimeDuration::fromSeconds (length) });
    }

    double wrapped (double phase, double length)
    {
        phase = std::fmod (phase, length);
        if (phase < 0)
            phase += length;
        return phase > length - same || phase < same ? 0.0 : phase;
    }
}

bool inBeats (const te::Clip& clip)
{
    if (auto* audio = dynamic_cast<const te::AudioClipBase*> (&clip))
        return audio->getAutoTempo();
    return true;
}

std::optional<Loop> loopOf (const te::Clip& clip)
{
    if (! clip.isLooping())
        return {};
    if (inBeats (clip))
        return Loop { clip.getLoopStartBeats().inBeats(), clip.getLoopLengthBeats().inBeats(), offsetOf (clip) };
    return Loop { clip.getLoopStart().inSeconds(), clip.getLoopLength().inSeconds(), offsetOf (clip) };
}

juce::String problemWith (te::Clip& clip)
{
    if (auto* midi = dynamic_cast<te::MidiClip*> (&clip))
    {
        if (auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack()); track != nullptr && vocals::isVocal (*track))
            return "Vocal clips can't repeat. Duplicate the clip instead (Ctrl+D).";
        if (miditakes::count (*midi) > 1)
            return clip.getName() + " has takes, so it can't repeat. Choose Keep Only This Take in its takes menu first.";
        return {};
    }

    auto* wave = dynamic_cast<te::WaveAudioClip*> (&clip);
    if (wave == nullptr || takes::folderIdOf (clip).isNotEmpty())
        return "Take folders can't repeat. Flatten them first (in the Takes editor).";
    if (! warp::savedOf (*wave).empty())
        return "A clip with warp markers can't repeat. Remove them first (in its menu).";
    if (wave->getSourceLength() <= TimeDuration())
        return clip.getName() + " can't repeat: its file is missing or can't be read.";
    if (! wave->canLoop())
        return clip.getName() + " can't repeat: its file says it plays once (a one-shot).";
    return {};
}

void loopTo (te::Clip& clip, TimePosition end)
{
    const auto start = clip.getPosition().getStart();
    end = juce::jmax (end, start + TimeDuration::fromSeconds (0.01));

    if (! loops (clip))
    {
        if (end <= clip.getPosition().getEnd())
            return clip.setEnd (end, true);

        setPass (clip, offsetOf (clip), lengthOf (clip));
        clip.setOffset ({});
    }

    clip.setPosition ({ { start, end }, clip.getPosition().getOffset() });
    tidy (clip);
}

void place (te::Clip& clip, tracktion::TimeRange range, double offset)
{
    clip.setPosition ({ range, TimeDuration::fromSeconds (juce::jmax (0.0, offset)) });

    // Tracktion keeps an offset at 0 or more, so it is brought inside the pass first.
    if (const auto loop = loopOf (clip))
        clip.setOffset (asOffset (clip, wrapped (inBeats (clip) ? offset * beatsPerSecond (clip) : offset, loop->length)));

    tidy (clip);
}

tracktion::TimeRange loopedNoteTime (const te::MidiNote& note, const te::MidiClip& clip)
{
    return { note.getEditStartTime (clip), note.getEditEndTime (clip) };
}

TimePosition loopedEventTime (const te::MidiControllerEvent& event, const te::MidiClip& clip)
{
    const auto beat = event.getBeatPosition() + tracktion::toDuration (clip.getContentStartBeat());
    return clip.edit.tempoSequence.toTime (clip.getQuantisation().roundBeatToNearest (beat));
}

void restore (te::Clip& clip, const Loop& loop)
{
    if (! (loop.length > 0.001 && loop.length < 1.0e6) || ! (loop.start >= 0 && loop.start < 1.0e6))
        return;

    const auto place = clip.getPosition().time;
    auto* wave = dynamic_cast<te::WaveAudioClip*> (&clip);

    if (wave != nullptr && wave->getSourceLength() <= TimeDuration())
    {
        // Its file is missing (an unplugged drive): kept as it is for when it's found again.
        const auto beats = inBeats (clip);
        clip.state.setProperty (beats ? te::IDs::loopStartBeats : te::IDs::loopStart, loop.start, nullptr);
        clip.state.setProperty (beats ? te::IDs::loopLengthBeats : te::IDs::loopLength, loop.length, nullptr);
    }
    else if (problemWith (clip).isNotEmpty())
        return;
    else
        setPass (clip, loop.start, loop.length);

    clip.setPosition ({ place, asOffset (clip, wrapped (loop.phase, loop.length)) });
}

void tidy (te::Clip& clip)
{
    const auto loop = loopOf (clip);
    if (! loop.has_value())
        return;

    const auto phase = wrapped (loop->phase, loop->length);
    if (std::abs (phase - loop->phase) > 1.0e-9)
        clip.setOffset (asOffset (clip, phase));
    if (phase + lengthOf (clip) <= loop->length + same)
        stop (clip);
}

void stop (te::Clip& clip)
{
    const auto loop = loopOf (clip);
    if (! loop.has_value())
        return;

    const auto start = clip.getPosition().getStart();
    const auto end = juce::jmin (clip.getPosition().getEnd(), after (clip, start, loop->length - loop->phase));
    setPass (clip, 0, 0);
    clip.setPosition ({ { start, end }, asOffset (clip, loop->start + loop->phase) });
}

juce::Array<te::Clip*> separate (te::Clip& clip, juce::UndoManager* um)
{
    juce::Array<te::Clip*> pieces { &clip };

    while (loops (*pieces.getLast()))
    {
        auto& rest = *pieces.getLast();
        const auto loop = *loopOf (rest);
        const auto place = rest.getPosition().time;
        const auto cut = after (rest, place.getStart(), loop.length - loop.phase);
        auto* track = dynamic_cast<te::ClipTrack*> (rest.getTrack());

        // A last scrap too short to be a clip goes.
        if (track == nullptr || cut > place.getEnd() - TimeDuration::fromSeconds (0.002))
        {
            stop (rest);
            break;
        }

        auto* next = track->splitClip (rest, cut);
        if (next == nullptr)
        {
            stop (rest);
            break;
        }

        auto* left = dynamic_cast<te::AudioClipBase*> (&rest);
        auto* right = dynamic_cast<te::AudioClipBase*> (next);
        if (left != nullptr && right != nullptr)
            clipedits::afterSplit (*left, *right, um);

        tidy (rest);
        if (loops (*next))
        {
            next->setPosition ({ { cut, place.getEnd() }, {} }); // from the pass's start exactly
            tidy (*next);
        }
        pieces.add (next);
    }

    return pieces;
}

} // namespace label::cliploop
