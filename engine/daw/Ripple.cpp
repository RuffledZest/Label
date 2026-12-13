#include "daw/Ripple.h"
#include "daw/Takes.h"

namespace label::ripple
{

namespace
{
    const juce::Identifier rippleProperty ("labelRipple");
    constexpr double epsilon = 1.0e-6;
}

bool isOn (const te::Edit& edit)
{
    return (bool) edit.state.getProperty (rippleProperty, false);
}

void setOn (te::Edit& edit, bool on)
{
    if (on)
        edit.state.setProperty (rippleProperty, true, nullptr);
    else
        edit.state.removeProperty (rippleProperty, nullptr);
}

void shift (te::AudioTrack& track, double from, double by, const std::set<juce::String>& except, juce::UndoManager* um)
{
    if (std::abs (by) < epsilon)
        return;

    // Ordinary clips (a take folder's clips are rebuilt when the folder is stored).
    for (auto* clip : juce::Array<te::Clip*> (track.getClips()))
    {
        if (takes::folderIdOf (*clip).isNotEmpty() || except.count (clip->itemID.toString()) > 0)
            continue;

        const auto start = clip->getPosition().getStart().inSeconds();

        if (start >= from - epsilon)
            clip->setStart (tracktion::TimePosition::fromSeconds (juce::jmax (0.0, start + by)), false, true);
    }

    for (const auto& folder : takes::foldersOf (track))
        if (folder.start >= from - epsilon && except.count (folder.id) == 0)
            takes::store (track, takes::shifted (folder, juce::jmax (-folder.start, by)), um);
}

void closeGaps (std::vector<Span> spans, juce::UndoManager* um)
{
    // Overlapping or touching spans on a track close as one (their union), or what follows would
    // move by the overlap twice.
    std::sort (spans.begin(), spans.end(), [] (const Span& a, const Span& b)
               { return a.track != b.track ? a.track < b.track : a.start < b.start; });

    std::vector<Span> merged;
    for (const auto& s : spans)
    {
        if (s.track == nullptr || s.end <= s.start)
            continue;

        if (! merged.empty() && merged.back().track == s.track && s.start <= merged.back().end + epsilon)
            merged.back().end = juce::jmax (merged.back().end, s.end);
        else
            merged.push_back (s);
    }

    // Later ones first, so each shift is measured in the song as it was.
    std::sort (merged.begin(), merged.end(), [] (const Span& a, const Span& b) { return a.start > b.start; });

    for (const auto& s : merged)
        shift (*s.track, s.end, -(s.end - s.start), {}, um);
}

} // namespace label::ripple
