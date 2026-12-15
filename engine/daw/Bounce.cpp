#include "daw/Bounce.h"
#include "daw/Automation.h"
#include "daw/Channel.h"
#include "daw/Instruments.h"
#include "daw/Sends.h"
#include "daw/TrackOrder.h"

namespace label::bounce
{

juce::String problemWith (te::AudioTrack& track)
{
    if (sends::isBus (track))
        return "A bus has no clips of its own: bounce the tracks that feed it.";

    if (track.getClips().isEmpty())
        return "That track has no clips to bounce.";

    return {};
}

juce::Range<double> rangeOf (te::AudioTrack& track, double tailSeconds)
{
    std::optional<juce::Range<double>> span;

    for (auto* clip : track.getClips())
    {
        const auto r = clip->getPosition().time;
        const juce::Range<double> clipSpan (r.getStart().inSeconds(), r.getEnd().inSeconds());
        span = span.has_value() ? span->getUnionWith (clipSpan) : clipSpan;
    }

    if (! span.has_value())
        return {};

    return span->withEnd (span->getEnd() + tailSeconds);
}

te::AudioTrack* addTrack (te::AudioTrack& from, const juce::File& audio, double startSeconds, juce::UndoManager* um)
{
    auto& edit = from.edit;
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint (from, false), nullptr); // below it, in its folder

    if (track == nullptr)
        return nullptr;

    instruments::setKind (*track, "audio");
    track->setName (from.getName() + " Bounce");
    trackorder::setColour (*track, trackorder::colourOf (from));

    const te::AudioFile file (edit.engine, audio);
    const auto length = file.getLength();
    track->insertWaveClip (from.getName() + " Bounce", audio,
                           { { tracktion::TimePosition::fromSeconds (startSeconds), tracktion::TimePosition::fromSeconds (startSeconds + length) }, {} },
                           false);

    // The fader and pan as they were, with their curves.
    if (auto* oldVp = from.getVolumePlugin())
    {
        if (auto* vp = track->getVolumePlugin())
        {
            const std::pair<te::AutomatableParameter*, te::AutomatableParameter*> pairs[] {
                { oldVp->volParam.get(), vp->volParam.get() },
                { oldVp->panParam.get(), vp->panParam.get() },
            };

            for (const auto& [was, now] : pairs)
            {
                automation::setPoints (*now, automation::pointsOf (*was), um);
                now->setParameter (automation::userValueOf (*was), juce::sendNotificationSync);
            }
        }
    }

    // Its sends: the same buses, levels, pre/post and curves.
    for (auto* send : sends::sendsOf (from))
    {
        if (auto* copy = sends::addSend (*track, send->getBusNumber(), send->getGainDb()))
        {
            if (channel::isPreFader (*send))
                channel::setPreFader (*copy, true, um);

            automation::setPoints (*copy->gain, automation::pointsOf (*send->gain), um);
        }
    }

    from.setMute (true);
    return track.get();
}

} // namespace label::bounce
