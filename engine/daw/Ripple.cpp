#include "daw/Ripple.h"
#include "daw/ClipMove.h"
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

    // As many beats on (or back) as what is at `from` moves.
    const auto moved = [&] (double start) { return juce::jmax (0.0, clipmove::along (track.edit, start, from, from + by)); };

    // Ordinary clips (a take folder's clips are rebuilt when the folder is stored).
    for (auto* clip : juce::Array<te::Clip*> (track.getClips()))
    {
        if (takes::folderIdOf (*clip).isNotEmpty() || except.count (clip->itemID.toString()) > 0)
            continue;

        const auto start = clip->getPosition().getStart().inSeconds();

        if (start >= from - epsilon)
            clipmove::moveTo (*clip, tracktion::TimePosition::fromSeconds (moved (start)));
    }

    for (const auto& folder : takes::foldersOf (track))
        if (folder.start >= from - epsilon && except.count (folder.id) == 0)
            takes::store (track, takes::shifted (folder, moved (folder.start) - folder.start), um);
}

namespace
{
    /** Overlapping or touching spans on a track as one (their union), or what follows would move
        by the overlap twice. */
    std::vector<Span> merged (std::vector<Span> spans)
    {
        std::sort (spans.begin(), spans.end(), [] (const Span& a, const Span& b)
                   { return a.track != b.track ? a.track < b.track : a.start < b.start; });

        std::vector<Span> out;
        for (const auto& s : spans)
        {
            if (s.track == nullptr || s.end <= s.start)
                continue;

            if (! out.empty() && out.back().track == s.track && s.start <= out.back().end + epsilon)
                out.back().end = juce::jmax (out.back().end, s.end);
            else
                out.push_back (s);
        }
        return out;
    }
}

void closeGaps (std::vector<Span> spans, juce::UndoManager* um)
{
    // Later ones first, so each shift is measured in the song as it was.
    auto list = merged (std::move (spans));
    std::sort (list.begin(), list.end(), [] (const Span& a, const Span& b) { return a.start > b.start; });

    for (const auto& s : list)
        shift (*s.track, s.end, -(s.end - s.start), {}, um);
}

void openGaps (std::vector<Span> spans, juce::UndoManager* um)
{
    // Earlier ones first: each span is where it will be once all are open, so what lies between
    // two spans has already moved past the first when the second opens.
    auto list = merged (std::move (spans));
    std::sort (list.begin(), list.end(), [] (const Span& a, const Span& b) { return a.start < b.start; });

    for (const auto& s : list)
        shift (*s.track, s.start, s.end - s.start, {}, um);
}

} // namespace label::ripple
