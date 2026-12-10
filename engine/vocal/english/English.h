#pragma once

#include "vocal/core/VocalNotes.h"
#include "vocal/english/Pronounce.h"

namespace label::vocal
{
class Voicebank;
}

/** English lyrics for Japanese voicebanks.

    Most UTAU voices (Kasane Teto among them) were recorded in Japanese. To sing English
    with one, each English word is looked up in the CMU Pronouncing Dictionary
    (external/cmudict; ARPAbet phonemes such as "S W IY T" for "sweet"), split into
    syllables, and every syllable is sung with the nearest sounds the voicebank has, the
    way a Japanese singer would sing English: "sweet" becomes す + うぃ + と, with the
    vowel on the beat and the extra consonants squeezed in around it. The result has a
    Japanese accent, as English covers sung with UTAU voices do; a voicebank recorded in
    English (later) would need no conversion. */
namespace label::vocal::english
{

// pronounce() and syllables(): vocal/english/Pronounce.h.

/** True if a lyric is an English word (Latin letters), not kana, a rest or "+". */
bool isWord (const juce::String& lyric);

/** Splits a typed English line into one entry per note: each word on its first note, then a
    "+" for each further syllable ("amazing grace" -> "amazing", "+", "+", "grace").
    Punctuation is dropped; kana, "R" and "+" pass through as they are. */
juce::StringArray splitLyrics (const juce::String& text);

/** Turns notes with English lyrics into notes the Japanese phonemizer sings: one per sound
    (in kana the voicebank has), timed inside the original notes. A word followed by "+"
    notes spreads its syllables over them; a syllable held over several notes changes pitch
    on its vowel. Notes that aren't English pass through unchanged. Every new note keeps the
    pitch, velocity, expression and source of the note it came from. */
std::vector<VocalNote> toJapanese (std::vector<VocalNote> notes, const Voicebank&);

//==============================================================================
// Shared by toJapanese and toArpasing (Arpasing.h).

/** A stretch of one original note that a syllable is sung over. */
struct Span
{
    double start, end;
    const VocalNote* note;
};

/** Where each of a word's syllables is sung: notes[first] holds the word, the notes up to `end`
    its "+" notes. A note per syllable, the last syllable holding over any notes left; with more
    syllables than notes, the last note is shared out evenly. One list of spans per syllable. */
std::vector<std::vector<Span>> spreadWord (const std::vector<VocalNote>& notes, size_t first, size_t end, size_t syllableCount);

/** After a conversion: every new note carries its source note's sound edits, one per sound that
    note starts (the k-th sound a note starts, in time order, keeps the k-th edit). A "+" note
    only changes pitch, so it starts no sound of its own. */
void carrySoundEdits (std::vector<VocalNote>& converted);

} // namespace label::vocal::english
