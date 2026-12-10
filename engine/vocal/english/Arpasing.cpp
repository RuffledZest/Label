#include "vocal/english/Arpasing.h"
#include "vocal/english/English.h"
#include "vocal/utau/Kana.h"
#include "vocal/utau/Voicebank.h"

#include <algorithm>
#include <set>

namespace label::vocal::english
{

namespace
{
    /** The longest gap between two notes still sung as one line (splitPhrases' default): the
        sounds across it join ("ih ng"), across a longer one they end and start ("ng -", "- n"). */
    constexpr double joinGapSeconds = 0.02;

    juce::String nameOf (const std::string& phone)     { return juce::String (phone).toLowerCase(); }

    /** The bank's entry for a sound at a pitch: with its prefix.map text first, then without. */
    const OtoEntry* findSound (const Voicebank& bank, const juce::String& sound, int pitch)
    {
        const auto& affix = bank.affixFor (pitch);

        if (affix.prefix.isNotEmpty() || affix.suffix.isNotEmpty())
            if (const auto* entry = bank.find (affix.prefix + sound + affix.suffix))
                return entry;

        return bank.find (sound);
    }

    bool isFricative (const std::string& c)
    {
        static const std::set<std::string> fricatives { "S", "Z", "SH", "ZH", "F", "V", "TH", "DH", "HH", "CH", "JH" };
        return fricatives.count (c) > 0;
    }

    /** How long a consonant in a cluster is held: a hiss longer than a stop or a nasal. */
    double consonantSeconds (const std::string& c)     { return isFricative (c) ? 0.08 : 0.06; }

    /** A vowel of the line: its phoneme and the stretches of notes it is sung over. */
    struct LineVowel
    {
        std::string phone;
        std::vector<Span> spans;
    };

    /** Notes sung without a break: the vowels, and the consonants around them. clusters[0] comes
        before the first vowel, clusters[v] between vowels v - 1 and v, clusters.back() after the
        last. */
    struct Line
    {
        std::vector<LineVowel> vowels;
        std::vector<std::vector<std::string>> clusters { {} };
    };

    /** One sound of the line, anchored where its point (the oto's preutterance) is sung. */
    struct Piece
    {
        double at = 0;
        juce::String sound;
        const VocalNote* from = nullptr;
        bool consonantOnly = false;
    };

    class LineSinger
    {
    public:
        LineSinger (const Voicebank& b, double notBefore) : bank (b), earliest (notBefore) {}

        void sing (const Line& line, std::vector<VocalNote>& out)
        {
            const auto& vowels = line.vowels;

            for (size_t v = 0; v < vowels.size(); ++v)
            {
                const auto& vowel = vowels[v];
                const auto& first = vowel.spans.front();
                const auto& cluster = line.clusters[v];
                const auto vowelName = nameOf (vowel.phone);
                const auto before = v == 0 ? juce::String ("-") : nameOf (vowels[v - 1].phone);
                const auto* lastBefore = v == 0 ? nullptr : &vowels[v - 1].spans.back();

                // The sound on the beat: into the vowel from its consonant, from the vowel
                // before, or from silence; the vowel on its own if the bank lacks the join.
                const auto into = cluster.empty() ? before + " " + vowelName : nameOf (cluster.back()) + " " + vowelName;
                const auto main = firstFound ({ into, vowelName, "- " + vowelName }, first.note->pitch);

                if (! cluster.empty())
                {
                    // The consonants, backwards from where the beat's sound starts its consonant.
                    // Between two vowels they take the end of the note before (at most 60% of it).
                    const auto* mainEntry = findSound (bank, main, first.note->pitch);
                    const auto lead = mainEntry != nullptr && main == into
                                        ? juce::jlimit (0.02, 0.4, mainEntry->preutterance / 1000.0)
                                        : consonantSeconds (cluster.back());

                    auto onsets = layOut (cluster, first.start - lead);
                    const auto limit = lastBefore != nullptr ? lastBefore->start + 0.4 * (lastBefore->end - lastBefore->start) : earliest;
                    fit (onsets, limit, first.start);

                    const auto* from = lastBefore != nullptr ? lastBefore->note : first.note;

                    for (size_t k = 0; k < cluster.size(); ++k)
                    {
                        const auto sound = (k == 0 ? before : nameOf (cluster[k - 1])) + " " + nameOf (cluster[k]);
                        if (findSound (bank, sound, from->pitch) != nullptr)
                            pieces.push_back ({ onsets[k], sound, from, true });
                    }
                }

                pieces.push_back ({ first.start, main, first.note, false });

                for (size_t s = 1; s < vowel.spans.size(); ++s)
                    pieces.push_back ({ vowel.spans[s].start, "+", vowel.spans[s].note, false });
            }

            // After the last vowel: its consonants, then into silence, in the note's last part.
            const auto& last = vowels.back().spans.back();
            const auto& coda = line.clusters.back();
            const auto end = last.end;
            const auto release = std::min (0.15, 0.3 * (end - last.start));
            const auto lastName = nameOf (vowels.back().phone);

            if (! coda.empty())
            {
                auto onsets = layOut (coda, end - release - consonantSeconds (coda.back()));
                fit (onsets, last.start + 0.4 * (end - last.start), end - release);

                for (size_t k = 0; k < coda.size(); ++k)
                {
                    const auto sound = (k == 0 ? lastName : nameOf (coda[k - 1])) + " " + nameOf (coda[k]);
                    if (findSound (bank, sound, last.note->pitch) != nullptr)
                        pieces.push_back ({ onsets[k], sound, last.note, true });
                }
            }

            const auto ending = (coda.empty() ? lastName : nameOf (coda.back())) + " -";
            if (findSound (bank, ending, last.note->pitch) != nullptr)
                pieces.push_back ({ end - release, ending, last.note, false });

            emit (end, out);
        }

    private:
        const Voicebank& bank;
        double earliest;
        std::vector<Piece> pieces;

        /** The first of `names` the bank has at this pitch; the first if it has none (so the
            phonemizer reports it missing). */
        juce::String firstFound (std::initializer_list<juce::String> names, int pitch) const
        {
            for (const auto& name : names)
                if (findSound (bank, name, pitch) != nullptr)
                    return name;

            return *names.begin();
        }

        /** Where each consonant of a cluster starts, the last one at `lastOnset`. */
        static std::vector<double> layOut (const std::vector<std::string>& cluster, double lastOnset)
        {
            std::vector<double> onsets (cluster.size());
            onsets.back() = lastOnset;

            for (size_t k = cluster.size() - 1; k-- > 0;)
                onsets[k] = onsets[k + 1] - consonantSeconds (cluster[k]);

            return onsets;
        }

        /** Squeezes the onsets towards `anchor` so the first isn't before `limit`. */
        static void fit (std::vector<double>& onsets, double limit, double anchor)
        {
            if (onsets.empty() || onsets.front() >= limit || anchor <= limit)
                return;

            const auto scale = (anchor - limit) / (anchor - onsets.front());

            for (auto& t : onsets)
                t = anchor - (anchor - t) * scale;
        }

        /** The pieces as notes, each lasting until the next one's point; the last to the line's end. */
        void emit (double lineEnd, std::vector<VocalNote>& out)
        {
            std::stable_sort (pieces.begin(), pieces.end(), [] (const Piece& a, const Piece& b) { return a.at < b.at; });

            auto floor = std::max (0.0, earliest);

            for (auto& p : pieces)
            {
                p.at = std::max (p.at, floor);
                floor = p.at + 0.01;
            }

            for (size_t i = 0; i < pieces.size(); ++i)
            {
                const auto& p = pieces[i];
                const auto end = i + 1 < pieces.size() ? pieces[i + 1].at : std::max (lineEnd, p.at + 0.01);

                auto n = *p.from;
                n.start = p.at;
                n.end = end;
                n.lyric = p.sound;
                n.consonantOnly = p.consonantOnly;
                out.push_back (std::move (n));
            }

            pieces.clear();
        }
    };
}

//==============================================================================
bool isArpasing (const Voicebank& bank)
{
    // Common joins with ARPAbet's two-letter vowels ("ih", "aw"): Japanese banks, even romaji ones
    // ("a ka", "a k"), write vowels with one letter, so none of these can be theirs.
    static const char* const joins[] { "- aa", "aa -", "s aa", "aa s", "- ih", "ih -", "s ih", "ih ng", "ih n", "iy -", "- iy",
                                       "- ah", "ah -", "ah s", "ng ah", "s ao", "ao ng", "n aw", "aw -", "- eh", "eh -", "t ah" };

    std::set<std::pair<juce::String, juce::String>> affixes { { {}, {} } };
    for (int pitch = 0; pitch < 128; ++pitch)
        affixes.insert ({ bank.affixFor (pitch).prefix, bank.affixFor (pitch).suffix });

    for (const auto& [prefix, suffix] : affixes)
    {
        int found = 0;

        for (const auto* join : joins)
            if (bank.find (prefix + join + suffix) != nullptr)
                ++found;

        if (found >= 4)
            return true;
    }

    return false;
}

std::vector<VocalNote> toArpasing (std::vector<VocalNote> notes, const Voicebank& bank)
{
    std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });

    std::vector<VocalNote> out;
    out.reserve (notes.size() * 4);

    for (size_t i = 0; i < notes.size();)
    {
        if (! isWord (notes[i].lyric))
        {
            out.push_back (notes[i++]);
            continue;
        }

        // A line: words (each with its "+" notes) that follow one another without a break.
        Line line;
        auto j = i;

        while (j < notes.size() && isWord (notes[j].lyric)
               && (j == i || notes[j].start - notes[j - 1].end <= joinGapSeconds))
        {
            auto k = j + 1;
            while (k < notes.size() && kana::isExtension (notes[k].lyric))
                ++k;

            const auto sounds = syllables (notes[j].lyric);
            const auto spans = spreadWord (notes, j, k, sounds.size());

            for (size_t s = 0; s < sounds.size(); ++s)
            {
                auto& cluster = line.clusters.back();
                cluster.insert (cluster.end(), sounds[s].onset.begin(), sounds[s].onset.end());
                line.vowels.push_back ({ sounds[s].vowel, spans[s] });
                line.clusters.push_back (sounds[s].coda);
            }

            j = k;
        }

        LineSinger (bank, out.empty() ? 0.0 : out.back().end).sing (line, out);
        i = j;
    }

    carrySoundEdits (out);
    return out;
}

std::vector<VocalNote> forBank (std::vector<VocalNote> notes, const Voicebank& bank)
{
    return isArpasing (bank) ? toArpasing (std::move (notes), bank) : toJapanese (std::move (notes), bank);
}

} // namespace label::vocal::english
