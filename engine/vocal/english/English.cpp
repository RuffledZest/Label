#include "vocal/english/English.h"
#include "vocal/utau/Kana.h"
#include "vocal/utau/Voicebank.h"

#include <LabelEnglishData.h>
#include <map>
#include <numeric>
#include <set>
#include <unordered_map>

namespace label::vocal::english
{

namespace
{
    //==========================================================================
    // The dictionary: "word PH PH PH" per line, vowels with a stress digit (AH0, EY1).

    const std::unordered_map<std::string, std::string>& dictionary()
    {
        // Read once, on first use (about 135,000 words), from the zip embedded in the app.
        static const auto words = []
        {
            std::unordered_map<std::string, std::string> map;
            juce::MemoryInputStream zipped (LabelEnglish::cmudict_zip, (size_t) LabelEnglish::cmudict_zipSize, false);
            juce::ZipFile zip (zipped);
            std::unique_ptr<juce::InputStream> in (zip.getNumEntries() > 0 ? zip.createStreamForEntry (0) : nullptr);

            if (in == nullptr)
                return map;

            juce::MemoryBlock block;
            in->readIntoMemoryBlock (block);
            const auto* text = static_cast<const char*> (block.getData());
            const auto size = block.getSize();
            map.reserve (140000);

            for (size_t lineStart = 0; lineStart < size;)
            {
                auto lineEnd = lineStart;
                while (lineEnd < size && text[lineEnd] != '\n')
                    ++lineEnd;

                std::string_view line (text + lineStart, lineEnd - lineStart);
                lineStart = lineEnd + 1;

                if (auto hash = line.find (" #"); hash != std::string_view::npos)
                    line = line.substr (0, hash);

                while (! line.empty() && (line.back() == '\r' || line.back() == ' '))
                    line.remove_suffix (1);

                const auto space = line.find (' ');

                // "word(2)" lines are alternative pronunciations: the first one is kept.
                if (space == std::string_view::npos || line.substr (0, space).find ('(') != std::string_view::npos)
                    continue;

                map.emplace (std::string (line.substr (0, space)), std::string (line.substr (space + 1)));
            }

            return map;
        }();

        return words;
    }

    bool isVowel (const std::string& p)
    {
        static const std::set<std::string> vowels { "AA", "AE", "AH", "AO", "AW", "AY", "EH", "ER", "EY", "IH", "IY", "OW", "OY", "UH", "UW" };
        return vowels.count (p) > 0;
    }

    /** Spelling rules for words the dictionary lacks (names, made-up words): rough, but it
        always gives something singable. */
    std::vector<std::string> fromSpelling (const std::string& w)
    {
        std::vector<std::string> out;
        const auto at = [&] (size_t i) { return i < w.size() ? w[i] : '\0'; };
        const auto isV = [] (char c) { return std::string_view ("aeiouy").find (c) != std::string_view::npos && c != '\0'; };

        // A final silent e ("make").
        auto end = w.size();
        if (end > 3 && w[end - 1] == 'e' && ! isV (w[end - 2]))
            --end;

        static const std::pair<const char*, const char*> pairs[] {
            { "ch", "CH" }, { "sh", "SH" }, { "th", "TH" }, { "ph", "F" }, { "ng", "NG" }, { "ck", "K" }, { "wh", "W" },
            { "ee", "IY" }, { "ea", "IY" }, { "oo", "UW" }, { "ou", "AW" }, { "ow", "OW" }, { "ai", "EY" }, { "ay", "EY" },
            { "oa", "OW" }, { "oi", "OY" }, { "oy", "OY" }, { "au", "AO" }, { "aw", "AO" }, { "ie", "IY" }, { "qu", "K W" } };

        for (size_t i = 0; i < end;)
        {
            bool matched = false;

            for (const auto& [letters, phones] : pairs)
            {
                if (w.compare (i, 2, letters) == 0 && i + 1 < end)
                {
                    juce::StringArray parts;
                    parts.addTokens (phones, " ", {});
                    for (const auto& p : parts)
                        out.push_back (p.toStdString());
                    i += 2;
                    matched = true;
                    break;
                }
            }

            if (matched)
                continue;

            const auto c = w[i];
            const auto next = at (i + 1);
            const char* phone = nullptr;

            switch (c)
            {
                case 'a': phone = "AE"; break;
                case 'e': phone = "EH"; break;
                case 'i': phone = "IH"; break;
                case 'o': phone = "AA"; break;
                case 'u': phone = "AH"; break;
                case 'y': phone = i == 0 ? "Y" : "IY"; break;
                case 'b': phone = "B"; break;
                case 'c': phone = (next == 'e' || next == 'i' || next == 'y') ? "S" : "K"; break;
                case 'd': phone = "D"; break;
                case 'f': phone = "F"; break;
                case 'g': phone = "G"; break;
                case 'h': phone = "HH"; break;
                case 'j': phone = "JH"; break;
                case 'k': case 'q': phone = "K"; break;
                case 'l': phone = "L"; break;
                case 'm': phone = "M"; break;
                case 'n': phone = "N"; break;
                case 'p': phone = "P"; break;
                case 'r': phone = "R"; break;
                case 's': phone = "S"; break;
                case 't': phone = "T"; break;
                case 'v': phone = "V"; break;
                case 'w': phone = "W"; break;
                case 'x': out.push_back ("K"); phone = "S"; break;
                case 'z': phone = "Z"; break;
                default: break;
            }

            // A doubled consonant is one sound ("ll", "tt").
            if (phone != nullptr && ! (c == next && ! isV (c)))
                out.push_back (phone);

            ++i;
        }

        return out;
    }

    std::string normalise (const juce::String& word)
    {
        std::string w;
        for (auto c : word.toLowerCase())
            if ((c >= 'a' && c <= 'z') || c == '\'')
                w.push_back ((char) c);
        return w;
    }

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

    /** A stretch of one original note that a syllable is sung over. */
    struct Span
    {
        double start, end;
        const VocalNote* note;
    };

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

//==============================================================================
std::vector<std::string> pronounce (const juce::String& word)
{
    const auto w = normalise (word);

    if (w.empty())
        return {};

    const auto& dict = dictionary();
    std::string phones;

    if (auto it = dict.find (w); it != dict.end())
        phones = it->second;
    else if (auto bare = dict.find (juce::String (w).removeCharacters ("'").toStdString()); bare != dict.end())
        phones = bare->second;
    else
        return fromSpelling (juce::String (w).removeCharacters ("'").toStdString());

    std::vector<std::string> out;
    juce::StringArray parts;
    parts.addTokens (juce::String (phones), " ", {});

    for (auto p : parts)
        out.push_back (p.retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZ").toStdString());

    return out;
}

std::vector<Syllable> syllables (const juce::String& word)
{
    const auto phones = pronounce (word);
    std::vector<size_t> vowels;

    for (size_t i = 0; i < phones.size(); ++i)
        if (isVowel (phones[i]))
            vowels.push_back (i);

    if (vowels.empty())
    {
        // No vowel ("hmm", "shh"): one syllable on a schwa.
        Syllable s;
        s.vowel = "AH";
        s.onset = phones;
        return { s };
    }

    std::vector<Syllable> out (vowels.size());

    for (size_t v = 0; v < vowels.size(); ++v)
    {
        out[v].vowel = phones[vowels[v]];

        const auto from = v == 0 ? 0 : vowels[v - 1] + 1;
        const auto between = vowels[v] - from;

        // Consonants between two vowels: one goes to the next syllable; with more, the first
        // closes the syllable before ("win-ter", "a-maz-ing").
        size_t toCoda = 0;
        if (v > 0 && between >= 2)
            toCoda = 1;

        for (size_t i = from; i < vowels[v]; ++i)
        {
            if (v > 0 && i < from + toCoda)
                out[v - 1].coda.push_back (phones[i]);
            else
                out[v].onset.push_back (phones[i]);
        }
    }

    for (size_t i = vowels.back() + 1; i < phones.size(); ++i)
        out.back().coda.push_back (phones[i]);

    return out;
}

bool isWord (const juce::String& lyric)
{
    if (kana::isRest (lyric) || kana::isExtension (lyric))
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

        if (kana::isExtension (token) || kana::isRest (token))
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
        const auto count = j - i;
        std::vector<std::vector<Span>> spans (sounds.size());

        if (count >= sounds.size())
        {
            // A note per syllable; the last syllable holds over any notes left.
            for (size_t k = 0; k < count; ++k)
                spans[std::min (k, sounds.size() - 1)].push_back ({ notes[i + k].start, notes[i + k].end, &notes[i + k] });
        }
        else
        {
            // More syllables than notes: the last note shares the rest out evenly.
            for (size_t k = 0; k + 1 < count; ++k)
                spans[k].push_back ({ notes[i + k].start, notes[i + k].end, &notes[i + k] });

            const auto& lastNote = notes[j - 1];
            const auto left = sounds.size() - (count - 1);
            const auto part = lastNote.length() / (double) left;

            for (size_t k = 0; k < left; ++k)
                spans[count - 1 + k].push_back ({ lastNote.start + part * (double) k, lastNote.start + part * (double) (k + 1), &lastNote });
        }

        for (size_t s = 0; s < sounds.size(); ++s)
            singSyllable (sounds[s], spans[s], bank, out);

        i = j;
    }

    // Every new note carries its source note's sound edits (one per sound that note starts):
    // the k-th sound a note starts, in time order, keeps the k-th edit. A "+" piece only
    // changes pitch, so it starts no sound of its own.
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

    return out;
}

} // namespace label::vocal::english
