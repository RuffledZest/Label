// vocal::TempoMap: the host's tempo as the Label Vocal plugin hears it (M7 step 3), and a score
// placed in seconds with it.
#include "TestHelpers.h"
#include "vocal/core/TempoMap.h"
#include "vocal/core/VocalScore.h"

using namespace label;
using vocal::TempoMap;

TEST_CASE ("TempoMap: beats to seconds and back across tempo changes")
{
    // 120 bpm for 4 beats (2 s), then 60 bpm (a beat a second).
    const auto map = TempoMap::fromChanges ({ { 0.0, 120.0 }, { 4.0, 60.0 } });
    REQUIRE (map.getChanges().size() == 2);
    CHECK_FALSE (map.isConstant());

    CHECK (map.secondsAt (0.0) == doctest::Approx (0.0));
    CHECK (map.secondsAt (2.0) == doctest::Approx (1.0));
    CHECK (map.secondsAt (4.0) == doctest::Approx (2.0));
    CHECK (map.secondsAt (5.5) == doctest::Approx (3.5));
    CHECK (map.secondsAt (-1.0) == doctest::Approx (-0.5));   // before the start: the first tempo

    for (const auto beat : { 0.0, 1.25, 3.999, 4.0, 4.001, 9.75 })
        CHECK (map.beatAt (map.secondsAt (beat)) == doctest::Approx (beat));

    CHECK (map.bpmAt (3.99) == 120.0);
    CHECK (map.bpmAt (4.0) == 60.0);
    CHECK (map.agrees (10.0, 60.0005));     // hosts round their tempo a little differently per block
    CHECK_FALSE (map.agrees (10.0, 61.0));
}

TEST_CASE ("TempoMap: what the host plays from a beat on replaces what was known from there")
{
    TempoMap map (120.0);
    CHECK (map.isConstant());
    CHECK_FALSE (map.setFrom (3.0, 120.0));     // nothing new

    CHECK (map.setFrom (4.0, 60.0));
    CHECK (map.setFrom (8.0, 90.0));
    CHECK (map.getChanges() == std::vector<TempoMap::Change> { { 0.0, 120.0 }, { 4.0, 60.0 }, { 8.0, 90.0 } });

    // The user moved the host's change from beat 4 to beat 6: played from 4, the old changes go
    // (they may be stale too) and are heard again later.
    CHECK (map.setFrom (4.0, 120.0));
    CHECK (map.isConstant());
    CHECK (map.setFrom (6.0, 60.0));
    CHECK (map.getChanges() == std::vector<TempoMap::Change> { { 0.0, 120.0 }, { 6.0, 60.0 } });

    // From the start: one tempo for the whole song.
    CHECK (map.setFrom (0.0, 100.0));
    CHECK (map.getChanges() == std::vector<TempoMap::Change> { { 0.0, 100.0 } });

    // Not a tempo: ignored.
    CHECK_FALSE (map.setFrom (2.0, 0.0));
    CHECK_FALSE (map.setFrom (2.0, std::numeric_limits<double>::quiet_NaN()));
    CHECK_FALSE (map.setFrom (std::numeric_limits<double>::infinity(), 90.0));
}

TEST_CASE ("TempoMap: read leniently (saved state)")
{
    // Unsorted, a bad tempo, a change that keeps the tempo, nothing at 0.
    const auto map = TempoMap::fromChanges ({ { 8.0, 90.0 }, { 2.0, 0.0 }, { 4.0, 90.0 }, { 1.0, 120.0 } });
    CHECK (map.getChanges() == std::vector<TempoMap::Change> { { 0.0, 120.0 }, { 4.0, 90.0 } });

    CHECK (TempoMap::fromChanges ({}) == TempoMap (120.0));
    CHECK (TempoMap (-5.0) == TempoMap (120.0));
}

TEST_CASE ("TempoMap: a tempo change heard between two blocks goes on the likeliest beat")
{
    // Blocks at 3.97 and 4.003: the change was on beat 4.
    CHECK (TempoMap::likelyChangeBeat (3.97, 4.003) == 4.0);
    // Between 5.3 and 5.52: on the half beat.
    CHECK (TempoMap::likelyChangeBeat (5.3, 5.52) == 5.5);
    // No beat division there finer than a 64th: where it was heard.
    CHECK (TempoMap::likelyChangeBeat (5.3001, 5.3002) == 5.3002);
    // Not after the block before (a jump): where it was heard.
    CHECK (TempoMap::likelyChangeBeat (8.0, 2.0) == 2.0);
}

TEST_CASE ("a score placed with a tempo map: notes and curves land on their beats")
{
    vocal::Score score;
    score.notes.push_back ({ 3.0, 2.0, 69, 100, "a", {} });     // across the change at beat 4
    score.curves[(size_t) vocal::Param::volume] = { { 2.0, 0.0f }, { 6.0, -8.0f } };

    const auto map = TempoMap::fromChanges ({ { 0.0, 120.0 }, { 4.0, 60.0 } });
    const auto notes = vocal::notesInSeconds (score, map);
    REQUIRE (notes.size() == 1);
    CHECK (notes[0].start == doctest::Approx (1.5));
    CHECK (notes[0].end == doctest::Approx (3.0));

    // A straight line in beats bends where the tempo changes, so it gets a point there: at beat 4
    // (2 s), half way from -0 to -8 dB.
    const auto expression = vocal::expressionInSeconds (score, map);
    const auto& points = expression.curves[(size_t) vocal::Param::volume].points;
    REQUIRE (points.size() == 3);
    CHECK (points[0].first == doctest::Approx (1.0));
    CHECK (points[1].first == doctest::Approx (2.0));
    CHECK (points[1].second == doctest::Approx (-4.0f));
    CHECK (points[2].first == doctest::Approx (4.0));

    // One tempo: the same as before (step 2's fixed-tempo placing).
    CHECK (vocal::notesInSeconds (score, 90.0)[0].start == doctest::Approx (2.0));
    CHECK (vocal::notesInSeconds (score, 0.0).empty());
}
