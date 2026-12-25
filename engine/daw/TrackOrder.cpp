#include "daw/TrackOrder.h"
#include "daw/Folders.h"
#include "daw/Outputs.h"
#include "daw/Sends.h"

namespace label::trackorder
{

const juce::StringArray& palette()
{
    static const juce::StringArray colours { "#5b8def", "#3ccf7a", "#e8b931", "#ef6b5b",
                                             "#b07cf0", "#3fc6d6", "#f08cc0", "#a3c95b" };
    return colours;
}

juce::String problemWith (const te::Edit& edit, te::Track& track, te::Track* before, te::FolderTrack* into)
{
    if (before == &track)
        return {};

    if ((before != nullptr && &before->edit != &edit) || (into != nullptr && &into->edit != &edit))
        return "That track isn't in this song.";

    auto* parent = before != nullptr ? folders::folderOf (*before) : into;

    if (parent != nullptr)
    {
        if (dynamic_cast<te::FolderTrack*> (&track) != nullptr)
            return "A folder can't go inside another folder.";

        if (auto* audio = dynamic_cast<te::AudioTrack*> (&track); audio != nullptr && sends::isBus (*audio))
            return "Buses stay outside folders (a bus already gathers what's sent to it).";

        // The folder's bus would hear the track, whose sound the bus drives already: a loop.
        if (auto* bus = sends::findBus (track.edit, outputs::savedBusOf (*parent)); bus != nullptr && outputs::reachedFrom (*bus, track))
            return track.getName() + " can't go into " + folders::nameOf (*parent) + ": the folder plays into " + bus->getName() + ", whose sound already reaches the track through a sidechain key.";
    }

    return {};
}

juce::String move (te::Edit& edit, te::Track& track, te::Track* before, te::FolderTrack* into)
{
    if (before == &track)
        return {};

    if (const auto problem = problemWith (edit, track, before, into); problem.isNotEmpty())
        return problem;

    // Before a track: Tracktion finds the track preceding it in that track's folder (the first
    // track of the song follows its tempo, marker and chord tracks, which stay first). Into a
    // folder: after its last track. To the end: after the last one at the top level.
    const auto destination = before != nullptr ? te::TrackInsertPoint (*before, true)
                           : into != nullptr   ? te::TrackInsertPoint (into, folders::tracksIn (*into).getLast())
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

juce::String setColour (te::Track& track, const juce::String& hex)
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
