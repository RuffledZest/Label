#pragma once

#include "vocal/core/VocalNotes.h"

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

/** A word's sounds as ARPAbet phonemes without stress marks ("amazing" -> AH M EY Z IH NG),
    from the dictionary, or from spelling rules for words it doesn't have. */
std::vector<std::string> pronounce (const juce::String& word);

/** One syllable: the consonants before its vowel, the vowel, the consonants after. */
struct Syllable
{
    std::vector<std::string> onset;
    std::string vowel;
    std::vector<std::string> coda;
};

std::vector<Syllable> syllables (const juce::String& word);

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

} // namespace label::vocal::english
