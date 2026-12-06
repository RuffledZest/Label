#pragma once

#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace label::plugin
{

/**
    Label Vocal's own undo list (M7 step 4). A plugin can't add steps to its host's undo list, so
    Ctrl+Z inside the plugin's window undoes the plugin's edits.

    Each step keeps the part as it was before the edit (a snapshot: a vocal part is small, a few
    thousand notes at most), and its name ("Edit Notes", "Draw Pitch"...). A slider drag is one
    step: the edit that starts it records the snapshot, the updates join it.

    Message thread only. Not saved with the host's project (plugins' undo lists never are).
*/
template <typename Snapshot>
class UndoHistory
{
public:
    static constexpr size_t maxSteps = 200;

    /** Before an edit named `name`, with the part as it is now. Clears what could be redone. */
    void record (const juce::String& name, Snapshot before)
    {
        redos.clear();
        undos.push_back ({ name, std::move (before) });

        if (undos.size() > maxSteps)
            undos.erase (undos.begin());
    }

    /** The snapshot to go back to, given the part as it is now (which redo will bring back). */
    std::optional<Snapshot> undo (Snapshot current)
    {
        if (undos.empty())
            return std::nullopt;

        auto step = std::move (undos.back());
        undos.pop_back();
        redos.push_back ({ step.name, std::move (current) });
        return std::move (step.state);
    }

    std::optional<Snapshot> redo (Snapshot current)
    {
        if (redos.empty())
            return std::nullopt;

        auto step = std::move (redos.back());
        redos.pop_back();
        undos.push_back ({ step.name, std::move (current) });
        return std::move (step.state);
    }

    bool canUndo() const                { return ! undos.empty(); }
    bool canRedo() const                { return ! redos.empty(); }
    juce::String undoName() const       { return undos.empty() ? juce::String() : undos.back().name; }
    juce::String redoName() const       { return redos.empty() ? juce::String() : redos.back().name; }

    /** Takes back the last step recorded (a slider drag that ended where it started). */
    void dropLast()                     { if (! undos.empty()) undos.pop_back(); }

    /** The part as the last step found it. */
    const Snapshot* lastBefore() const  { return undos.empty() ? nullptr : &undos.back().state; }

    void clear()                        { undos.clear(); redos.clear(); }

private:
    struct Step
    {
        juce::String name;
        Snapshot state;
    };

    std::vector<Step> undos, redos;
};

} // namespace label::plugin
