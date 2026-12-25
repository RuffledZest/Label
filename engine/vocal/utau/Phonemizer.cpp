#include "vocal/utau/Phonemizer.h"
#include "vocal/utau/Kana.h"

namespace label::vocal
{

std::vector<Phrase> splitPhrases (std::vector<VocalNote> notes, double maxGapSeconds)
{
    std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });

    std::vector<Phrase> phrases;
    Phrase current;

    for (size_t i = 0; i < notes.size(); ++i)
    {
        auto note = notes[i];

        if (i + 1 < notes.size())
            note.end = std::min (note.end, notes[i + 1].start);

        if (note.end - note.start < 0.005)
            continue; // fully covered by the next note

        if (kana::isRest (note.lyric))
        {
            if (! current.empty())
                phrases.push_back (std::move (current));

            current = {};
            continue;
        }

        if (! current.empty() && note.start - current.back().end > maxGapSeconds)
        {
            phrases.push_back (std::move (current));
            current = {};
        }

        // A "+" with nothing before it has nothing to extend: sing a plain vowel.
        if (current.empty() && kana::isExtension (note.lyric))
            note.lyric = "a";

        current.push_back (std::move (note));
    }

    if (! current.empty())
        phrases.push_back (std::move (current));

    return phrases;
}

std::vector<Unit> phonemize (const Voicebank& bank, const Phrase& phrase, juce::StringArray& missing)
{
    std::vector<Unit> units;
    juce::String previousVowel; // empty at the phrase's start
    juce::String unsungVowel;   // the vowel of a consonant-only note just before ("u" of "ぶ" in "blind")

    for (size_t i = 0; i < phrase.size(); ++i)
    {
        const auto& note = phrase[i];

        if (kana::isExtension (note.lyric) && ! units.empty())
        {
            units.back().lastNote = i;
            continue;
        }

        const auto typed = note.lyric.trim();

        if (kana::isBreath (typed))
        {
            const auto* breath = ! note.sounds.empty() && note.sounds.front().sound.isNotEmpty() ? bank.find (note.sounds.front().sound) : nullptr;
            if (breath == nullptr && (breath = bank.find (typed)) == nullptr)
                breath = bank.breathFor (note.pitch);
            if (breath == nullptr)
                missing.addIfNotAlreadyThere (typed);

            units.push_back ({ breath, breath != nullptr ? breath->alias : juce::String(), i, i, false, false });
            previousVowel = {};
            unsungVowel = {};
            continue;
        }

        juce::StringArray forms { typed };
        forms.addIfNotAlreadyThere (kana::toHiragana (typed));

        juce::StringArray candidates;

        for (const auto& form : forms)
        {
            if (previousVowel.isNotEmpty())
                candidates.add (previousVowel + " " + form);
            else
                candidates.add ("- " + form);

            candidates.add (form);
        }

        const auto& affix = bank.affixFor (note.pitch);
        const OtoEntry* found = nullptr;
        juce::String alias;

        // A sound the user picked for this note (Vocal Editor) is sung as it is, joins and all.
        // One the bank doesn't have (a song moved to another voice) falls back to the search.
        if (! note.sounds.empty() && note.sounds.front().sound.isNotEmpty())
            if ((found = bank.find (note.sounds.front().sound)) != nullptr)
                alias = note.sounds.front().sound;

        for (int pass = 0; pass < 2 && found == nullptr; ++pass)
        {
            for (const auto& candidate : candidates)
            {
                const auto name = pass == 0 ? affix.prefix + candidate + affix.suffix : candidate;

                if (pass == 0 && affix.prefix.isEmpty() && affix.suffix.isEmpty())
                    continue;

                if ((found = bank.find (name)) != nullptr)
                {
                    alias = name;
                    break;
                }
            }
        }

        // No fresh start (or no join from this vowel): borrow the lyric joined from another vowel.
        // After a consonant-only note, the join from that note's own vowel comes first ("u ら"
        // after the "b" of "blind", "u うぃ" after the "s" of "sweet"): the mouth is already
        // shaped for it, so the consonant sounds the same as in the word.
        bool borrowed = false;
        juce::StringArray fromVowels { "a", "i", "u", "e", "o", "n" };
        if (unsungVowel.isNotEmpty())
            fromVowels.move (std::max (0, fromVowels.indexOf (unsungVowel)), 0);

        for (int pass = 0; pass < 2 && found == nullptr; ++pass)
        {
            if (pass == 0 && affix.prefix.isEmpty() && affix.suffix.isEmpty())
                continue;

            for (const auto& form : forms)
            {
                for (const auto& from : fromVowels)
                {
                    const auto candidate = from + " " + form;
                    const auto name = pass == 0 ? affix.prefix + candidate + affix.suffix : candidate;

                    if (found == nullptr && (found = bank.find (name)) != nullptr)
                    {
                        alias = name;
                        borrowed = true;
                    }
                }
            }
        }

        const auto vowel = kana::endingVowel (typed);

        if (found == nullptr)
        {
            missing.addIfNotAlreadyThere (typed);

            // Keep the line going on the lyric's vowel.
            static const std::pair<const char*, const char*> vowels[] {
                { "a", "あ" }, { "i", "い" }, { "u", "う" }, { "e", "え" }, { "o", "お" }, { "n", "ん" } };

            for (const auto& [v, kanaVowel] : vowels)
            {
                if (vowel != v)
                    continue;

                const auto plain = juce::String::fromUTF8 (kanaVowel);
                for (const auto& name : { previousVowel.isNotEmpty() ? previousVowel + " " + plain : "- " + plain, plain })
                    if (found == nullptr && (found = bank.find (name)) != nullptr)
                        alias = name;
            }
        }

        units.push_back ({ found, alias, i, i, note.consonantOnly, borrowed });

        unsungVowel = note.consonantOnly ? vowel : juce::String();

        if (note.consonantOnly)
            previousVowel = {};
        else if (vowel.isNotEmpty())
            previousVowel = vowel;
    }

    return units;
}

} // namespace label::vocal
