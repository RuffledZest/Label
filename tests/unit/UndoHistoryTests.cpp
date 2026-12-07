// Label Vocal's own undo list (engine/plugin/UndoHistory.h, M7 step 4).
#include "TestHelpers.h"
#include "plugin/UndoHistory.h"

using label::plugin::UndoHistory;

TEST_CASE ("UndoHistory: undo and redo walk the snapshots, a new edit drops the redos")
{
    UndoHistory<int> history;
    CHECK_FALSE (history.canUndo());
    CHECK_FALSE (history.undo (0).has_value());

    // The part goes 0 -> 1 -> 2.
    history.record ("One", 0);
    history.record ("Two", 1);
    CHECK (history.undoName() == "Two");

    auto back = history.undo (2);
    REQUIRE (back.has_value());
    CHECK (*back == 1);
    CHECK (history.redoName() == "Two");
    CHECK (history.undoName() == "One");

    auto forward = history.redo (1);
    REQUIRE (forward.has_value());
    CHECK (*forward == 2);
    CHECK_FALSE (history.canRedo());

    CHECK (*history.undo (2) == 1);
    CHECK (*history.undo (1) == 0);
    CHECK_FALSE (history.canUndo());
    CHECK (history.canRedo());

    history.record ("Three", 0);  // a new edit after undoing: the old future is gone
    CHECK_FALSE (history.canRedo());
    CHECK (history.undoName() == "Three");
}

TEST_CASE ("UndoHistory: keeps the newest steps only")
{
    UndoHistory<int> history;
    for (int i = 0; i < (int) UndoHistory<int>::maxSteps + 10; ++i)
        history.record ("Step", i);

    int undone = 0, last = -1;
    for (auto at = 999; history.canUndo(); ++undone)
        at = last = *history.undo (at);

    CHECK (undone == (int) UndoHistory<int>::maxSteps);
    CHECK (last == 10);  // the oldest 10 were dropped
}
