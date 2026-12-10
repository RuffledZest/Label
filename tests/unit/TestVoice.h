#pragma once

#include <juce_core/juce_core.h>

namespace label::test
{

/** Writes "Label Test Voice", a small synthetic UTAU voicebank, into `folder`.

    Label never ships or downloads real voices, so tests sing with this one: each
    sound is generated (a 220 Hz voice through vowel formants, consonants from
    shaped noise) and laid out like a real CV bank: hiragana file names, an oto.ini
    in Shift-JIS (as most real banks are), a character.txt. It sounds robotic on
    purpose; it only has to be deterministic and exercise the same code paths.

    Sounds: あいうえお, かきくけこ, さしすせそ, たてと, なにぬねの, まみむめも, らりるれろ, ん.
    Returns the bank's folder. */
juce::File makeTestVoicebank (const juce::File& folder);

/** The test voicebank, generated once per test run in a temporary folder. */
const juce::File& sharedTestVoicebank();

/** Writes "Label Test Voice EN", a synthetic English UTAU bank recorded the ARPAsing way, into
    `folder`: the joins the line "sing a song now" needs ("- s", "s ih", "ih ng", "ng ah", "ah s",
    "s ao", "ao ng", "ng n", "n aw", "aw -", ...), each a pair of synthetic phonemes made like the
    Japanese test voice's. UTF-8 oto.ini. Returns the bank's folder. */
juce::File makeTestEnglishVoicebank (const juce::File& folder);

/** The English test voicebank, generated once per test run in a temporary folder. */
const juce::File& sharedTestEnglishVoicebank();

} // namespace label::test
