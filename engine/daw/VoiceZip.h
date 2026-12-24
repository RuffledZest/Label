#pragma once

#include <functional>
#include <juce_core/juce_core.h>

/** A singing voice as it is handed out: a ZIP with a UTAU voicebank or a DiffSinger voice. Label
    unpacks it with its file names right. ZIPs made on Japanese Windows store them in Shift-JIS without
    saying so, and ones made on a Mac split が in two: unpacked elsewhere, the names no longer match
    the voice's oto.ini and it can't sing. */
namespace label::voicezip
{
/** Whether a file is a ZIP with a voice in it. Reads its list of entries. */
bool isVoice (const juce::File&);

/** Whether a folder is a voice, or has one right inside (one dropped on the window). */
bool isVoiceFolder (const juce::File&);

/** Where voices go: "Label Voices" in the user's documents. */
juce::File defaultFolder();

/** Unpacks the voice into a new folder in `parent`, and finds the voice's own folder in it. Leaves out
    programs that came along. The same voice unpacked before is used again. */
juce::Result install (const juce::File& zip, const juce::File& parent, juce::File& voice, const std::function<bool()>& stop);
}
