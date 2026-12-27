#pragma once

#include <juce_core/juce_core.h>

/** Writes a whole file, or leaves the one that was there.

    Plain terms: the new content goes to a temporary file beside it, which takes the old one's place only
    once all of it is on the disk. JUCE's own replaceWithText does the same but doesn't look at whether
    the writing worked: on a full disk it puts half a file in place of the good one and says it went
    well. */
namespace label::safewrite
{

/** False if it couldn't be written in full; the old file is then as it was. */
bool data (const juce::File& target, const void* bytes, size_t size);

/** As UTF-8, with JUCE's usual line ends (as replaceWithText writes them). */
bool text (const juce::File& target, const juce::String& content);

/** The first half of data(): writes `file` itself and says whether all of it is on the disk. For one
    that has something to do before the file takes the old one's place. */
bool all (const juce::File& file, const void* bytes, size_t size);
bool all (const juce::File& file, const juce::String& content);

/** Why a file couldn't be written there, as a sentence to end the message with: the disk is full, or
    Label may not write there (Windows' Controlled folder access keeps programs it doesn't know out of
    Documents, say). */
juce::String likelyReason (const juce::File& target);

} // namespace label::safewrite
