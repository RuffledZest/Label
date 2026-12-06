#include "daw/SongEnd.h"

namespace label::songend
{

namespace
{
    // Stored on the edit's own state, so undo, "unsaved changes" and project.json see them.
    const juce::Identifier endId ("labelSongEnd");
    const juce::Identifier loopId ("labelLoop");
    const juce::Identifier rangeStartId ("labelRangeStart"), rangeEndId ("labelRangeEnd");
    const juce::Identifier punchId ("labelPunch");

    constexpr double minimumEnd = 0.25;
}

std::optional<double> manualEnd (const te::Edit& edit)
{
    const auto value = edit.state.getProperty (endId);

    if (value.isVoid())
        return std::nullopt;

    return juce::jmax (minimumEnd, (double) value);
}

void setManualEnd (te::Edit& edit, std::optional<double> seconds, juce::UndoManager* um)
{
    if (seconds.has_value())
        edit.state.setProperty (endId, juce::jlimit (minimumEnd, 24.0 * 3600.0, *seconds), um);
    else
        edit.state.removeProperty (endId, um);
}

double effectiveEnd (const te::Edit& edit)
{
    if (const auto end = manualEnd (edit))
        return *end;

    if (const auto length = edit.getLength().inSeconds(); length > 0)
        return length + autoPaddingSeconds;

    return edit.tempoSequence.toTime (tracktion::tempo::BarsAndBeats { 4, {} }).inSeconds();
}

bool isLooping (const te::Edit& edit)
{
    return (bool) edit.state.getProperty (loopId, true);
}

void setLooping (te::Edit& edit, bool on)
{
    edit.state.setProperty (loopId, on, nullptr);
}

bool isMetronomeOn (const te::Edit& edit)
{
    return edit.clickTrackEnabled.get();
}

void setMetronome (te::Edit& edit, bool on)
{
    edit.clickTrackEnabled = on;
}

bool isCountInOn (const te::Edit& edit)
{
    return edit.getCountInMode() != te::Edit::CountIn::none;
}

void setCountIn (te::Edit& edit, bool on)
{
    edit.setCountInMode (on ? te::Edit::CountIn::oneBar : te::Edit::CountIn::none);
}

std::optional<juce::Range<double>> rangeOf (const te::Edit& edit)
{
    const auto start = edit.state.getProperty (rangeStartId), end = edit.state.getProperty (rangeEndId);

    if (start.isVoid() || end.isVoid() || (double) end - (double) start < minimumRange)
        return std::nullopt;

    return juce::Range<double> ((double) start, (double) end);
}

void setRange (te::Edit& edit, std::optional<juce::Range<double>> range, juce::UndoManager* um)
{
    if (range.has_value() && range->getStart() >= 0 && range->getLength() >= minimumRange)
    {
        edit.state.setProperty (rangeStartId, range->getStart(), um);
        edit.state.setProperty (rangeEndId, range->getEnd(), um);
    }
    else
    {
        edit.state.removeProperty (rangeStartId, um);
        edit.state.removeProperty (rangeEndId, um);
    }
}

bool isPunchOn (const te::Edit& edit)
{
    return (bool) edit.state.getProperty (punchId, false);
}

void setPunch (te::Edit& edit, bool on)
{
    if (on)
        edit.state.setProperty (punchId, true, nullptr);
    else
        edit.state.removeProperty (punchId, nullptr);
}

bool isLoopRecording (const te::Edit& edit)
{
    return isLooping (edit) && rangeOf (edit).has_value();
}

void sync (te::Edit& edit)
{
    auto& transport = edit.getTransport();
    const auto chosen = rangeOf (edit);
    const auto range = chosen.has_value()
                         ? tracktion::TimeRange (tracktion::TimePosition::fromSeconds (chosen->getStart()), tracktion::TimePosition::fromSeconds (chosen->getEnd()))
                         : tracktion::TimeRange (tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (effectiveEnd (edit)));

    if (std::abs ((transport.getLoopRange().getEnd() - range.getEnd()).inSeconds()) > 1.0e-6
        || std::abs ((transport.getLoopRange().getStart() - range.getStart()).inSeconds()) > 1.0e-6)
        transport.setLoopRange (range);

    // A take is never cut off or looped by the end marker: recording is how a song gets longer.
    // Over a range it loops (loop recording: a take per pass).
    if (const auto loop = isLooping (edit) && (chosen.has_value() || ! transport.isRecording()); transport.looping.get() != loop)
        transport.looping = loop;

    // Tracktion punches in at the loop range's start and out at its end, and refuses to loop
    // and punch at once (looping over the range records it pass by pass anyway).
    if (const auto punch = isPunchOn (edit) && chosen.has_value() && ! isLooping (edit); edit.recordingPunchInOut.get() != punch)
        edit.recordingPunchInOut = punch;
}

void enforce (te::Edit& edit)
{
    auto& transport = edit.getTransport();

    if (! transport.isPlaying() || isLooping (edit) || transport.isRecording())
        return;

    if (transport.getPosition().inSeconds() >= effectiveEnd (edit))
    {
        transport.stop (false, false);
        transport.setPosition (tracktion::TimePosition());
    }
}

} // namespace label::songend
