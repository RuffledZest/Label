#pragma once

#include "vocal/core/VocalNotes.h"

namespace label::vocal
{
class Voicebank;
}

/** English lyrics for English UTAU voicebanks recorded in ARPAsing (Vocal Pro step 3).

    An ARPAsing bank names its sounds with ARPAbet phonemes (the CMU dictionary's) in lower case,
    joined in pairs: "- s" (s from silence), "s ih" (s into ih), "ih ng" (ih into ng), "ng n"
    (one consonant into the next), "ng -" (into silence), "aa ey" (vowel to vowel), "- aa" (a vowel
    from silence). Every join is recorded, so a word is sung from its own sounds with no Japanese
    accent: "sing now" is - s, s ih, ih ng, ng n, n aw, aw -.

    Timing, as a singer does it: each vowel starts on its note (the "s ih" sound's lead-in puts its
    s before the beat), and the consonants between two vowels are sung at the end of the earlier
    note, each anchored where its consonant starts. Joins the bank lacks are left out (the sound
    before carries on). */
namespace label::vocal::english
{

/** True if a voicebank names its sounds the ARPAsing way: at least 4 of a list of common joins
    with ARPAbet's two-letter vowels ("s ih", "aw -"), at any of its prefix.map pitches. */
bool isArpasing (const Voicebank&);

/** Turns notes with English lyrics into notes that each sing one of the bank's ARPAsing sounds
    (the sound's name as the lyric, without its prefix.map text), timed inside the original
    notes. A word followed by "+" notes spreads its syllables over them, as toJapanese does; notes
    that aren't English pass through unchanged. Every new note keeps the pitch, velocity,
    expression and source of the note it came from, and the user's sound edits carry over the
    same way (the k-th sound a note starts keeps the k-th edit). */
std::vector<VocalNote> toArpasing (std::vector<VocalNote> notes, const Voicebank&);

/** English lyrics as a UTAU bank sings them: its own English sounds for an ARPAsing bank
    (toArpasing), its Japanese ones otherwise (toJapanese). */
std::vector<VocalNote> forBank (std::vector<VocalNote> notes, const Voicebank&);

} // namespace label::vocal::english
