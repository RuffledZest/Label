#pragma once

#include <juce_core/juce_core.h>

namespace label::flactags
{

/** Writes tags ("TITLE", "ARTIST"...) into a FLAC file, which JUCE's writer can't: as its Vorbis
    comment block, in place of one that is there. The sound isn't touched or read. Nothing to do for
    no tags. False if it isn't a FLAC file or can't be written; the file is then as it was. */
bool write (const juce::File&, const juce::StringPairArray& tags);

/** The tags in a FLAC file (none if it isn't one). */
juce::StringPairArray read (const juce::File&);

} // namespace label::flactags
