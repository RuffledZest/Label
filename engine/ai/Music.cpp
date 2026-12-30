#include "ai/Music.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace label::ai::music
{

namespace
{
    // Plain ASCII ("Bb", not "B♭"): every model reads it, and nothing is lost to text encodings.
    const char* const keyNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

    // Single notes are named as the piano roll and the Vocal Editor name them, so the assistant
    // and the user mean the same key. (Keys and chords keep the names musicians use: "Eb major".)
    const char* const noteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    // Krumhansl–Kessler key profiles (major, minor), from the tonic.
    constexpr std::array<double, 12> majorProfile { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    constexpr std::array<double, 12> minorProfile { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

    const std::vector<int> majorSteps { 0, 2, 4, 5, 7, 9, 11 };
    const std::vector<int> minorSteps { 0, 2, 3, 5, 7, 8, 10 };
    const std::vector<int> harmonicMinorSteps { 0, 2, 3, 5, 7, 8, 11 };
    const std::vector<int> majorPentatonicSteps { 0, 2, 4, 7, 9 };
    const std::vector<int> minorPentatonicSteps { 0, 3, 5, 7, 10 };

    int pc (int pitch)    { return ((pitch % 12) + 12) % 12; }

    double correlation (const std::array<double, 12>& a, const std::array<double, 12>& b)
    {
        double ma = 0, mb = 0;
        for (int i = 0; i < 12; ++i) { ma += a[(size_t) i]; mb += b[(size_t) i]; }
        ma /= 12; mb /= 12;
        double num = 0, da = 0, db = 0;
        for (int i = 0; i < 12; ++i)
        {
            const auto x = a[(size_t) i] - ma, y = b[(size_t) i] - mb;
            num += x * y; da += x * x; db += y * y;
        }
        return da > 0 && db > 0 ? num / std::sqrt (da * db) : 0;
    }

    /** How long each pitch class sounds within [from, to). */
    std::array<double, 12> weights (const std::vector<Note>& notes, double from, double to)
    {
        std::array<double, 12> w {};
        for (const auto& n : notes)
        {
            const auto overlap = std::min (to, n.start + n.length) - std::max (from, n.start);
            if (overlap > 0)
                w[(size_t) pc (n.pitch)] += overlap;
        }
        return w;
    }
}

juce::String noteName (int pitch)
{
    return juce::String (noteNames[pc (pitch)]) + juce::String (pitch / 12 - 1);
}

juce::String songKeyName (int root, const juce::String& scale)
{
    return juce::String (keyNames[pc (root)]) + " " + scale.toLowerCase();
}

juce::String Key::name() const
{
    if (kind.isNotEmpty())
        return juce::String (keyNames[tonic]) + " " + kind;
    return juce::String (keyNames[tonic]) + (minor ? " minor" : " major");
}

std::vector<int> Key::scale() const
{
    const auto& steps = kind == "harmonic minor"     ? harmonicMinorSteps
                      : kind == "major pentatonic"   ? majorPentatonicSteps
                      : kind == "minor pentatonic"   ? minorPentatonicSteps
                      : minor                        ? minorSteps
                                                     : majorSteps;
    std::vector<int> s;
    for (auto step : steps)
        s.push_back ((tonic + step) % 12);
    return s;
}

bool Key::contains (int pitch) const
{
    const auto s = scale();
    return std::find (s.begin(), s.end(), pc (pitch)) != s.end();
}

Key detectKey (const std::vector<Note>& notes)
{
    const auto w = weights (notes, -1.0e9, 1.0e9);
    double total = 0;
    for (auto x : w) total += x;

    Key best;
    if (total <= 0)
        return best;

    double bestScore = -2, second = -2;
    for (int tonic = 0; tonic < 12; ++tonic)
        for (const auto minor : { false, true })
        {
            std::array<double, 12> profile {};
            for (int i = 0; i < 12; ++i)
                profile[(size_t) ((tonic + i) % 12)] = (minor ? minorProfile : majorProfile)[(size_t) i];

            const auto score = correlation (w, profile);
            if (score > bestScore)
            {
                second = bestScore;
                bestScore = score;
                best.tonic = tonic;
                best.minor = minor;
            }
            else if (score > second)
            {
                second = score;
            }
        }

    // A clear winner well ahead of the next key is confident; a near tie isn't.
    best.confidence = juce::jlimit (0.0, 1.0, (bestScore - second) * 5.0 + std::max (0.0, bestScore) * 0.5);
    return best;
}

bool parseKey (const juce::String& text, Key& key)
{
    auto t = text.trim();
    if (t.isEmpty())
        return false;

    const auto letter = juce::CharacterFunctions::toUpperCase (t[0]);
    const int natural[] = { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G
    if (letter < 'A' || letter > 'G')
        return false;

    auto tonic = natural[letter - 'A'];
    auto rest = t.substring (1).trimStart();
    if (rest.startsWithChar ('#') || rest.startsWith (juce::String::fromUTF8 ("♯"))) { ++tonic; rest = rest.substring (1); }
    else if (rest.startsWithChar ('b') || rest.startsWith (juce::String::fromUTF8 ("♭"))) { --tonic; rest = rest.substring (1); }

    rest = rest.trim().toLowerCase();

    // A song key's other scales (daw/SongKey, named by songKeyName).
    for (const auto* other : { "harmonic minor", "major pentatonic", "minor pentatonic" })
        if (rest == other)
        {
            key.tonic = pc (tonic);
            key.minor = rest.contains ("minor");
            key.kind = other;
            key.confidence = 1;
            return true;
        }

    // "a minor", "Am", "a" (a bare lower-case letter means minor, as musicians write it)
    const auto minor = rest.startsWith ("min") || rest == "m" || (rest.isEmpty() && juce::CharacterFunctions::isLowerCase (t[0]));
    if (rest.isNotEmpty() && ! minor && ! rest.startsWith ("maj"))
        return false;

    key.tonic = pc (tonic);
    key.minor = minor;
    key.kind = {};
    key.confidence = 1;
    return true;
}

int snapToScale (int pitch, const Key& key)
{
    for (int d = 0; d < 12; ++d)
    {
        if (key.contains (pitch - d)) return pitch - d;
        if (key.contains (pitch + d)) return pitch + d;
    }
    return pitch;
}

int moveByScaleSteps (int pitch, int steps, const Key& key)
{
    auto p = snapToScale (pitch, key);
    const auto dir = steps > 0 ? 1 : -1;
    for (int moved = 0; moved != steps; moved += dir)
    {
        do { p += dir; } while (! key.contains (p));
    }
    return p;
}

double quantize (double start, double grid, double strength, double swing, double barStart)
{
    if (grid <= 0)
        return start;
    const auto line = std::round (start / grid);
    const auto late = std::fmod (std::abs (line - std::round (barStart / grid)), 2.0) == 1.0 ? grid * juce::jlimit (0.0, 1.0, swing) / 3.0 : 0.0;
    const auto target = line * grid + late;
    return start + (target - start) * juce::jlimit (0.0, 1.0, strength);
}

juce::String chordIn (const std::vector<Note>& notes, double from, double to)
{
    const auto w = weights (notes, from, to);
    double total = 0;
    for (auto x : w) total += x;
    if (total <= 0)
        return {};

    struct Shape { const char* suffix; std::vector<int> tones; };
    static const std::vector<Shape> shapes {
        { "", { 0, 4, 7 } }, { "m", { 0, 3, 7 } }, { "dim", { 0, 3, 6 } }, { "aug", { 0, 4, 8 } },
        { "sus4", { 0, 5, 7 } }, { "sus2", { 0, 2, 7 } },
        { "7", { 0, 4, 7, 10 } }, { "maj7", { 0, 4, 7, 11 } }, { "m7", { 0, 3, 7, 10 } },
    };

    // Score: weight on the chord's tones, minus weight outside them, a little less for bigger
    // chords (so a plain triad wins unless the seventh really sounds), and a bonus for the root.
    double best = -1.0e9;
    juce::String name;
    for (int root = 0; root < 12; ++root)
        for (const auto& shape : shapes)
        {
            double inside = 0;
            for (auto t : shape.tones)
                inside += w[(size_t) ((root + t) % 12)];
            const auto score = inside - (total - inside) - 0.08 * total * (double) (shape.tones.size() - 3) + 0.15 * w[(size_t) root];
            if (score > best)
            {
                best = score;
                name = juce::String (keyNames[root]) + shape.suffix;
            }
        }

    return name;
}

} // namespace label::ai::music
