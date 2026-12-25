#include "vocal/utau/Kana.h"
#include <unordered_map>

namespace label::vocal::kana
{

namespace
{
    // Romaji -> hiragana: Hepburn and Kunrei spellings, plus the "la" row (English
    // speakers often type l for the Japanese r) and x-prefixed small kana.
    const std::unordered_map<std::string, const char*>& romajiTable()
    {
        static const std::unordered_map<std::string, const char*> table {
            { "a", "あ" }, { "i", "い" }, { "u", "う" }, { "e", "え" }, { "o", "お" },
            { "ka", "か" }, { "ki", "き" }, { "ku", "く" }, { "ke", "け" }, { "ko", "こ" },
            { "sa", "さ" }, { "si", "し" }, { "shi", "し" }, { "su", "す" }, { "se", "せ" }, { "so", "そ" },
            { "ta", "た" }, { "ti", "ち" }, { "chi", "ち" }, { "tu", "つ" }, { "tsu", "つ" }, { "te", "て" }, { "to", "と" },
            { "na", "な" }, { "ni", "に" }, { "nu", "ぬ" }, { "ne", "ね" }, { "no", "の" },
            { "ha", "は" }, { "hi", "ひ" }, { "hu", "ふ" }, { "fu", "ふ" }, { "he", "へ" }, { "ho", "ほ" },
            { "ma", "ま" }, { "mi", "み" }, { "mu", "む" }, { "me", "め" }, { "mo", "も" },
            { "ya", "や" }, { "yu", "ゆ" }, { "yo", "よ" },
            { "ra", "ら" }, { "ri", "り" }, { "ru", "る" }, { "re", "れ" }, { "ro", "ろ" },
            { "la", "ら" }, { "li", "り" }, { "lu", "る" }, { "le", "れ" }, { "lo", "ろ" },
            { "wa", "わ" }, { "wo", "を" }, { "wi", "うぃ" }, { "we", "うぇ" },
            { "ga", "が" }, { "gi", "ぎ" }, { "gu", "ぐ" }, { "ge", "げ" }, { "go", "ご" },
            { "za", "ざ" }, { "zi", "じ" }, { "ji", "じ" }, { "zu", "ず" }, { "ze", "ぜ" }, { "zo", "ぞ" },
            { "da", "だ" }, { "di", "ぢ" }, { "du", "づ" }, { "de", "で" }, { "do", "ど" },
            { "ba", "ば" }, { "bi", "び" }, { "bu", "ぶ" }, { "be", "べ" }, { "bo", "ぼ" },
            { "pa", "ぱ" }, { "pi", "ぴ" }, { "pu", "ぷ" }, { "pe", "ぺ" }, { "po", "ぽ" },
            { "va", "ゔぁ" }, { "vi", "ゔぃ" }, { "vu", "ゔ" }, { "ve", "ゔぇ" }, { "vo", "ゔぉ" },
            { "fa", "ふぁ" }, { "fi", "ふぃ" }, { "fe", "ふぇ" }, { "fo", "ふぉ" },
            { "ja", "じゃ" }, { "ju", "じゅ" }, { "je", "じぇ" }, { "jo", "じょ" },
            { "jya", "じゃ" }, { "jyu", "じゅ" }, { "jyo", "じょ" }, { "zya", "じゃ" }, { "zyu", "じゅ" }, { "zyo", "じょ" },
            { "kya", "きゃ" }, { "kyu", "きゅ" }, { "kyo", "きょ" },
            { "sha", "しゃ" }, { "shu", "しゅ" }, { "she", "しぇ" }, { "sho", "しょ" },
            { "sya", "しゃ" }, { "syu", "しゅ" }, { "syo", "しょ" },
            { "cha", "ちゃ" }, { "chu", "ちゅ" }, { "che", "ちぇ" }, { "cho", "ちょ" },
            { "tya", "ちゃ" }, { "tyu", "ちゅ" }, { "tyo", "ちょ" },
            { "nya", "にゃ" }, { "nyu", "にゅ" }, { "nyo", "にょ" },
            { "hya", "ひゃ" }, { "hyu", "ひゅ" }, { "hyo", "ひょ" },
            { "mya", "みゃ" }, { "myu", "みゅ" }, { "myo", "みょ" },
            { "rya", "りゃ" }, { "ryu", "りゅ" }, { "ryo", "りょ" },
            { "lya", "りゃ" }, { "lyu", "りゅ" }, { "lyo", "りょ" },
            { "gya", "ぎゃ" }, { "gyu", "ぎゅ" }, { "gyo", "ぎょ" },
            { "bya", "びゃ" }, { "byu", "びゅ" }, { "byo", "びょ" },
            { "pya", "ぴゃ" }, { "pyu", "ぴゅ" }, { "pyo", "ぴょ" },
            { "dya", "ぢゃ" }, { "dyu", "ぢゅ" }, { "dyo", "ぢょ" },
            { "tsa", "つぁ" }, { "thi", "てぃ" }, { "dhi", "でぃ" }, { "twu", "とぅ" }, { "dwu", "どぅ" },
            { "xa", "ぁ" }, { "xi", "ぃ" }, { "xu", "ぅ" }, { "xe", "ぇ" }, { "xo", "ぉ" },
            { "xya", "ゃ" }, { "xyu", "ゅ" }, { "xyo", "ょ" }, { "xtu", "っ" }, { "ltu", "っ" },
        };
        return table;
    }

    bool isVowel (juce::juce_wchar c)       { return c == 'a' || c == 'i' || c == 'u' || c == 'e' || c == 'o'; }

    juce::String romajiToHiragana (const juce::String& input)
    {
        const auto s = input.toLowerCase();

        if (s.isEmpty() || ! s.containsOnly ("abcdefghijklmnopqrstuvwxyz'"))
            return {};

        const auto& table = romajiTable();
        juce::String out;
        int i = 0;
        const auto n = s.length();

        while (i < n)
        {
            const auto c = s[i];
            const auto next = i + 1 < n ? s[i + 1] : 0;

            if (c == '\'')
            {
                ++i;
                continue;
            }

            if (c == 'n' && ! isVowel (next) && next != 'y')
            {
                // ん. "nn" before a vowel is ん + the n-row ("konnichi"); otherwise both n's are ん.
                const auto afterNext = i + 2 < n ? s[i + 2] : 0;
                out << "ん";
                i += (next == 'n' && ! isVowel (afterNext) && afterNext != 'y') || next == '\'' ? 2 : 1;
                continue;
            }

            // A doubled consonant is a glottal stop: "kitte" -> きって, "matcha" -> まっちゃ.
            if (c == next && ! isVowel (c) && c != 'n')
            {
                out << "っ";
                ++i;
                continue;
            }

            if (c == 't' && s.substring (i + 1).startsWith ("ch"))
            {
                out << "っ";
                ++i;
                continue;
            }

            bool matched = false;

            for (int length = 3; length >= 1 && ! matched; --length)
            {
                if (i + length > n)
                    continue;

                if (const auto it = table.find (s.substring (i, i + length).toStdString()); it != table.end())
                {
                    out << juce::String::fromUTF8 (it->second);
                    i += length;
                    matched = true;
                }
            }

            if (! matched)
                return {};
        }

        return out;
    }

    // Hiragana (and the extended ゔ) -> the vowel it ends on.
    juce::String vowelOfKana (juce::juce_wchar c)
    {
        static const std::pair<const char*, const char*> rows[] {
            { "a", "あかさたなはまやらわがざだばぱぁゃゎ" },
            { "i", "いきしちにひみりぎじぢびぴぃゐ" },
            { "u", "うくすつぬふむゆるぐずづぶぷぅゅゔ" },
            { "e", "えけせてねへめれげぜでべぺぇゑ" },
            { "o", "おこそとのほもよろをごぞどぼぽぉょ" },
            { "n", "ん" },
        };

        for (const auto& [vowel, kana] : rows)
            if (juce::String::fromUTF8 (kana).containsChar (c))
                return vowel;

        return {};
    }

    bool isSmallKana (juce::juce_wchar c)
    {
        return juce::String::fromUTF8 ("ぁぃぅぇぉゃゅょゎっ").containsChar (c);
    }

    bool isHiragana (juce::juce_wchar c)     { return c >= 0x3041 && c <= 0x3096; }
    constexpr juce::juce_wchar longVowelMark = 0x30FC; // ー
}

juce::String toHiragana (const juce::String& lyric)
{
    const auto trimmed = lyric.trim();

    if (auto converted = romajiToHiragana (trimmed); converted.isNotEmpty())
        return converted;

    // Katakana -> hiragana (same order, 0x60 apart); everything else as it is.
    juce::String out;
    bool allJapanese = true;

    for (auto p = trimmed.getCharPointer(); ! p.isEmpty(); ++p)
    {
        auto c = *p;

        if (c >= 0x30A1 && c <= 0x30F6)
            c -= 0x60;
        else if (! isHiragana (c) && c != longVowelMark)
            allJapanese = false;

        out += juce::String::charToString (c);
    }

    return allJapanese ? out : trimmed;
}

juce::String endingVowel (const juce::String& lyric)
{
    const auto kana = toHiragana (lyric);

    // From the end: っ and ー take the vowel before them.
    for (int i = kana.length() - 1; i >= 0; --i)
    {
        const auto c = kana[i];

        if (c == longVowelMark || c == 0x3063 /* っ */)
            continue;

        if (auto vowel = vowelOfKana (c); vowel.isNotEmpty())
            return vowel;

        // Not kana (an English or romaji alias): its last vowel letter, or n.
        const auto lower = juce::String::charToString (c).toLowerCase()[0];
        if (isVowel (lower) || lower == 'n')
            return juce::String::charToString (lower);

        if (lower >= 'a' && lower <= 'z')
            continue; // a consonant at the end: look further back

        break;
    }

    return {};
}

bool isExtension (const juce::String& lyric)
{
    const auto t = lyric.trim();
    return t == "+" || t == "-" || t == juce::String::charToString (longVowelMark);
}

bool isRest (const juce::String& lyric)
{
    const auto t = lyric.trim();
    return t.isEmpty() || t == "R" || t == "r" || t.equalsIgnoreCase ("rest");
}

bool isBreath (const juce::String& lyric)
{
    const auto t = lyric.trim();
    return t.equalsIgnoreCase ("br") || t == "AP" || t == juce::String::fromUTF8 ("息") || t == juce::String::fromUTF8 ("吸")
        || t == juce::String::fromUTF8 ("ブレス");
}

juce::StringArray splitLyrics (const juce::String& text)
{
    juce::StringArray syllables;

    for (const auto& word : juce::StringArray::fromTokens (text, " \t\r\n-　", {}))
    {
        if (word.isEmpty())
            continue;

        if (isExtension (word) || isRest (word))
        {
            syllables.add (word == juce::String::charToString (longVowelMark) ? juce::String ("+") : word);
            continue;
        }

        const auto kana = toHiragana (word);

        if (kana == word.trim() && ! isHiragana (kana[0]))
        {
            syllables.add (word); // not Japanese: one syllable as typed
            continue;
        }

        // Split by mora: small kana and っ join the kana before them; ー holds the vowel.
        for (auto p = kana.getCharPointer(); ! p.isEmpty(); ++p)
        {
            const auto c = *p;

            if (c == longVowelMark)
                syllables.add ("+");
            else if (isSmallKana (c) && ! syllables.isEmpty() && syllables[syllables.size() - 1] != "+")
                syllables.getReference (syllables.size() - 1) += juce::String::charToString (c);
            else
                syllables.add (juce::String::charToString (c));
        }
    }

    return syllables;
}

} // namespace label::vocal::kana
