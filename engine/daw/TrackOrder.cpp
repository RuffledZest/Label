#include "daw/TrackOrder.h"

namespace label::trackorder
{

const juce::StringArray& palette()
{
    static const juce::StringArray colours { "#5b8def", "#3ccf7a", "#e8b931", "#ef6b5b",
                                             "#b07cf0", "#3fc6d6", "#f08cc0", "#a3c95b" };
    return colours;
}

juce::String move (te::Edit& edit, te::AudioTrack& track, te::AudioTrack* before)
{
    if (before == &track)
        return {};

    if (before != nullptr && &before->edit != &edit)
        return "That track isn't in this song.";

    // Before a track: Tracktion finds the track preceding it (the first audio track follows the
    // song's tempo, marker and chord tracks, which stay first). To the end: after the last one.
    const auto destination = before != nullptr ? te::TrackInsertPoint (*before, true)
                                               : te::TrackInsertPoint::getEndOfTracks (edit);
    edit.moveTrack (&track, destination);
    return {};
}

std::optional<juce::Colour> parseColour (const juce::String& hex)
{
    const auto digits = hex.trim().trimCharactersAtStart ("#");

    if (digits.length() != 6 || ! digits.containsOnly ("0123456789abcdefABCDEF"))
        return std::nullopt;

    return juce::Colour ((juce::uint32) (0xff000000u | (juce::uint32) digits.getHexValue32()));
}

juce::String setColour (te::AudioTrack& track, const juce::String& hex)
{
    const auto colour = parseColour (hex);

    if (! colour)
        return "A track colour is #rrggbb.";

    track.setColour (*colour);
    return {};
}

juce::String colourOf (const te::Track& track)
{
    return "#" + track.getColour().toDisplayString (false).toLowerCase();
}

} // namespace label::trackorder
