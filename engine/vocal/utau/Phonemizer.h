#pragma once

#include "vocal/core/VocalNotes.h"
#include "vocal/utau/Voicebank.h"

namespace label::vocal
{

/** One sound from the voicebank, sung over one or more notes (a "+" lyric extends
    the sound before it onto the next note, which then only changes the pitch). */
struct Unit
{
    const OtoEntry* oto = nullptr;  // nullptr: the bank has nothing for this lyric (silent)
    juce::String alias;
    size_t firstNote = 0, lastNote = 0;
    bool consonantOnly = false;     // see VocalNote::consonantOnly
    /** A sound joined from another vowel ("a さ"), borrowed where the bank has no fresh start
        ("- さ" or "さ"): it plays from its consonant, leaving out the vowel it was joined from. */
    bool borrowed = false;
};

/** The Japanese phonemizer: picks a voicebank sound for each note of a phrase.

    For a lyric (converted to hiragana, see Kana.h) it tries, in order:
      - VCV, joined to the previous vowel: "a か" (or "- か" at a phrase's start),
      - CV: "か",
    each first with the bank's prefix.map text for the note's pitch, then without.
    The lyric as typed is tried before its kana form, so banks with romaji or
    English aliases work too. CV banks only have the "か" form; VCV banks sound
    smoother because each sound already contains the join from the previous vowel.

    A consonant-only note (English) leaves no vowel behind, so the sound after it starts
    fresh ("- た"), not from a vowel that wasn't sung.

    Some VCV banks have no fresh starts at all (Teto's 連続音 has only "- う"), which left the
    first note of every phrase silent. Then the lyric joined from any vowel ("a さ", "i さ", ...)
    is borrowed and starts at its consonant (Unit::borrowed). Right after a consonant-only note
    the join from that note's own vowel is borrowed first ("u ら" after the "b" of "blind").

    A breath (kana::isBreath) is the bank's own (Voicebank::breathFor), silent if it has none, and
    the sound after it starts fresh.

    If nothing matches, it falls back to the lyric's plain vowel ("あ") so the line
    keeps going, and adds the lyric to `missing`.

    A sound picked by hand for a note (VocalNote::sounds, the Vocal Editor's Sounds lane) is sung
    as it is, if the bank has it; otherwise the search above runs as usual. */
std::vector<Unit> phonemize (const Voicebank&, const Phrase&, juce::StringArray& missing);

} // namespace label::vocal
