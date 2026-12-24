// From notes to DiffSinger model inputs (engine/vocal/diffsinger/Inputs; M6 step 4). No model
// is loaded: these check the phonemes, timings, frame grid and curves the models will be fed.
#include <doctest.h>

#include "vocal/diffsinger/Inputs.h"

#include <cmath>
#include <cstddef>
#include <numeric>

using namespace label::vocal;
using namespace label::vocal::diffsinger;

namespace
{
    constexpr double frame = 0.01; // 10 ms frames keep the numbers readable

    /** A small English voice: ARPAbet-like phonemes, l and w as glides. */
    Dictionary englishVoice()
    {
        Dictionary d;
        d.words = { { "sweet", { "s", "w", "iy", "t" } },
                    { "blind", { "b", "l", "ay", "n", "d" } },
                    { "a", { "ah" } },
                    { "amazing", { "ah", "m", "ey", "z", "ih", "ng" } },
                    { "hm", { "h", "m" } } };

        for (const auto* v : { "iy", "ay", "ah", "ey", "ih" })
            d.symbols[v] = SymbolKind::vowel;

        for (const auto* g : { "w", "l" })
            d.symbols[g] = SymbolKind::glide;

        for (const auto* c : { "s", "t", "b", "n", "d", "m", "z", "ng", "h", "k" })
            d.symbols[c] = SymbolKind::consonant;

        int64_t id = 0;

        for (const auto* p : { "SP", "AP", "s", "w", "iy", "t", "b", "l", "ay", "n", "d", "ah", "m", "ey", "z", "ih", "ng", "h", "k" })
            d.tokens[p] = id++;

        return d;
    }

    VocalNote note (double start, double end, int pitch, const char* lyric)
    {
        return { start, end, pitch, juce::String::fromUTF8 (lyric), 1.0f };
    }

    std::vector<std::string> symbolsOf (const Phonemized& p)
    {
        std::vector<std::string> out;

        for (const auto& phone : p.phones)
            out.push_back (phone.symbol);

        return out;
    }

    std::vector<std::string> groupSymbols (const Phonemized& p, size_t g)
    {
        std::vector<std::string> out;

        for (int i = 0; i < p.groups[g].phoneCount; ++i)
            out.push_back (p.phones[(size_t) (p.groups[g].firstPhone + i)].symbol);

        return out;
    }

    int64_t sum (const std::vector<int64_t>& v)    { return std::accumulate (v.begin(), v.end(), (int64_t) 0); }

    /** Where a padded phoneme's frames start, and a frame in its middle. */
    int64_t firstFrame (const FrameGrid& grid, size_t segment)
    {
        return std::accumulate (grid.durations.begin(), grid.durations.begin() + (std::ptrdiff_t) segment, (int64_t) 0);
    }

    size_t middleFrame (const FrameGrid& grid, size_t segment)
    {
        return (size_t) (firstFrame (grid, segment) + grid.durations[segment] / 2);
    }

    /** Frame counts that came from rounding may be one off where a boundary sits on a tie
        (x.5 frames) and floating point lands either side of it; exact ties are checked on their
        own in the first test. */
    bool aboutFrames (int64_t actual, double expected)    { return std::abs ((double) actual - expected) <= 1.0; }

    /** "sweet blind" on two notes, timed with each phoneme's own suggested length. */
    Phonemized sweetBlind (const std::vector<double>& lengths)
    {
        auto p = phonemize ({ note (1.0, 1.5, 62, "sweet"), note (1.5, 2.0, 64, "blind") }, englishVoice());
        fitTimings (p, lengths, frame);
        return p;
    }
}

TEST_CASE ("DiffSinger frames: lengths become frames by rounding the running total, half to even")
{
    // Rounding each 13 ms phoneme alone would give 1 frame each (40 ms for 52 ms of singing);
    // the running total keeps the end on time: boundaries round(1.3 + .5)=2, round(2.6 + .5)=3, 4, 6.
    CHECK (toFrames ({ 0.013, 0.013, 0.013, 0.013 }, frame) == std::vector<int64_t> { 2, 1, 1, 2 });

    // Exact ties go to the even frame, as numpy (DiffSinger's training) and .NET (OpenUtau) do:
    // 2 + .5 -> 2, 3 + .5 -> 4.
    CHECK (toFrames ({ 0.5, 0.25 }, 0.25) == std::vector<int64_t> { 2, 2 });

    // The total never drifts: a minute of 37 ms phonemes ends within one frame of a minute.
    const std::vector<double> many (1622, 0.037);
    CHECK (std::abs (sum (toFrames (many, 512.0 / 44100.0)) - (int64_t) std::llround (1622 * 0.037 / (512.0 / 44100.0))) <= 1);

    CHECK_THROWS_AS (toFrames ({ 0.1, -0.01 }, frame), std::invalid_argument);
    CHECK_THROWS_AS (toFrames ({ 0.1 }, 0.0), std::invalid_argument);
}

TEST_CASE ("DiffSinger phonemes: each vowel starts its note, the consonants before it end the note before")
{
    const auto p = phonemize ({ note (1.0, 1.5, 62, "sweet"), note (1.5, 2.0, 64, "Blind") }, englishVoice());

    CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "s", "w", "iy", "t", "b", "l", "ay", "n", "d" });
    REQUIRE (p.groups.size() == 3);

    // Group 0: the opening silence and the consonant sung before the first note.
    CHECK (groupSymbols (p, 0) == std::vector<std::string> { "SP", "s" });
    // In consonant-glide-vowel ("swee", "bli") the glide lands on the note, not the vowel.
    CHECK (groupSymbols (p, 1) == std::vector<std::string> { "w", "iy", "t", "b" });
    CHECK (groupSymbols (p, 2) == std::vector<std::string> { "l", "ay", "n", "d" });

    CHECK (p.groups[1].position == 1.0);
    CHECK (p.groups[1].note == 0);
    CHECK (p.groups[2].pitch == 64);
    CHECK (p.groups[0].position == doctest::Approx (1.0 - leadInSeconds));
    CHECK (p.end == 2.0);
    CHECK (p.unrecognised.empty());
    CHECK (p.phones[2].word == 0);
    CHECK (p.phones[5].word == 1);
    CHECK (p.phones[3].vowel);
    CHECK_FALSE (p.phones[2].vowel);
}

TEST_CASE ("DiffSinger phonemes: a word over several notes spreads its vowels; extra notes hold the last")
{
    const auto dict = englishVoice();

    SUBCASE ("two vowels over two notes")
    {
        const auto p = phonemize ({ note (0, 1, 60, "amazing"), note (1, 2, 62, "+"), note (2, 3, 64, "+") }, dict);
        REQUIRE (p.groups.size() == 4);
        CHECK (groupSymbols (p, 1) == std::vector<std::string> { "ah", "m" });
        CHECK (groupSymbols (p, 2) == std::vector<std::string> { "ey", "z" });
        CHECK (groupSymbols (p, 3) == std::vector<std::string> { "ih", "ng" });
        CHECK (p.groups[3].note == 2);
    }

    SUBCASE ("one vowel over three notes: the vowel holds, the extra notes start nothing")
    {
        const auto p = phonemize ({ note (0, 1, 60, "a"), note (1, 2, 62, "+"), note (2, 3, 64, "+") }, dict);
        REQUIRE (p.groups.size() == 2);
        CHECK (groupSymbols (p, 1) == std::vector<std::string> { "ah" });
        CHECK (p.end == 3.0);
    }

    SUBCASE ("more vowels than notes: the extra ones stay on the last note")
    {
        const auto p = phonemize ({ note (0, 1, 60, "amazing") }, dict);
        REQUIRE (p.groups.size() == 2);
        CHECK (groupSymbols (p, 1) == std::vector<std::string> { "ah", "m", "ey", "z", "ih", "ng" });
    }

    SUBCASE ("a word with no vowel starts its note on its first phoneme")
    {
        const auto p = phonemize ({ note (0, 1, 60, "hm") }, dict);
        REQUIRE (p.groups.size() == 2);
        CHECK (groupSymbols (p, 1) == std::vector<std::string> { "h", "m" });
    }
}

TEST_CASE ("DiffSinger phonemes: lyrics the voice can't sing are reported and sung as silence")
{
    auto dict = englishVoice();

    SUBCASE ("an unknown word")
    {
        const auto p = phonemize ({ note (0, 1, 60, "a"), note (1, 2, 60, "xyzzy") }, dict);
        CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "ah", "SP" });
        REQUIRE (p.unrecognised.size() == 1);
        CHECK (p.unrecognised[0] == std::pair<int, std::string> { 1, "xyzzy" });
    }

    SUBCASE ("a lyric typed as phonemes is sung; the phonemes it doesn't have are reported")
    {
        const auto p = phonemize ({ note (0, 1, 60, "k ah"), note (1, 2, 60, "k zz ah") }, dict);
        CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "k", "ah", "k", "ah" });
        REQUIRE (p.unrecognised.size() == 1);
        CHECK (p.unrecognised[0] == std::pair<int, std::string> { 1, "zz" });
    }

    SUBCASE ("a \"+\" with no word before it")
    {
        const auto p = phonemize ({ note (0, 1, 60, "+") }, dict);
        CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "SP" });
        REQUIRE (p.unrecognised.size() == 1);
        CHECK (p.unrecognised[0].second == "+");
    }

    SUBCASE ("a dictionary phoneme the model's list doesn't have")
    {
        dict.tokens.erase ("t");
        const auto p = phonemize ({ note (0, 1, 60, "sweet") }, dict);
        CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "s", "w", "iy" });
        REQUIRE (p.unrecognised.size() == 1);
        CHECK (p.unrecognised[0].second == "t");
    }

    SUBCASE ("a voice without SP can't be used")
    {
        dict.tokens.erase ("SP");
        CHECK_THROWS_AS (phonemize ({ note (0, 1, 60, "a") }, dict), std::invalid_argument);
    }
}

TEST_CASE ("DiffSinger phonemes: a breath is AP under any of its names")
{
    auto dict = englishVoice();
    dict.lyricsLanguage = "en"; // "br" isn't spelled as an English word
    for (const auto* lyric : { "br", "AP", "息" })
    {
        const auto p = phonemize ({ note (0, 0.4, 60, lyric), note (0.4, 1, 60, "a") }, dict);
        CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "AP", "ah" });
        CHECK (p.unrecognised.empty());
    }
}

TEST_CASE ("DiffSinger phonemes: a multi-language voice's phonemes carry the language")
{
    Dictionary d;
    d.language = "en";
    d.words = { { "a", { "ah" } } };
    d.symbols = { { "en/ah", SymbolKind::vowel }, { "ja/a", SymbolKind::vowel } };
    d.tokens = { { "SP", 0 }, { "AP", 1 }, { "en/ah", 2 }, { "ja/a", 3 } };

    const auto p = phonemize ({ note (0, 1, 60, "a"), note (1, 2, 60, "ja/a") }, d);
    CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "en/ah", "ja/a" });
    CHECK (p.unrecognised.empty());
    CHECK (tokenize (symbolsOf (p), d) == std::vector<int64_t> { 0, 2, 3 });
    CHECK_THROWS_AS (tokenize ({ "ah" }, d), std::invalid_argument);
}

TEST_CASE ("DiffSinger phonemes: English words a voice's dictionary lacks are spelled from the CMU dictionary")
{
    // Like CHiAKi: a multi-language voice whose English dictionary lists only phonemes.
    Dictionary d;
    d.language = "en";
    d.lyricsLanguage = "en";
    d.words = { { "sweet", { "s", "w", "iy", "t" } } }; // the voice's own spelling wins
    int64_t id = 0;
    d.tokens = { { "SP", id++ }, { "AP", id++ } };

    for (const auto* v : { "ah", "ey", "ih", "iy", "aw" })
        d.symbols[std::string ("en/") + v] = SymbolKind::vowel, d.tokens[std::string ("en/") + v] = id++;

    for (const auto* c : { "s", "t", "m", "z", "ng", "n" })
        d.symbols[std::string ("en/") + c] = SymbolKind::consonant, d.tokens[std::string ("en/") + c] = id++;

    d.symbols["en/w"] = SymbolKind::glide, d.tokens["en/w"] = id++;

    SUBCASE ("a word per note")
    {
        const auto p = phonemize ({ note (0, 1, 60, "Sing"), note (1, 2, 62, "now!") }, d);
        // "now!" isn't a word (punctuation): Label's lyric splitting drops it before this.
        CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "en/s", "en/ih", "en/ng", "SP" });
        REQUIRE (p.unrecognised.size() == 1);
        CHECK (p.unrecognised[0].first == 1);
    }

    SUBCASE ("a word over its syllables' notes, and the voice's own spelling")
    {
        const auto p = phonemize ({ note (0, 1, 60, "amazing"), note (1, 2, 62, "+"), note (2, 3, 64, "+"),
                                    note (3, 4, 65, "sweet"), note (4, 5, 67, "now") }, d);
        CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "en/ah", "en/m", "en/ey", "en/z", "en/ih", "en/ng",
                                                           "en/s", "en/w", "en/iy", "en/t", "en/n", "en/aw" });
        CHECK (p.unrecognised.empty());
        CHECK (p.groups.size() == 6); // the opening + one per note
        CHECK (groupSymbols (p, 2) == std::vector<std::string> { "en/ey", "en/z" });
    }

    SUBCASE ("only for English lyrics")
    {
        d.lyricsLanguage = "ja";
        const auto p = phonemize ({ note (0, 1, 60, "sing") }, d);
        CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "SP" });
        CHECK (p.unrecognised.size() == 1);
    }
}

TEST_CASE ("DiffSinger duration inputs: tokens, words per note, word lengths in frames, note per phoneme")
{
    const auto dict = englishVoice();
    const auto p = phonemize ({ note (1.0, 1.5, 62, "sweet"), note (1.5, 2.0, 64, "blind") }, dict);
    const auto in = durationInputs (p, dict, frame);

    CHECK (in.tokens == std::vector<int64_t> { 0, 2, 3, 4, 5, 6, 7, 8, 9, 10 });
    CHECK (in.wordDiv == std::vector<int64_t> { 2, 4, 4 });
    CHECK (in.wordDur == std::vector<int64_t> { 50, 50, 50 }); // lead-in 0.5 s, then each note
    CHECK (in.phMidi == std::vector<int64_t> { 62, 62, 62, 62, 62, 62, 64, 64, 64, 64 });
}

TEST_CASE ("DiffSinger timing: vowels land on their notes, the lead-in consonant keeps its length")
{
    // Suggested lengths in frames for SP s | w iy t b | l ay n d
    const auto p = sweetBlind ({ 10, 8, 5, 30, 5, 10, 5, 30, 5, 10 });

    // "s" keeps its 80 ms and ends on the first note.
    CHECK (p.phones[1].start == doctest::Approx (0.92));
    CHECK (p.phones[1].end == doctest::Approx (1.0));
    CHECK (p.phones[0].end == doctest::Approx (0.92));

    // Group 1 (50 frames suggested) is stretched to the note's 0.5 s: ratio 1, so 50/300/50/100 ms.
    CHECK (p.phones[2].start == doctest::Approx (1.0));
    CHECK (p.phones[3].start == doctest::Approx (1.05));
    CHECK (p.phones[4].start == doctest::Approx (1.35));
    CHECK (p.phones[5].start == doctest::Approx (1.40));
    // The glide of "bli" starts exactly on the second note; the last phoneme ends with the phrase.
    CHECK (p.phones[6].start == doctest::Approx (1.5));
    CHECK (p.phones[9].end == 2.0);

    // A group the model made twice too long is squeezed proportionally.
    const auto squeezed = sweetBlind ({ 10, 8, 10, 60, 10, 20, 5, 30, 5, 10 });
    CHECK (squeezed.phones[3].start == doctest::Approx (1.05));
    CHECK (squeezed.phones[5].start == doctest::Approx (1.40));
    CHECK (squeezed.phones[6].start == doctest::Approx (1.5));

    // Every phoneme ends where the next starts.
    for (size_t i = 1; i + 1 < p.phones.size(); ++i)
        CHECK (p.phones[i].end == doctest::Approx (p.phones[i + 1].start));

    auto bad = phonemize ({ note (1.0, 1.5, 62, "sweet") }, englishVoice());
    CHECK_THROWS_AS (fitTimings (bad, { 1, 2 }, frame), std::invalid_argument);
}

TEST_CASE ("DiffSinger timing: a group the model gave no length to is shared equally")
{
    const auto p = sweetBlind ({ 10, 8, 0, 0, 0, 0, 5, 30, 5, 10 });
    CHECK (p.phones[3].start == doctest::Approx (1.125));
    CHECK (p.phones[5].start == doctest::Approx (1.375));
}

TEST_CASE ("DiffSinger timing without a duration model: consonants get a fixed length, vowels the rest")
{
    auto p = phonemize ({ note (1.0, 1.5, 62, "sweet"), note (1.5, 2.0, 64, "blind") }, englishVoice());
    const auto lengths = defaultLengths (p, frame, 0.06);
    REQUIRE (lengths.size() == p.phones.size());
    fitTimings (p, lengths, frame);

    CHECK (p.phones[1].start == doctest::Approx (0.94)); // "s" 60 ms before the note
    CHECK (p.phones[2].end - p.phones[2].start == doctest::Approx (0.06)); // glide "w"
    CHECK (p.phones[3].end - p.phones[3].start == doctest::Approx (0.32)); // the vowel takes the rest
    CHECK (p.phones[6].start == doctest::Approx (1.5));

    // A very short note gives its consonants at most half of it.
    auto shortNote = phonemize ({ note (1.0, 1.1, 62, "sweet") }, englishVoice());
    fitTimings (shortNote, defaultLengths (shortNote, frame, 0.06), frame);
    CHECK (shortNote.phones[2].end - shortNote.phones[2].start == doctest::Approx (0.025));
    CHECK (shortNote.phones[3].end - shortNote.phones[3].start == doctest::Approx (0.05));
}

TEST_CASE ("DiffSinger frame grid: 8 frames of silence either side, a silence in any gap")
{
    const auto p = sweetBlind ({ 10, 8, 5, 30, 5, 10, 5, 30, 5, 10 });
    const auto grid = frameGrid (p, frame);

    CHECK (grid.symbols == std::vector<std::string> { "SP", "s", "w", "iy", "t", "b", "l", "ay", "n", "d", "SP" });
    CHECK (grid.phone == std::vector<int> { -1, 1, 2, 3, 4, 5, 6, 7, 8, 9, -1 });
    CHECK (grid.durations.front() == FrameGrid::headFrames); // 8.5 rounds to the even 8, exactly
    CHECK (aboutFrames (grid.durations.back(), FrameGrid::tailFrames));
    CHECK (aboutFrames (grid.durations[1], 8));
    CHECK (aboutFrames (grid.durations[3], 30));
    CHECK (grid.totalFrames == sum (grid.durations));
    CHECK (aboutFrames (grid.totalFrames, 8 + 108 + 8));

    // Frame 0 (and the audio's first sample) is 8 frames before the first phoneme.
    CHECK (grid.start == doctest::Approx (0.92 - 0.08));
    CHECK (grid.timeOfFrame (16) == doctest::Approx (1.0)); // the first note
    CHECK (std::abs (grid.timeOfFrame (grid.totalFrames) - 2.08) <= frame); // the phrase end + the tail

    // A gap between two phonemes (a phrase that bridges a short break) is filled with silence.
    auto gapped = p;
    gapped.phones[4].end = 1.38; // "t" stops 20 ms before "b"
    const auto g = frameGrid (gapped, frame);
    CHECK (g.symbols[5] == "SP");
    CHECK (g.phone[5] == -1);
    CHECK (aboutFrames (g.durations[5], 2));
    CHECK (aboutFrames (g.totalFrames, (double) grid.totalFrames));

    auto broken = p;
    broken.phones[3].end = broken.phones[3].start - 0.1;
    CHECK_THROWS_AS (frameGrid (broken, frame), std::invalid_argument);
}

TEST_CASE ("DiffSinger words for the encoders: a vowel and what follows it, the tail on its own")
{
    const auto p = sweetBlind ({ 10, 8, 5, 30, 5, 10, 5, 30, 5, 10 });
    const auto grid = frameGrid (p, frame);
    const auto words = wordDivisions (grid, p);

    // SP s w | iy t b l | ay n d | SP
    CHECK (words.div == std::vector<int64_t> { 3, 4, 3, 1 });
    CHECK (sum (words.div) == (int64_t) grid.symbols.size());
    const auto& d = grid.durations;
    CHECK (words.dur == std::vector<int64_t> { d[0] + d[1] + d[2], d[3] + d[4] + d[5] + d[6], d[7] + d[8] + d[9], d[10] });
    CHECK (sum (words.dur) == grid.totalFrames);
}

TEST_CASE ("DiffSinger note inputs: padding and gaps are rests with their neighbours' pitch")
{
    const auto dict = englishVoice();
    const Phrase notes { note (1.0, 1.5, 62, "sweet"), note (1.6, 2.0, 64, "a"), note (2.0, 2.5, 67, "+") };
    auto p = phonemize (notes, dict);
    fitTimings (p, defaultLengths (p, frame), frame);
    const auto grid = frameGrid (p, frame);
    const auto in = noteInputs (notes, p, grid);

    // head, sweet, gap, a, +, tail
    CHECK (in.rest == std::vector<bool> { true, false, true, false, false, true });
    CHECK (in.midi == std::vector<float> { 62, 62, 62, 64, 67, 67 });
    CHECK (in.note == std::vector<int> { 0, 0, 0, 1, 2, 2 });
    CHECK (sum (in.frames) == grid.totalFrames);
    CHECK (aboutFrames (in.frames[0], 8 + 6)); // the padding and the 60 ms "s" before the first note
    CHECK (aboutFrames (in.frames[1], 50));

    // A word the voice couldn't sing is a rest; a held note after it stays one.
    const Phrase unknown { note (1.0, 1.5, 62, "a"), note (1.5, 2.0, 70, "xyzzy"), note (2.0, 2.5, 72, "+") };
    auto q = phonemize (unknown, dict);
    fitTimings (q, defaultLengths (q, frame), frame);
    const auto inUnknown = noteInputs (unknown, q, frameGrid (q, frame));
    CHECK (inUnknown.rest == std::vector<bool> { true, false, true, true, true });
    CHECK (inUnknown.midi == std::vector<float> { 62, 62, 62, 62, 62 });
}

TEST_CASE ("DiffSinger note inputs: lengths are fitted to the grid's total")
{
    CHECK (fitSum ({ 5, 5, 5 }, 17) == std::vector<int64_t> { 5, 5, 7 });
    CHECK (fitSum ({ 5, 5, 2 }, 9) == std::vector<int64_t> { 5, 4, 0 });
    CHECK_THROWS_AS (fitSum ({ 1, 1 }, -1), std::invalid_argument);
}

TEST_CASE ("DiffSinger pitch line without a pitch model: consonants lead into their vowel's note, plus the pitch lane")
{
    const auto p = sweetBlind ({ 10, 8, 5, 30, 5, 10, 5, 30, 5, 10 });
    const auto grid = frameGrid (p, frame);

    Expression none;
    const auto line = pitchLine (p, grid, none);
    REQUIRE ((int64_t) line.size() == grid.totalFrames);
    CHECK (line.front() == 62);                  // head padding: the first note
    CHECK (line[middleFrame (grid, 1)] == 62);   // "s" leads into "iy"
    CHECK (line[middleFrame (grid, 3)] == 62);   // "iy" on the first note
    CHECK (line[middleFrame (grid, 4)] == 64);   // "t" and "b" lead into "ay" on the second
    CHECK (line[middleFrame (grid, 7)] == 64);   // "ay"
    CHECK (line.back() == 64);                   // tail padding: the last note

    Expression bent;
    bent[Param::pitch].points = { { 0.0, 50.0f }, { 3.0, 50.0f } };
    const auto bentLine = pitchLine (p, grid, bent);
    CHECK (bentLine[middleFrame (grid, 3)] == doctest::Approx (62.5));

    const auto hz = toHz ({ 69.0f, 81.0f, 60.0f });
    CHECK (hz[0] == doctest::Approx (440.0));
    CHECK (hz[1] == doctest::Approx (880.0));
    CHECK (hz[2] == doctest::Approx (261.626).epsilon (0.0001));
}

TEST_CASE ("DiffSinger variance: Label's lanes are added to the prediction and clamped")
{
    const auto p = sweetBlind ({ 10, 8, 5, 30, 5, 10, 5, 30, 5, 10 });
    const auto grid = frameGrid (p, frame);
    const auto n = (size_t) grid.totalFrames;

    Expression lanes;
    lanes[Param::volume].points = { { 0.0, -6.0f }, { 3.0, -6.0f } };
    lanes[Param::breath].points = { { 0.0, 0.5f }, { 3.0, 0.5f } };
    lanes[Param::tension].points = { { 0.0, 1.0f }, { 3.0, 1.0f } };

    Variance v;
    v.energy.assign (n, -20.0f);
    v.breathiness.assign (n, -3.0f);
    v.voicing.assign (n, 5.0f);
    v.tension.assign (n, 8.0f);
    applyUserOffsets (v, grid, lanes);

    CHECK (v.energy[10] == doctest::Approx (-26.0f));
    CHECK (v.breathiness[10] == 0.0f);   // -3 + 6, clamped to 0 dB
    CHECK (v.voicing[10] == 0.0f);       // clamped only
    CHECK (v.tension[10] == 10.0f);      // 8 + 5, clamped to 10

    Variance predictedEnergyOnly;
    predictedEnergyOnly.energy.assign (n, -10.0f);
    applyUserOffsets (predictedEnergyOnly, grid, {});
    CHECK (predictedEnergyOnly.breathiness.empty());
    CHECK (predictedEnergyOnly.energy[5] == -10.0f);

    Variance wrongLength;
    wrongLength.energy.assign (n - 1, 0.0f);
    CHECK_THROWS_AS (applyUserOffsets (wrongLength, grid, {}), std::invalid_argument);
}

TEST_CASE ("DiffSinger gender: Label's Gender lane as a share of the voice's key-shift range")
{
    const auto p = sweetBlind ({ 10, 8, 5, 30, 5, 10, 5, 30, 5, 10 });
    const auto grid = frameGrid (p, frame);

    Expression lanes;
    lanes[Param::gender].points = { { 0.9, 1.0f }, { 1.4, 1.0f }, { 1.5, -1.0f }, { 3.0, -1.0f } };

    const auto shift = keyShift (grid, lanes, -5.0f, 5.0f);
    CHECK (shift.front() == 0.0f);                       // before the lane starts
    CHECK (shift[20] == doctest::Approx (-0.6f));        // deeper: 3 semitones down of 5
    CHECK (shift[80] == doctest::Approx (0.6f));         // brighter: 3 up

    const auto narrow = keyShift (grid, lanes, -2.0f, 0.0f);
    CHECK (narrow[20] == -1.0f);                         // clamped to the trained range
    CHECK (narrow[80] == 0.0f);                          // the voice can't shift up at all
}

TEST_CASE ("DiffSinger inputs at the usual settings (44.1 kHz, hop 512) for a phrase from splitPhrases")
{
    const auto frameSeconds = 512.0 / 44100.0;
    const auto phrases = splitPhrases ({ note (2.0, 2.4, 60, "a"), note (2.4, 3.1, 62, "sweet"), note (3.1, 3.5, 64, "+") });
    REQUIRE (phrases.size() == 1);

    const auto dict = englishVoice();
    auto p = phonemize (phrases[0], dict);
    fitTimings (p, defaultLengths (p, frameSeconds), frameSeconds);
    const auto grid = frameGrid (p, frameSeconds);
    const auto words = wordDivisions (grid, p);
    const auto notes = noteInputs (phrases[0], p, grid);

    CHECK (sum (words.dur) == grid.totalFrames);
    CHECK (sum (notes.frames) == grid.totalFrames);
    CHECK (pitchLine (p, grid, {}).size() == (size_t) grid.totalFrames);
    CHECK (tokenize (grid.symbols, dict).size() == grid.symbols.size());

    // The phrase from 2.0 to 3.5 s plus 8 frames either side, within a frame.
    CHECK (grid.start == doctest::Approx (2.0 - 8 * frameSeconds));
    CHECK (std::abs (grid.timeOfFrame (grid.totalFrames) - (3.5 + 8 * frameSeconds)) < frameSeconds);
}

//==============================================================================
// Sound edits (Vocal Pro step 1): words spelled and phonemes moved by hand in the Vocal Editor.

namespace
{
    VocalNote edited (VocalNote n, std::vector<SoundEdit> sounds)
    {
        n.sounds = std::move (sounds);
        return n;
    }
}

TEST_CASE ("DiffSinger phonemes: a word spelled by hand is sung that way, if the voice knows every phoneme")
{
    const auto voice = englishVoice();

    auto p = phonemize ({ edited (note (1.0, 1.5, 62, "blind"), { { "b l ah n d" } }) }, voice);
    CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "b", "l", "ah", "n", "d" });
    CHECK (p.unrecognised.empty());
    CHECK (p.wordNotes == std::vector<int> { 0 });

    // A lyric the dictionary doesn't have, spelled by hand: sung, not reported.
    p = phonemize ({ edited (note (1.0, 1.5, 62, "blynd"), { { "b l ay n d" } }) }, voice);
    CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "b", "l", "ay", "n", "d" });
    CHECK (p.unrecognised.empty());

    // A phoneme the voice doesn't have: the dictionary's spelling instead.
    p = phonemize ({ edited (note (1.0, 1.5, 62, "blind"), { { "b l xx n d" } }) }, voice);
    CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "b", "l", "ay", "n", "d" });

    // Timing edits alone change no phoneme; a "+" note's edit doesn't respell the word.
    p = phonemize ({ edited (note (1.0, 1.5, 62, "amazing"), { { {}, 20.0f } }), edited (note (1.5, 2.0, 64, "+"), { { "k" } }),
                     note (2.0, 2.5, 65, "+") },
                   voice);
    CHECK (symbolsOf (p) == std::vector<std::string> { "SP", "ah", "m", "ey", "z", "ih", "ng" });
    CHECK (p.wordNotes == std::vector<int> { 0 });
}

TEST_CASE ("DiffSinger phonemes: each is shown under the note of the vowel it leads into")
{
    const auto p = phonemize ({ note (1.0, 1.5, 62, "sweet"), note (1.5, 2.0, 64, "blind") }, englishVoice());
    // SP | s w iy | t b l ay n d: "t b" end "sweet" but lead into "blind"'s vowel; "n d" end the phrase.
    CHECK (shownOn (p) == std::vector<int> { -1, 0, 0, 0, 1, 1, 1, 1, 1, 1 });
    CHECK (p.wordNotes == std::vector<int> { 0, 1 });
}

TEST_CASE ("DiffSinger timing edits: a moved phoneme moves its boundary with the one before, within a frame of each")
{
    const auto lengths = std::vector<double> { 10, 8, 5, 30, 5, 10, 5, 30, 5, 10 };
    const auto sing = [&] (std::vector<SoundEdit> sweet, std::vector<SoundEdit> blind)
    {
        const Phrase notes { edited (note (1.0, 1.5, 62, "sweet"), std::move (sweet)), edited (note (1.5, 2.0, 64, "blind"), std::move (blind)) };
        auto p = phonemize (notes, englishVoice());
        fitTimings (p, lengths, frame);
        applyTimingEdits (p, notes, frame);
        return p;
    };

    const auto plain = sing ({}, {});
    REQUIRE (plain.phones[6].start == doctest::Approx (1.5)); // "l" of blind, on its note

    // "l" is the 3rd phoneme under "blind": 30 ms earlier, and "b" ends there.
    auto p = sing ({}, { {}, {}, { {}, 30.0f } });
    CHECK (p.phones[6].start == doctest::Approx (1.47));
    CHECK (p.phones[5].end == doctest::Approx (1.47));
    CHECK (p.phones[7].start == doctest::Approx (plain.phones[7].start)); // the rest stay

    // "s", the 1st under "sweet": 30 ms later.
    p = sing ({ { {}, -30.0f } }, {});
    CHECK (p.phones[1].start == doctest::Approx (0.95));
    CHECK (p.phones[0].end == doctest::Approx (0.95));

    // Too far: each side keeps a frame ("b" can't start before "t" + 10 ms, nor end after itself).
    p = sing ({}, { {}, { {}, 2000.0f } });
    CHECK (p.phones[5].start == doctest::Approx (plain.phones[4].start + frame));
    p = sing ({}, { {}, { {}, -2000.0f } });
    CHECK (p.phones[5].start == doctest::Approx (plain.phones[5].end - frame));

    // Every phoneme still ends where the next starts, and none is empty.
    for (const auto& q : { sing ({ { {}, 50.0f }, { {}, -40.0f }, { {}, 20.0f } }, { { {}, 900.0f }, {}, { {}, -5.0f }, { {}, 7.0f } }) })
        for (size_t i = 0; i + 1 < q.phones.size(); ++i)
        {
            CHECK (q.phones[i].end == doctest::Approx (q.phones[i + 1].start));
            CHECK (q.phones[i].end > q.phones[i].start);
        }

    // The frame grid takes edited timings as it takes the model's.
    CHECK_NOTHROW (frameGrid (sing ({ { {}, 50.0f } }, { {}, {}, { {}, 30.0f } }), frame));
}
