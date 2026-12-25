#pragma once

#include <juce_core/juce_core.h>

namespace label::vocal
{

/** Text files in UTAU voicebanks (oto.ini, character.txt, prefix.map).

    Most voicebanks were made on Japanese Windows, so their text is Shift-JIS
    (code page 932), with no marker saying so. Newer ones use UTF-8. Rule: a UTF-8
    byte-order mark, or bytes that are valid UTF-8, mean UTF-8 (plain ASCII is
    both); a UTF-16 byte-order mark means UTF-16 (some readmes saved as Notepad's
    "Unicode"); anything else is decoded as Shift-JIS.

    Shift-JIS decoding uses the operating system: MultiByteToWideChar on Windows,
    iconv on macOS and Linux.
*/
juce::String decodeVoicebankText (const void* data, size_t size);

/** Shift-JIS (code page 932) text. */
juce::String decodeShiftJis (const char* bytes, size_t size);

/** Kana whose voicing mark is a character of its own (か and ゛, as a Mac writes file names) as one: が. */
juce::String joinKanaMarks (const juce::String&);

/** Reads and decodes a whole voicebank text file; empty if it can't be read. */
juce::String readVoicebankText (const juce::File&);

} // namespace label::vocal
