#pragma once

#include <juce_core/juce_core.h>
#include <string>
#include <vector>

/** How English words sound, as ARPAbet phonemes: the CMU Pronouncing Dictionary
    (external/cmudict, embedded zipped) with spelling rules for words it lacks.

    Shared by every way Label sings English: Japanese voicebanks (English.h), English UTAU
    banks (Arpasing.h) and English DiffSinger voices (diffsinger/Inputs). Needs only juce_core
    and LabelEnglishData, so the voice helper links it too. */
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

/** True for an ARPAbet vowel (upper case, no stress digit: "AY", "ER"). */
bool isVowelPhone (const std::string& phone);

} // namespace label::vocal::english
