#include "daw/SongNotes.h"

namespace label::songnotes
{

namespace
{
    const juce::Identifier notesId ("labelNotes");
}

juce::String textOf (const te::Edit& edit)
{
    return edit.state[notesId].toString();
}

bool setText (te::Edit& edit, const juce::String& text, juce::UndoManager* undo)
{
    const auto kept = text.substring (0, maxLength);
    if (kept == textOf (edit))
        return false;
    if (kept.isEmpty())
        edit.state.removeProperty (notesId, undo);
    else
        edit.state.setProperty (notesId, kept, undo);
    return true;
}

} // namespace label::songnotes
