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

    for (size_t i = 0; i < phrase.size(); ++i)
    {
        const auto& note = phrase[i];

        if (kana::isExtension (note.lyric) && ! units.empty())
        {
            units.back().lastNote = i;
            continue;
        }

        const auto typed = note.lyric.trim();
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
        bool borrowed = false;

        for (int pass = 0; pass < 2 && found == nullptr; ++pass)
        {
            if (pass == 0 && affix.prefix.isEmpty() && affix.suffix.isEmpty())
                continue;

            for (const auto& form : forms)
            {
                for (const auto* from : { "a", "i", "u", "e", "o", "n" })
                {
                    const auto candidate = juce::String (from) + " " + form;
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

        if (note.consonantOnly)
            previousVowel = {};
        else if (vowel.isNotEmpty())
            previousVowel = vowel;
    }

    return units;
}

} // namespace label::vocal
