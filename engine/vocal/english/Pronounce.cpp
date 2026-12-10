#include "vocal/english/Pronounce.h"

#include <LabelEnglishData.h>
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

bool isVowelPhone (const std::string& phone)
{
    return isVowel (phone);
}

} // namespace label::vocal::english
