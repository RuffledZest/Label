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

} // namespace label::test
