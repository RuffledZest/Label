#include "vocal/diffsinger/Inputs.h"
#include "vocal/english/Pronounce.h"
#include "vocal/utau/Kana.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace label::vocal::diffsinger
{

//==============================================================================
bool Dictionary::isVowel (const std::string& symbol) const
{
    if (symbol == silence || symbol == breath)
        return true;

    const auto it = symbols.find (symbol);
    return it != symbols.end() && it->second == SymbolKind::vowel;
}

bool Dictionary::isGlide (const std::string& symbol) const
{
    const auto it = symbols.find (symbol);
    return it != symbols.end() && it->second == SymbolKind::glide;
}

std::optional<std::string> Dictionary::spell (const std::string& symbol) const
{
    const auto known = [this] (const std::string& s)
    {
        return (symbols.count (s) > 0 || s == silence || s == breath) && tokens.count (s) > 0;
    };

    if (known (symbol))
        return symbol;

    if (! language.empty() && known (language + "/" + symbol))
        return language + "/" + symbol;

    return std::nullopt;
}

//==============================================================================
namespace
{
    bool continuesWord (const VocalNote& note)    { return note.lyric.startsWith ("+"); }

    std::vector<std::string> splitSpaces (const juce::String& text)
    {
        std::vector<std::string> out;

        for (const auto& token : juce::StringArray::fromTokens (text, " \t", ""))
            if (token.isNotEmpty())
                out.push_back (token.toStdString());

        return out;
    }

    /** One English word: Latin letters, with apostrophes or hyphens ("don't", "a-ma-zing"). */
    bool isEnglishWord (const juce::String& text)
    {
        bool letter = false;

        for (auto c : text)
        {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
                letter = true;
            else if (c != '\'' && c != '-')
                return false;
        }

        return letter;
    }

    /** A word's ARPAbet phonemes in lower case, as DiffSinger voices write them ("AY" -> "ay"). */
    std::vector<std::string> arpabet (const juce::String& word)
    {
        std::vector<std::string> out;

        for (const auto& phone : english::pronounce (word.removeCharacters ("-")))
            out.push_back (juce::String (phone).toLowerCase().toStdString());

        return out;
    }

    /** A word's phonemes as the voice spells them, plus what it couldn't spell. */
    std::pair<std::vector<std::string>, std::vector<std::string>> spellWord (const juce::String& lyric, const Dictionary& dictionary)
    {
        const auto text = lyric.trim();

        if (kana::isBreath (text) && dictionary.spell (breath))
            return { { breath }, {} };

        const auto* entry = [&]() -> const std::vector<std::string>*
        {
            for (const auto& key : { text.toStdString(), text.toLowerCase().toStdString() })
                if (const auto it = dictionary.words.find (key); it != dictionary.words.end())
                    return &it->second;

            return nullptr;
        }();

        // Not a dictionary word: an English word is spelled from the CMU dictionary ("sing" ->
        // s ih ng, written the way the voices write ARPAbet); anything else is read as phonemes
        // ("k a").
        const auto raw = entry != nullptr ? *entry
                       : dictionary.lyricsLanguage == "en" && isEnglishWord (text) ? arpabet (text)
                       : splitSpaces (text);

        std::vector<std::string> spelled, rejected;

        for (const auto& symbol : raw)
        {
            if (const auto s = dictionary.spell (symbol))
                spelled.push_back (*s);
            else
                rejected.push_back (symbol);
        }

        return { spelled, rejected };
    }

    std::string joined (const std::vector<std::string>& parts)
    {
        std::string out;

        for (const auto& p : parts)
            out += (out.empty() ? "" : " ") + p;

        return out;
    }

    /** Round half to even, as numpy and .NET do; the frame rule depends on it at exact ties. */
    double roundHalfEven (double x)
    {
        const auto floor = std::floor (x);
        const auto fraction = x - floor;

        if (fraction > 0.5) return floor + 1;
        if (fraction < 0.5) return floor;
        return std::fmod (floor, 2.0) == 0.0 ? floor : floor + 1;
    }

    void requireFrames (double frameSeconds)
    {
        if (! (frameSeconds > 0) || ! std::isfinite (frameSeconds))
            throw std::invalid_argument ("DiffSinger: the frame length must be positive");
    }
}

Phonemized phonemize (const Phrase& notes, const Dictionary& dictionary)
{
    if (! dictionary.spell (silence))
        throw std::invalid_argument ("DiffSinger: the voice's phoneme list has no \"SP\" (silence)");

    Phonemized out;
    out.phones.push_back ({ silence, true, 0, -1 });
    out.groups.push_back ({ 0, notes.empty() ? 60 : notes.front().pitch, -1, 0, 1 });

    if (notes.empty())
        return out;

    out.end = notes.back().end;

    // Words: a note that doesn't continue ("+") starts one.
    std::vector<std::pair<size_t, size_t>> words; // [first note, end note)

    for (size_t i = 0; i < notes.size(); ++i)
    {
        if (continuesWord (notes[i]) && ! words.empty())
            words.back().second = i + 1;
        else
            words.push_back ({ i, i + 1 });
    }

    for (size_t w = 0; w < words.size(); ++w)
    {
        const auto [firstNote, endNote] = words[w];
        out.wordNotes.push_back ((int) firstNote);
        auto [symbols, rejected] = continuesWord (notes[firstNote])
                                       ? std::pair<std::vector<std::string>, std::vector<std::string>> { {}, { "+" } }
                                       : spellWord (notes[firstNote].lyric, dictionary);

        // Spelled by hand: used if the voice knows every phoneme of it.
        if (const auto& edits = notes[firstNote].sounds; ! continuesWord (notes[firstNote]) && ! edits.empty() && edits.front().sound.isNotEmpty())
        {
            std::vector<std::string> own;
            bool known = true;

            for (const auto& symbol : splitSpaces (edits.front().sound))
            {
                const auto s = dictionary.spell (symbol);
                known = known && s.has_value();
                if (s) own.push_back (*s);
            }

            if (known && ! own.empty())
                symbols = std::move (own), rejected.clear();
        }

        if (! rejected.empty())
            out.unrecognised.push_back ({ (int) firstNote, joined (rejected) });
        else if (symbols.empty())
            out.unrecognised.push_back ({ (int) firstNote, notes[firstNote].lyric.toStdString() });

        if (symbols.empty())
            symbols = { silence }; // sung as silence rather than guessed

        // Which phonemes start a note: each vowel, or the glide of consonant-glide-vowel ("kwa").
        const auto count = symbols.size();
        std::vector<bool> starts (count, false);
        bool anyVowel = false;

        for (size_t i = 0; i < count; ++i)
        {
            if (! dictionary.isVowel (symbols[i]))
                continue;

            anyVowel = true;

            if (i >= 2 && dictionary.isGlide (symbols[i - 1]) && ! dictionary.isVowel (symbols[i - 2]))
                starts[i - 1] = true;
            else
                starts[i] = true;
        }

        if (! anyVowel)
            starts[0] = true;

        auto note = firstNote;

        for (size_t i = 0; i < count; ++i)
        {
            if (starts[i] && note < endNote)
            {
                out.groups.push_back ({ notes[note].start, notes[note].pitch, (int) note, (int) out.phones.size(), 0 });
                ++note;
            }

            out.phones.push_back ({ symbols[i], dictionary.isVowel (symbols[i]), (int) out.groups.size() - 1, (int) w });
            ++out.groups.back().phoneCount;
        }
    }

    out.groups[0].position = out.groups.size() > 1 ? out.groups[1].position - leadInSeconds : notes.front().start - leadInSeconds;
    return out;
}

std::vector<int> shownOn (const Phonemized& p)
{
    std::vector<int> shown (p.phones.size(), -1);
    auto next = p.groups.back().note;

    for (auto i = p.phones.size(); i-- > 1;)
    {
        const auto own = p.groups[(size_t) p.phones[i].group].note;

        if (p.phones[i].vowel && own >= 0)
            next = own;

        shown[i] = std::max (0, p.phones[i].vowel ? own : next);
    }

    return shown;
}

void applyTimingEdits (Phonemized& p, const Phrase& notes, double frameSeconds)
{
    requireFrames (frameSeconds);
    const auto shown = shownOn (p);
    std::map<int, size_t> count; // phonemes seen so far under each note

    for (size_t i = 1; i < p.phones.size(); ++i)
    {
        const auto note = shown[i];
        const auto k = count[note]++;

        if (note < 0 || (size_t) note >= notes.size() || k >= notes[(size_t) note].sounds.size())
            continue;

        const auto lead = notes[(size_t) note].sounds[k].leadMs / 1000.0;

        if (lead == 0)
            continue;

        auto& phone = p.phones[i];
        auto& before = p.phones[i - 1];
        const auto earliest = before.start + frameSeconds, latest = phone.end - frameSeconds;

        if (earliest <= latest)
            phone.start = before.end = std::clamp (phone.start - lead, earliest, latest);
    }
}

std::vector<int64_t> tokenize (const std::vector<std::string>& symbols, const Dictionary& dictionary)
{
    std::vector<int64_t> out;
    out.reserve (symbols.size());

    for (const auto& s : symbols)
    {
        const auto it = dictionary.tokens.find (s);

        if (it == dictionary.tokens.end())
            throw std::invalid_argument ("DiffSinger: the model's phoneme list has no \"" + s + "\"");

        out.push_back (it->second);
    }

    return out;
}

DurationInputs durationInputs (const Phonemized& p, const Dictionary& dictionary, double frameSeconds)
{
    requireFrames (frameSeconds);
    DurationInputs in;

    std::vector<std::string> symbols;

    for (const auto& phone : p.phones)
    {
        symbols.push_back (phone.symbol);
        in.phMidi.push_back (p.groups[(size_t) phone.group].pitch);
    }

    in.tokens = tokenize (symbols, dictionary);

    std::vector<double> lengths;

    for (size_t g = 0; g < p.groups.size(); ++g)
    {
        in.wordDiv.push_back (p.groups[g].phoneCount);
        const auto next = g + 1 < p.groups.size() ? p.groups[g + 1].position : p.end;
        lengths.push_back (std::max (0.0, next - p.groups[g].position));
    }

    in.wordDur = toFrames (lengths, frameSeconds);
    return in;
}

std::vector<double> defaultLengths (const Phonemized& p, double frameSeconds, double consonantSeconds)
{
    requireFrames (frameSeconds);
    std::vector<double> seconds (p.phones.size(), 0.0);

    for (size_t g = 0; g < p.groups.size(); ++g)
    {
        const auto& group = p.groups[g];
        const auto first = (size_t) group.firstPhone, last = first + (size_t) group.phoneCount;

        if (g == 0)
        {
            // Consonants before the first note: their own length, ending on it.
            for (auto i = first + 1; i < last; ++i)
                seconds[i] = consonantSeconds;

            seconds[first] = std::max (0.0, leadInSeconds - consonantSeconds * (double) (last - first - 1));
            continue;
        }

        const auto next = g + 1 < p.groups.size() ? p.groups[g + 1].position : p.end;
        const auto span = std::max (0.0, next - group.position);

        size_t vowels = 0;

        for (auto i = first; i < last; ++i)
            vowels += p.phones[i].vowel ? 1 : 0;

        const auto consonants = (last - first) - vowels;

        if (vowels == 0)
        {
            for (auto i = first; i < last; ++i)
                seconds[i] = span / (double) consonants;

            continue;
        }

        const auto consonant = consonants > 0 ? std::min (consonantSeconds, 0.5 * span / (double) consonants) : 0.0;
        const auto vowel = (span - consonant * (double) consonants) / (double) vowels;

        for (auto i = first; i < last; ++i)
            seconds[i] = p.phones[i].vowel ? vowel : consonant;
    }

    std::vector<double> frames;
    frames.reserve (seconds.size());

    for (auto s : seconds)
        frames.push_back (s / frameSeconds);

    return frames;
}

void fitTimings (Phonemized& p, const std::vector<double>& lengths, double frameSeconds)
{
    requireFrames (frameSeconds);

    if (lengths.size() != p.phones.size())
        throw std::invalid_argument ("DiffSinger: " + std::to_string (lengths.size()) + " lengths for "
                                     + std::to_string (p.phones.size()) + " phonemes");

    const auto length = [&] (size_t i) { return std::isfinite (lengths[i]) ? std::max (0.0, lengths[i]) : 0.0; };

    for (size_t g = 0; g < p.groups.size(); ++g)
    {
        const auto& group = p.groups[g];
        const auto first = (size_t) group.firstPhone, last = first + (size_t) group.phoneCount;

        if (g == 0)
        {
            // The consonants before the first note keep their suggested lengths and end on it.
            auto t = p.groups.size() > 1 ? p.groups[1].position : p.end;

            for (auto i = last; i-- > first + 1;)
            {
                p.phones[i].end = t;
                t -= length (i) * frameSeconds;
                p.phones[i].start = t;
            }

            p.phones[first].end = t;
            p.phones[first].start = std::min (t, group.position);
            continue;
        }

        // Later groups: stretched to run from this note to the next group (or the phrase's end).
        const auto next = g + 1 < p.groups.size() ? p.groups[g + 1].position : p.end;
        const auto span = std::max (0.0, next - group.position);

        double total = 0;

        for (auto i = first; i < last; ++i)
            total += length (i);

        auto t = group.position;

        for (auto i = first; i < last; ++i)
        {
            const auto share = total > 0 ? length (i) / total : 1.0 / (double) (last - first);
            p.phones[i].start = t;
            t = (i + 1 == last) ? next : t + span * share;
            p.phones[i].end = std::max (p.phones[i].start, t);
        }
    }
}

//==============================================================================
std::vector<int64_t> toFrames (const std::vector<double>& seconds, double frameSeconds)
{
    requireFrames (frameSeconds);
    std::vector<int64_t> out;
    out.reserve (seconds.size());

    double total = 0;
    int64_t previous = 0;

    for (auto s : seconds)
    {
        if (s < 0 || ! std::isfinite (s))
            throw std::invalid_argument ("DiffSinger: a phoneme can't be " + std::to_string (s) + " s long");

        total += s;
        const auto boundary = (int64_t) roundHalfEven (total / frameSeconds + 0.5);
        out.push_back (boundary - previous);
        previous = boundary;
    }

    return out;
}

FrameGrid frameGrid (const Phonemized& p, double frameSeconds)
{
    requireFrames (frameSeconds);

    FrameGrid grid;
    grid.frameSeconds = frameSeconds;

    if (p.phones.size() < 2)
        throw std::invalid_argument ("DiffSinger: a phrase with nothing to sing");

    const auto head = FrameGrid::headFrames * frameSeconds;
    grid.start = p.phones[1].start - head;

    std::vector<double> seconds;
    const auto add = [&] (const std::string& symbol, double length, int phone)
    {
        grid.symbols.push_back (symbol);
        grid.phone.push_back (phone);
        seconds.push_back (length);
    };

    add (silence, head, -1);

    for (size_t i = 1; i < p.phones.size(); ++i)
    {
        const auto& phone = p.phones[i];

        if (phone.end < phone.start)
            throw std::invalid_argument ("DiffSinger: phoneme \"" + phone.symbol + "\" ends before it starts");

        if (i > 1)
            if (const auto gap = phone.start - p.phones[i - 1].end; gap > 0)
                add (silence, gap, -1);

        add (phone.symbol, phone.end - phone.start, (int) i);
    }

    add (silence, FrameGrid::tailFrames * frameSeconds, -1);

    grid.durations = toFrames (seconds, frameSeconds);
    grid.totalFrames = std::accumulate (grid.durations.begin(), grid.durations.end(), (int64_t) 0);
    return grid;
}

Words wordDivisions (const FrameGrid& grid, const Phonemized& p)
{
    const auto count = (int64_t) grid.symbols.size();

    if (count < 2 || grid.durations.size() != grid.symbols.size())
        throw std::invalid_argument ("DiffSinger: the frame grid is incomplete");

    std::vector<int64_t> vowels;

    for (int64_t i = 0; i < count; ++i)
        if (const auto phone = grid.phone[(size_t) i]; phone >= 0 && p.phones[(size_t) phone].vowel)
            vowels.push_back (i);

    if (vowels.empty())
        vowels.push_back (count - 2); // the last real phoneme

    Words words;
    words.div.push_back (vowels.front()); // the head silence and any consonants before the first vowel

    for (size_t v = 1; v < vowels.size(); ++v)
        words.div.push_back (vowels[v] - vowels[v - 1]);

    words.div.push_back ((count - 1) - vowels.back());
    words.div.push_back (1); // the tail silence is a word of its own

    // The head silence always comes before the first vowel, so no word is empty unless the grid is malformed.
    for (auto d : words.div)
        if (d <= 0)
            throw std::invalid_argument ("DiffSinger: an empty word in the phrase");

    size_t offset = 0;

    for (auto d : words.div)
    {
        int64_t sum = 0;

        for (int64_t j = 0; j < d; ++j)
            sum += grid.durations[offset + (size_t) j];

        words.dur.push_back (sum);
        offset += (size_t) d;
    }

    return words;
}

std::vector<int64_t> fitSum (std::vector<int64_t> frames, int64_t total)
{
    if (frames.empty())
        return frames;

    const auto sum = std::accumulate (frames.begin(), frames.end(), (int64_t) 0);
    frames.back() += total - sum;

    if (frames.back() < 0)
    {
        auto deficit = -frames.back();
        frames.back() = 0;

        for (auto i = frames.size() - 1; i-- > 0 && deficit > 0;)
        {
            const auto take = std::min (frames[i], deficit);
            frames[i] -= take;
            deficit -= take;
        }

        if (deficit > 0)
            throw std::invalid_argument ("DiffSinger: can't fit the note lengths to " + std::to_string (total) + " frames");
    }

    return frames;
}

NoteInputs noteInputs (const Phrase& notes, const Phonemized& p, const FrameGrid& grid)
{
    NoteInputs in;

    if (notes.empty())
        throw std::invalid_argument ("DiffSinger: a phrase with no notes");

    constexpr double touch = 0.001; // a phoneme within 1 ms of a note's edge isn't sung on it
    std::vector<double> seconds;

    const auto add = [&] (double length, int pitch, bool rest, int note)
    {
        seconds.push_back (std::max (0.0, length));
        in.midi.push_back ((float) pitch);
        in.rest.push_back (rest);
        in.note.push_back (note);
    };

    // The head: the padding and any consonants before the first note.
    add (notes.front().start - grid.start, notes.front().pitch, true, 0);
    auto previousEnd = notes.front().start;

    for (size_t n = 0; n < notes.size(); ++n)
    {
        const auto& note = notes[n];

        if (const auto gap = note.start - previousEnd; gap > 0)
            add (gap, note.pitch, true, (int) n - 1);

        bool rest = false;

        if (continuesWord (note))
        {
            rest = in.rest.back(); // a held note is sung (or not) like the note it continues
        }
        else
        {
            rest = true; // unless a vowel is sung on it

            for (size_t i = 1; i < p.phones.size(); ++i)
            {
                const auto& phone = p.phones[i];

                if (phone.end > note.start + touch && phone.start < note.end - touch
                    && phone.vowel && phone.symbol != silence && phone.symbol != breath)
                    rest = false;
            }
        }

        add (note.length(), note.pitch, rest, (int) n);
        previousEnd = note.end;
    }

    // The tail padding.
    add (FrameGrid::tailFrames * grid.frameSeconds, notes.back().pitch, true, (int) notes.size() - 1);

    // A rest takes the pitch of its nearest sung neighbour; a run of rests between two notes is
    // split down the middle.
    const auto count = in.rest.size();

    if (std::all_of (in.rest.begin(), in.rest.end(), [] (bool r) { return r; }))
    {
        std::fill (in.midi.begin(), in.midi.end(), 60.0f);
    }
    else
    {
        for (size_t i = 0; i < count; ++i)
        {
            if (! in.rest[i])
                continue;

            auto j = i + 1;

            while (j < count && in.rest[j])
                ++j;

            if (i == 0)
                std::fill (in.midi.begin(), in.midi.begin() + (std::ptrdiff_t) j, in.midi[j]);
            else if (j == count)
                std::fill (in.midi.begin() + (std::ptrdiff_t) i, in.midi.end(), in.midi[i - 1]);
            else
            {
                const auto middle = (i + j + 1) / 2;
                std::fill (in.midi.begin() + (std::ptrdiff_t) i, in.midi.begin() + (std::ptrdiff_t) middle, in.midi[i - 1]);
                std::fill (in.midi.begin() + (std::ptrdiff_t) middle, in.midi.begin() + (std::ptrdiff_t) j, in.midi[j]);
            }

            i = j;
        }
    }

    in.frames = fitSum (toFrames (seconds, grid.frameSeconds), grid.totalFrames);
    return in;
}

//==============================================================================
std::vector<float> sample (const Curve& curve, const FrameGrid& grid)
{
    std::vector<float> out ((size_t) grid.totalFrames, 0.0f);

    if (! curve.isEmpty())
        for (int64_t f = 0; f < grid.totalFrames; ++f)
            out[(size_t) f] = curve.valueAt (grid.timeOfFrame (f));

    return out;
}

std::vector<float> pitchLine (const Phonemized& p, const FrameGrid& grid, const Expression& expression)
{
    // Each phoneme's pitch: a vowel its note's, a consonant the next vowel's.
    std::vector<float> phonePitch (p.phones.size(), 60.0f);
    auto carry = (float) p.groups.back().pitch;

    for (auto i = p.phones.size(); i-- > 0;)
    {
        if (p.phones[i].vowel && p.phones[i].group > 0)
            carry = (float) p.groups[(size_t) p.phones[i].group].pitch;

        phonePitch[i] = carry;
    }

    // Per padded phoneme: padding takes the phoneme before it (the head, the one after).
    std::vector<float> segmentPitch (grid.symbols.size(), carry);
    float previous = p.phones.size() > 1 ? phonePitch[1] : carry;

    for (size_t s = 0; s < grid.symbols.size(); ++s)
    {
        if (grid.phone[s] >= 0)
            previous = phonePitch[(size_t) grid.phone[s]];

        segmentPitch[s] = previous;
    }

    std::vector<float> line;
    line.reserve ((size_t) grid.totalFrames);

    for (size_t s = 0; s < grid.durations.size(); ++s)
        line.insert (line.end(), (size_t) grid.durations[s], segmentPitch[s]);

    const auto cents = sample (expression[Param::pitch], grid);

    for (size_t f = 0; f < line.size(); ++f)
        line[f] += cents[f] / 100.0f;

    return line;
}

std::vector<float> toHz (const std::vector<float>& noteNumbers)
{
    std::vector<float> out;
    out.reserve (noteNumbers.size());

    for (auto n : noteNumbers)
        out.push_back ((float) (440.0 * std::pow (2.0, ((double) n - 69.0) / 12.0)));

    return out;
}

void applyUserOffsets (Variance& v, const FrameGrid& grid, const Expression& expression)
{
    const auto apply = [&] (std::vector<float>& curve, const Curve* lane, float scale, float low, float high)
    {
        if (curve.empty())
            return;

        if ((int64_t) curve.size() != grid.totalFrames)
            throw std::invalid_argument ("DiffSinger: a variance curve has " + std::to_string (curve.size())
                                         + " frames, the phrase " + std::to_string (grid.totalFrames));

        const auto user = lane != nullptr ? sample (*lane, grid) : std::vector<float> (curve.size(), 0.0f);

        for (size_t f = 0; f < curve.size(); ++f)
            curve[f] = std::clamp (curve[f] + user[f] * scale, low, high);
    };

    apply (v.energy, &expression[Param::volume], 1.0f, -96.0f, 0.0f);
    apply (v.breathiness, &expression[Param::breath], 12.0f, -96.0f, 0.0f);
    apply (v.voicing, nullptr, 0.0f, -96.0f, 0.0f); // no Voicing lane yet (step 6): clamped only
    apply (v.tension, &expression[Param::tension], 5.0f, -10.0f, 10.0f);
}

std::vector<float> keyShift (const FrameGrid& grid, const Expression& expression, float rangeLow, float rangeHigh)
{
    auto out = sample (expression[Param::gender], grid);

    for (auto& g : out)
    {
        const auto semitones = -3.0f * std::clamp (g, -1.0f, 1.0f); // +1 = deeper = formants down
        const auto share = semitones >= 0 ? (rangeHigh > 0 ? semitones / rangeHigh : 0.0f)
                                          : (rangeLow < 0 ? semitones / -rangeLow : 0.0f);
        g = std::clamp (share, -1.0f, 1.0f);
    }

    return out;
}

} // namespace label::vocal::diffsinger
