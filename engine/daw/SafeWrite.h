#pragma once

#include <optional>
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
    Documents, say). Ask right after the write failed. `needed`: how large it is, if known: a large copy that
    didn't fit leaves the disk with the room it had. */
juce::String likelyReason (const juce::File& target, juce::int64 needed = 0);

/** The room on the disk `target` is (or will be) on, in bytes; nothing when the system can't say (some
    network drives), which JUCE gives as 0, like a full disk. */
std::optional<juce::int64> bytesFree (const juce::File& target);

/** Why a sound of this length, written as Label renders a track (stereo, 32-bit float), won't fit on the disk
    `target` is on; empty if it does, or if the system can't say. It leaves room for the song to be saved. */
juce::String roomProblem (const juce::File& target, double seconds, double sampleRate);

} // namespace label::safewrite
