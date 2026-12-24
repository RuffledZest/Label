#include "daw/Bounce.h"
#include "daw/Automation.h"
#include "daw/Channel.h"
#include "daw/Instruments.h"
#include "daw/PlainAudio.h"
#include "daw/Sends.h"
#include "daw/Outputs.h"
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

juce::Range<double> rangeOf (te::AudioTrack& track)
{
    std::optional<juce::Range<double>> span;

    for (auto* clip : track.getClips())
    {
        const auto r = clip->getPosition().time;
        const juce::Range<double> clipSpan (r.getStart().inSeconds(), r.getEnd().inSeconds());
        span = span.has_value() ? span->getUnionWith (clipSpan) : clipSpan;
    }

    return span.value_or (juce::Range<double>());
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
    const tracktion::TimeRange range (tracktion::TimePosition::fromSeconds (startSeconds),
                                      tracktion::TimePosition::fromSeconds (startSeconds + file.getLength()));

    // As recorded: Tracktion would stretch a file whose name holds a tempo ("Kick 120 Bounce").
    if (auto clip = track->insertWaveClip (from.getName() + " Bounce", audio, { range, {} }, false))
        playAsRecorded (*clip, range);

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

    outputs::setSavedBus (*track, outputs::savedBusOf (from), um); // plays where it does
    outputs::sync (edit);

    // Its sends: the same buses, levels, pre/post and curves.
    for (auto* send : sends::sendsOf (from))
    {
        if (auto* copy = sends::addSend (*track, send->getBusNumber(), te::volumeFaderPositionToDB (automation::userValueOf (*send->gain))))
        {
            if (channel::isPreFader (*send))
                channel::setPreFader (*copy, true, um);

            automation::setPoints (*copy->gain, automation::pointsOf (*send->gain), um);
        }
    }

    // Muted (and its solo moved to the new track) through the state, so undo puts them back:
    // Tracktion's setMute and setSolo change them outside undo.
    if (from.isSolo (false))
    {
        from.state.setProperty (te::IDs::solo, false, um);
        track->state.setProperty (te::IDs::solo, true, um);
    }

    from.state.setProperty (te::IDs::mute, true, um);
    return track.get();
}

} // namespace label::bounce
