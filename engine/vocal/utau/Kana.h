#pragma once

#include <juce_core/juce_core.h>

/** Japanese lyrics: the text conversions a Japanese UTAU voicebank needs.

    Japanese voicebanks name their sounds in hiragana ("か"), so lyrics typed in
    katakana ("カ") or romaji ("ka") are converted first. */
namespace label::vocal::kana
{

/** Katakana and romaji become hiragana: "カ" -> "か", "kya" -> "きゃ", "konnichiwa" ->
    "こんにちわ". Text that isn't fully either is returned unchanged (an English word,
    or an alias typed exactly as the bank names it). */
juce::String toHiragana (const juce::String& lyric);

/** The vowel a lyric ends on, written the way VCV aliases write it ("a か"):
    "a", "i", "u", "e", "o" or "n" (for ん). Empty if there is none. */
juce::String endingVowel (const juce::String& lyric);

/** Splits a typed lyric line into one syllable per note.

    Kana are split by mora: "きゃりー" -> "きゃ", "り", "+" (a small kana stays with the
    kana before it, っ too, and ー holds the previous vowel: "+" extends the previous
    note). Romaji words are converted to kana first ("sakura" -> "さ", "く", "ら").
    Spaces, hyphens and line breaks also separate syllables. */
juce::StringArray splitLyrics (const juce::String& text);

/** True for the lyrics that mean "keep singing the previous sound" ("+", "-", "ー"). */
bool isExtension (const juce::String& lyric);

/** True for the lyrics that mean silence ("R", "r", "rest", or nothing). */
bool isRest (const juce::String& lyric);

/** True for a breath: "br", and the names voices themselves use for one ("AP", "息", "吸", "ブレス").
    Every voice breathes for any of them, if it can. */
bool isBreath (const juce::String& lyric);

} // namespace label::vocal::kana
