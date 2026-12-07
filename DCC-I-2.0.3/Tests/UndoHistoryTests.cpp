#include "../Source/UndoHistory.h"
#include <cstdlib>
#include <iostream>

static void check (bool value, const char* reason)
{
    if (! value) { std::cerr << reason << '\n'; std::exit (1); }
}

int main()
{
    UndoHistory<int> history (3, 100);
    history.reset (0, 10);
    check (! history.canUndo() && ! history.canRedo(), "New history is empty");
    history.record (1, "Add", 10);
    history.record (2, "Bypass", 10);
    check (history.undoTarget() == 1 && history.undoName() == "Bypass", "Undo targets previous state");
    // A failed asynchronous restore does not call completeUndo.
    check (history.current() == 2 && history.undoTarget() == 1, "Failure preserves cursor");
    history.completeUndo();
    check (history.current() == 1 && history.redoName() == "Bypass", "Undo exposes redo");
    history.record (3, "New branch", 10);
    check (! history.canRedo(), "New edit discards forward history");
    history.record (4, "Fourth", 10);
    history.record (5, "Fifth", 10);
    int steps = 0;
    while (history.canUndo()) { history.completeUndo(); ++steps; }
    check (steps == 3 && history.current() == 1, "Action limit retains newest undo steps");
    while (history.canRedo()) history.completeRedo();
    check (history.current() == 5, "Redo reaches newest state after eviction");
    history.reset (20, 60);
    history.record (21, "Too large", 60);
    check (! history.canUndo() && history.current() == 21, "Byte budget drops old checkpoints");
    history.record (22, "Small", 20);
    check (history.canUndo() && history.getRetainedBytes() == 80, "Budget permits a smaller next step");
    history.reset (30, 200);
    check (! history.canUndo() && ! history.canRedo(), "Project reset clears both directions");
    UndoHistory<int> another;
    another.reset (100, 10);
    another.record (101, "Other channel", 10);
    check (history.current() == 30 && another.undoTarget() == 100, "Histories are independent");
    UndoHistory<int> trimming;
    trimming.reset (1, 10);
    trimming.record (2, "Two", 10); trimming.record (3, "Three", 10);
    check (trimming.discardDistantAction() && trimming.current() == 3 && trimming.undoTarget() == 2,
           "Cache trimming keeps the nearest undo and current checkpoint");
    trimming.completeUndo();
    check (trimming.discardDistantAction() && trimming.current() == 2 && ! trimming.canRedo(),
           "Cache trimming keeps current checkpoint when only future actions remain");
    check (! trimming.discardDistantAction(), "Cache trimming never drops the last checkpoint");
    int visited = 0;
    trimming.visitStates ([&] (int state) { visited += state; });
    check (visited == 2 && trimming.getRetainedBytes() == 10, "Trimmed states and byte accounting agree");
    std::cout << "History branching, failed restore, retention and isolation checks passed.\n";
}
