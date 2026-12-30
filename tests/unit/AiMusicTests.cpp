// The music maths behind the AI's tools (engine/ai/Music; docs/plan-ai.md, the music harness):
// Label works out keys, chords and scale steps, so the answer is exact whatever model asks.
#include "TestHelpers.h"

#include "ai/Music.h"

using namespace label::ai::music;

namespace
{
    std::vector<Note> notes (std::initializer_list<std::pair<int, double>> pitchAndLength)
    {
        std::vector<Note> out;
        double t = 0;
        for (const auto& [p, len] : pitchAndLength)
        {
            out.push_back ({ p, t, len, 100 });
            t += len;
        }
        return out;
    }

    /** Pitches sounding together from `start` for `length` beats. */
    std::vector<Note> chord (std::initializer_list<int> pitches, double start = 0, double length = 4)
    {
        std::vector<Note> out;
        for (auto p : pitches)
            out.push_back ({ p, start, length, 100 });
        return out;
    }
}

TEST_CASE ("AI music: note names, middle C is C4")
{
    CHECK (noteName (60) == "C4");
    CHECK (noteName (69) == "A4");
    CHECK (noteName (61) == "C#4");
    CHECK (noteName (63) == "D#4"); // as the piano roll says it, not Eb4
    CHECK (noteName (70) == "A#4");
    CHECK (noteName (59) == "B3");
    CHECK (noteName (21) == "A0");
}

TEST_CASE ("AI music: keys are read from the notes, and from how musicians write them")
{
    // A C major scale up and down, landing on C.
    const auto major = detectKey (notes ({ { 60, 2 }, { 62, 1 }, { 64, 1 }, { 65, 1 }, { 67, 2 }, { 69, 1 }, { 71, 1 }, { 72, 2 }, { 67, 1 }, { 64, 1 }, { 60, 4 } }));
    CHECK (major.name() == "C major");
    CHECK (major.confidence > 0.2);

    // An A minor line leaning on A, C and E, with its G.
    const auto minor = detectKey (notes ({ { 69, 2 }, { 72, 1 }, { 76, 2 }, { 74, 1 }, { 72, 1 }, { 71, 1 }, { 69, 3 }, { 67, 1 }, { 69, 4 }, { 64, 2 }, { 69, 4 } }));
    CHECK (minor.name() == "A minor");

    CHECK (detectKey ({}).confidence == 0.0);

    Key k;
    REQUIRE (parseKey ("a minor", k));   CHECK (k.name() == "A minor");
    REQUIRE (parseKey ("Am", k));        CHECK (k.name() == "A minor");
    REQUIRE (parseKey ("F# minor", k));  CHECK (k.name() == "F# minor");
    REQUIRE (parseKey ("Bb major", k));  CHECK (k.name() == "Bb major");
    REQUIRE (parseKey ("Eb", k));        CHECK (k.name() == "Eb major");
    REQUIRE (parseKey ("c", k));         CHECK (k.name() == "C minor");   // lower case: minor
    // A song key's other scales (daw/SongKey), as songKeyName names them.
    REQUIRE (parseKey ("D harmonic minor", k));   CHECK (k.name() == "D harmonic minor");
    CHECK (k.contains (61));                       // C#: the raised seventh
    REQUIRE (parseKey ("A minor pentatonic", k)); CHECK (k.name() == "A minor pentatonic");
    CHECK (k.scale().size() == 5);
    CHECK_FALSE (k.contains (71));                 // B isn't in it
    REQUIRE (parseKey ("G major pentatonic", k)); CHECK_FALSE (k.minor);
    for (const auto* scale : { "Major", "Minor", "Harmonic minor", "Major pentatonic", "Minor pentatonic" })
    {
        REQUIRE (parseKey (songKeyName (3, scale), k));
        CHECK (k.name() == songKeyName (3, scale));
    }
    REQUIRE (parseKey ("Am", k));        CHECK (k.kind.isEmpty());  // a plain key again
    CHECK_FALSE (parseKey ("H major", k));
    CHECK_FALSE (parseKey ("C lydian-ish", k));
}

TEST_CASE ("AI music: snapping to the scale and moving by scale steps stay in the key")
{
    Key c;
    REQUIRE (parseKey ("C major", c));
    CHECK (snapToScale (61, c) == 60);   // C# -> C (a tie goes down)
    CHECK (snapToScale (66, c) == 65);   // F# -> F
    CHECK (snapToScale (64, c) == 64);   // already in

    CHECK (moveByScaleSteps (60, 2, c) == 64);    // up a third: C -> E
    CHECK (moveByScaleSteps (64, -2, c) == 60);
    CHECK (moveByScaleSteps (59, 1, c) == 60);    // B -> C
    CHECK (moveByScaleSteps (60, 7, c) == 72);    // an octave is 7 steps
    CHECK (moveByScaleSteps (61, 0, c) == 60);    // out of the scale: snapped

    Key am;
    REQUIRE (parseKey ("A minor", am));
    CHECK (moveByScaleSteps (72, 2, am) == 76);   // C -> E in A minor
    CHECK (moveByScaleSteps (69, 1, am) == 71);   // A -> B
    CHECK (am.contains (67));                     // G (natural minor)
    CHECK_FALSE (am.contains (68));
}

TEST_CASE ("AI music: quantizing moves a start toward the grid by its strength")
{
    CHECK (quantize (1.1, 0.25, 1.0) == doctest::Approx (1.0));
    CHECK (quantize (1.1, 0.25, 0.5) == doctest::Approx (1.05));
    CHECK (quantize (1.2, 0.25, 1.0) == doctest::Approx (1.25));
    CHECK (quantize (1.2, 0.25, 0.0) == doctest::Approx (1.2));
    CHECK (quantize (1.2, 0.0, 1.0) == doctest::Approx (1.2));    // no grid: unchanged
}

TEST_CASE ("AI music: swing moves every second grid line late, as the piano roll's Quantize")
{
    // The same values as tests/ui/noteEdits.test.ts ("swing moves every second grid line later").
    CHECK (quantize (0.26, 0.25, 1.0, 0.0) == doctest::Approx (0.25));
    CHECK (quantize (0.26, 0.25, 1.0, 1.0) == doctest::Approx (0.25 + 0.25 / 3));
    CHECK (quantize (0.26, 0.25, 1.0, 0.5) == doctest::Approx (0.25 + 0.25 / 6));
    CHECK (quantize (0.49, 0.25, 1.0, 1.0) == doctest::Approx (0.5));       // even lines stay
    CHECK (quantize (7.0, 1.0, 1.0, 1.0, 7.0) == doctest::Approx (7.0));             // 7/8: bar 2's first note stays
    CHECK (quantize (8.0, 1.0, 1.0, 1.0, 7.0) == doctest::Approx (8.0 + 1.0 / 3));   // ...and its second swings
    CHECK (quantize (0.3, 0.25, 0.5, 1.0) == doctest::Approx (0.3 + (0.25 + 0.25 / 3 - 0.3) / 2)); // half strength
}

TEST_CASE ("AI music: chords are named from what sounds in a span")
{
    CHECK (chordIn (chord ({ 57, 60, 64 }), 0, 4) == "Am");
    CHECK (chordIn (chord ({ 48, 52, 55 }), 0, 4) == "C");
    CHECK (chordIn (chord ({ 55, 59, 62, 65 }), 0, 4) == "G7");
    CHECK (chordIn (chord ({ 53, 57, 60, 64 }), 0, 4) == "Fmaj7");
    CHECK (chordIn (chord ({ 59, 62, 65 }), 0, 4) == "Bdim");
    CHECK (chordIn ({}, 0, 4).isEmpty());

    // Only what sounds in the span: two bars, two chords.
    auto both = chord ({ 57, 60, 64 }, 0, 4);
    for (const auto& n : chord ({ 53, 57, 60 }, 4, 4))
        both.push_back (n);
    CHECK (chordIn (both, 0, 4) == "Am");
    CHECK (chordIn (both, 4, 8) == "F");
    CHECK (chordIn (both, 8, 12).isEmpty());
}
