#include "vocal/english/English.h"
#include "vocal/utau/Kana.h"
#include "vocal/utau/Voicebank.h"

#include <map>
#include <numeric>

namespace label::vocal::english
{

namespace
{
    //==========================================================================
    // Japanese sounds for English ones.

    /** a i u e o: the Japanese vowel nearest each English one (as Japanese loanwords use). */
    int japaneseVowel (const std::string& v)
    {
        if (v == "IH" || v == "IY") return 1;
        if (v == "UH" || v == "UW") return 2;
        if (v == "EH" || v == "EY") return 3;
        if (v == "AO" || v == "OW" || v == "OY") return 4;
        return 0; // AA AE AH AW AY ER
    }

    /** The second half of a diphthong, as a plain vowel kana (or empty). */
    const char* diphthongTail (const std::string& v)
    {
        if (v == "AY" || v == "EY" || v == "OY") return "い";
        if (v == "AW" || v == "OW") return "う";
        return nullptr;
    }

    /** Consonant rows: for each ARPAbet consonant, the kana per vowel (a i u e o). Several
        choices are separated by "|", nearest first; the first the voicebank has is used. */
    const std::array<const char*, 5>* row (const std::string& consonant)
    {
        static const std::map<std::string, std::array<const char*, 5>> rows {
            { "",   { "あ", "い", "う", "え", "お" } },
            { "K",  { "か", "き", "く", "け", "こ" } },
            { "G",  { "が", "ぎ", "ぐ", "げ", "ご" } },
            { "S",  { "さ", "すぃ|し", "す", "せ", "そ" } },
            { "TH", { "さ", "すぃ|し", "す", "せ", "そ" } },
            { "Z",  { "ざ", "ずぃ|じ", "ず", "ぜ", "ぞ" } },
            { "DH", { "だ", "でぃ|じ", "どぅ|ず", "で", "ど" } },
            { "SH", { "しゃ", "し", "しゅ", "しぇ|せ", "しょ" } },
            { "ZH", { "じゃ", "じ", "じゅ", "じぇ|ぜ", "じょ" } },
            { "JH", { "じゃ", "じ", "じゅ", "じぇ|ぜ", "じょ" } },
            { "CH", { "ちゃ", "ち", "ちゅ", "ちぇ|て", "ちょ" } },
            { "T",  { "た", "てぃ|ち", "とぅ|つ", "て", "と" } },
            { "D",  { "だ", "でぃ|じ", "どぅ|ず", "で", "ど" } },
            { "N",  { "な", "に", "ぬ", "ね", "の" } },
            { "NG", { "な", "に", "ぬ", "ね", "の" } },
            { "HH", { "は", "ひ", "ふ", "へ", "ほ" } },
            { "F",  { "ふぁ|は", "ふぃ|ひ", "ふ", "ふぇ|へ", "ふぉ|ほ" } },
            { "B",  { "ば", "び", "ぶ", "べ", "ぼ" } },
            { "V",  { "ヴァ|ヴぁ|ば", "ヴィ|ヴぃ|び", "ぶ", "ヴェ|ヴぇ|べ", "ヴォ|ヴぉ|ぼ" } },
            { "P",  { "ぱ", "ぴ", "ぷ", "ぺ", "ぽ" } },
            { "M",  { "ま", "み", "む", "め", "も" } },
            { "Y",  { "や", "い", "ゆ", "いぇ|え", "よ" } },
            { "R",  { "ら", "り", "る", "れ", "ろ" } },
            { "L",  { "ら", "り", "る", "れ", "ろ" } },
            { "W",  { "わ", "うぃ|い", "う", "うぇ|え", "うぉ|を|お" } },
        };

        auto it = rows.find (consonant);
        return it != rows.end() ? &it->second : nullptr;
    }

    bool bankHas (const Voicebank& bank, const juce::String& kana)
    {
        for (const char* before : { "", "- ", "a ", "i ", "u ", "e ", "o ", "n " })
            if (bank.find (juce::String::fromUTF8 (before) + kana) != nullptr)
                return true;

        return false;
    }

    /** How long before its vowel a sound sung from silence ("- か") starts its consonant. */
    double leadOf (const Voicebank& bank, const juce::String& kana)
    {
        for (const auto& alias : { juce::String::fromUTF8 ("- ") + kana, kana })
            if (const auto* oto = bank.find (alias))
                return juce::jlimit (0.02, 0.25, oto->preutterance / 1000.0);

        return 0.08;
    }

    /** The kana for a consonant and Japanese vowel: the first choice the bank has. */
    juce::String kanaFor (const Voicebank& bank, const std::string& consonant, int vowel)
    {
        const auto* r = row (consonant);

        if (r == nullptr)
            r = row ("");

        juce::StringArray choices;
        choices.addTokens (juce::String::fromUTF8 ((*r)[(size_t) vowel]), "|", {});

        for (const auto& choice : choices)
            if (bankHas (bank, choice))
                return choice;

        return choices[choices.size() - 1];
    }

    /** A consonant on its own (an English cluster or a final consonant): sung as a short mora
        with the vowel Japanese adds (o after t and d, i after ch and j, u otherwise). */
    juce::String loneConsonant (const Voicebank& bank, const std::string& consonant)
    {
        if (consonant == "N" || consonant == "M" || consonant == "NG")
            return juce::String::fromUTF8 ("ん");

        const auto vowel = (consonant == "T" || consonant == "D") ? 4
                         : (consonant == "CH" || consonant == "JH") ? 1 : 2;
        // "t" alone is と, never とぅ.
        if (consonant == "T") return juce::String::fromUTF8 ("と");
        if (consonant == "D") return juce::String::fromUTF8 ("ど");
        return kanaFor (bank, consonant, vowel);
    }

    VocalNote piece (const VocalNote& from, double start, double end, const juce::String& lyric, bool consonantOnly = false)
    {
        auto n = from;
        n.start = start;
        n.end = end;
        n.lyric = lyric;
        n.consonantOnly = consonantOnly;
        return n;
    }

    bool isNasal (const std::string& c)     { return c == "N" || c == "M" || c == "NG"; }

    void singSyllable (const Syllable& syllable, const std::vector<Span>& spans, const Voicebank& bank, std::vector<VocalNote>& out)
    {
        const auto& first = spans.front();
        const auto& last = spans.back();
        const auto lastLength = last.end - last.start;
        const auto vowel = japaneseVowel (syllable.vowel);
        const auto mainKana = kanaFor (bank, syllable.onset.empty() ? std::string() : syllable.onset.back(), vowel);

        // Before the vowel: a cluster's leading consonants ("s" of "sweet"), sung as consonants
        // only, one after the other, so the last ends where the main sound's consonant starts.
        std::vector<juce::String> before;
        for (size_t i = 0; i + 1 < syllable.onset.size(); ++i)
            before.push_back (loneConsonant (bank, syllable.onset[i]));

        // After it: the diphthong's second vowel, then the final consonants (an "r" is not sung,
        // as in non-rhotic English; at most two). Nasals are sung (ん); a final "l" becomes a
        // short う ("feel" = fi-u); the rest are consonants only ("that" = da-t, not da-to).
        struct After { juce::String kana; double length; bool consonantOnly; };
        std::vector<After> after;

        if (const auto* tail = diphthongTail (syllable.vowel))
            after.push_back ({ juce::String::fromUTF8 (tail), std::min (0.12, 0.25 * lastLength), false });

        bool nasal = false;
        int consonants = 0;

        for (const auto& c : syllable.coda)
        {
            if (c == "R" || consonants >= 2 || (isNasal (c) && nasal))
                continue;

            nasal = nasal || isNasal (c);
            ++consonants;

            if (isNasal (c))
                after.push_back ({ loneConsonant (bank, c), std::min (0.15, 0.3 * lastLength), false });
            else if (c == "L")
                after.push_back ({ juce::String::fromUTF8 ("う"), std::min (0.1, 0.2 * lastLength), false });
            else
                after.push_back ({ loneConsonant (bank, c), std::min (0.07, 0.15 * lastLength), true });
        }

        // The vowel keeps at least 40% of the last note.
        double afterTotal = 0;
        for (const auto& a : after)
            afterTotal += a.length;

        if (afterTotal > 0.6 * lastLength)
            for (auto& a : after)
                a.length *= 0.6 * lastLength / afterTotal;

        afterTotal = std::min (afterTotal, 0.6 * lastLength);

        // Lay the leading consonants out backwards from the main sound. A consonant-only note's
        // consonant finishes at its start, and the note lasts until the next one's consonant
        // begins (that sound's lead before its vowel), so they follow one another.
        auto vowelStart = first.start;

        if (! before.empty())
        {
            std::vector<double> leads;
            for (const auto& kana : before)
                leads.push_back (leadOf (bank, kana));

            const auto mainLead = leadOf (bank, mainKana);
            auto span = mainLead;
            for (size_t k = 1; k < leads.size(); ++k)
                span += leads[k];

            // They go before the beat, taking time from the sound before (as a singer does),
            // unless it is too short to give it: then the vowel comes a little late.
            const auto contiguous = ! out.empty() && std::abs (out.back().end - first.start) < 1e-6;
            const auto earliestAllowed = contiguous ? out.back().start + 0.08 : (out.empty() ? 0.0 : out.back().end);
            vowelStart = first.start + std::max (0.0, earliestAllowed - (first.start - span));
            vowelStart = std::min (vowelStart, first.start + 0.5 * (first.end - first.start));

            if (contiguous)
                out.back().end = std::max (out.back().start + 0.01, vowelStart - span);

            auto end = vowelStart;
            auto nextLead = mainLead;
            std::vector<VocalNote> pieces;

            for (size_t k = before.size(); k-- > 0;)
            {
                pieces.push_back (piece (*first.note, end - nextLead, end, before[k], true));
                end -= nextLead;
                nextLead = leads[k];
            }

            for (auto it = pieces.rbegin(); it != pieces.rend(); ++it)
                out.push_back (*it);
        }

        // The vowel: the main kana on the first note, held ("+") over the others.
        for (size_t s = 0; s < spans.size(); ++s)
        {
            const auto start = s == 0 ? vowelStart : spans[s].start;
            const auto end = s + 1 == spans.size() ? last.end - afterTotal : spans[s].end;
            out.push_back (piece (*spans[s].note, start, std::max (end, start + 0.01), s == 0 ? mainKana : juce::String ("+")));
        }

        auto at = last.end - afterTotal;
        for (const auto& a : after)
        {
            out.push_back (piece (*last.note, at, at + a.length, a.kana, a.consonantOnly));
            at += a.length;
        }
    }
}

bool isWord (const juce::String& lyric)
{
    if (kana::isRest (lyric) || kana::isExtension (lyric) || kana::isBreath (lyric))
        return false;

    bool letter = false;

    for (auto c : lyric)
    {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
            letter = true;
        else if (c != '\'' && c != '-')
            return false;
    }

    return letter;
}

juce::StringArray splitLyrics (const juce::String& text)
{
    juce::StringArray out;
    juce::StringArray tokens;
    tokens.addTokens (text, " \t\r\n", {});
    tokens.removeEmptyStrings();

    for (auto token : tokens)
    {
        token = token.removeCharacters (",.!?;:\"()[]");

        if (token.isEmpty())
            continue;

        if (kana::isExtension (token) || kana::isRest (token) || kana::isBreath (token))
        {
            out.add (token);
            continue;
        }

        // Kana (or other non-Latin text) is split the Japanese way.
        if (! isWord (token))
        {
            out.addArray (kana::splitLyrics (token));
            continue;
        }

        // "a-ma-zing" and "amazing" are the same word on as many notes as it has syllables.
        const auto word = token.removeCharacters ("-");
        out.add (word);

        for (size_t i = 1; i < syllables (word).size(); ++i)
            out.add ("+");
    }

    return out;
}

std::vector<VocalNote> toJapanese (std::vector<VocalNote> notes, const Voicebank& bank)
{
    std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });

    std::vector<VocalNote> out;
    out.reserve (notes.size() * 2);

    for (size_t i = 0; i < notes.size();)
    {
        if (! isWord (notes[i].lyric))
        {
            out.push_back (notes[i++]);
            continue;
        }

        // The word's notes: its own and the "+" notes after it.
        auto j = i + 1;
        while (j < notes.size() && kana::isExtension (notes[j].lyric))
            ++j;

        const auto sounds = syllables (notes[i].lyric);
        const auto spans = spreadWord (notes, i, j, sounds.size());

        for (size_t s = 0; s < sounds.size(); ++s)
            singSyllable (sounds[s], spans[s], bank, out);

        i = j;
    }

    carrySoundEdits (out);
    return out;
}

std::vector<std::vector<Span>> spreadWord (const std::vector<VocalNote>& notes, size_t first, size_t end, size_t syllableCount)
{
    std::vector<std::vector<Span>> spans (syllableCount);
    const auto count = end - first;

    if (syllableCount == 0 || count == 0)
        return spans;

    if (count >= syllableCount)
    {
        // A note per syllable; the last syllable holds over any notes left.
        for (size_t k = 0; k < count; ++k)
            spans[std::min (k, syllableCount - 1)].push_back ({ notes[first + k].start, notes[first + k].end, &notes[first + k] });
    }
    else
    {
        // More syllables than notes: the last note shares the rest out evenly.
        for (size_t k = 0; k + 1 < count; ++k)
            spans[k].push_back ({ notes[first + k].start, notes[first + k].end, &notes[first + k] });

        const auto& lastNote = notes[end - 1];
        const auto left = syllableCount - (count - 1);
        const auto part = lastNote.length() / (double) left;

        for (size_t k = 0; k < left; ++k)
            spans[count - 1 + k].push_back ({ lastNote.start + part * (double) k, lastNote.start + part * (double) (k + 1), &lastNote });
    }

    return spans;
}

void carrySoundEdits (std::vector<VocalNote>& out)
{
    std::vector<size_t> order (out.size());
    std::iota (order.begin(), order.end(), size_t { 0 });
    std::stable_sort (order.begin(), order.end(), [&out] (size_t a, size_t b) { return out[a].start < out[b].start; });
    std::map<int, size_t> started;

    for (const auto index : order)
    {
        auto& n = out[index];

        if (n.sounds.empty())
            continue;

        if (kana::isExtension (n.lyric))
        {
            n.sounds.clear();
            continue;
        }

        const auto k = started[n.source]++;
        n.sounds = k < n.sounds.size() ? std::vector<SoundEdit> { n.sounds[k] } : std::vector<SoundEdit>();
    }
}

} // namespace label::vocal::english
