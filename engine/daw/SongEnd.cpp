#include "daw/SongEnd.h"

namespace label::songend
{

namespace
{
    // Stored on the edit's own state, so undo, "unsaved changes" and project.json see them.
    const juce::Identifier endId ("labelSongEnd");
    const juce::Identifier loopId ("labelLoop");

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

void sync (te::Edit& edit)
{
    auto& transport = edit.getTransport();
    const auto range = tracktion::TimeRange (tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (effectiveEnd (edit)));

    if (std::abs ((transport.getLoopRange().getEnd() - range.getEnd()).inSeconds()) > 1.0e-6
        || transport.getLoopRange().getStart() != range.getStart())
        transport.setLoopRange (range);

    // A take is never cut off or looped by the end marker: recording is how a song gets longer.
    if (const auto loop = isLooping (edit) && ! transport.isRecording(); transport.looping.get() != loop)
        transport.looping = loop;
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
