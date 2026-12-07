#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// Immutable checkpoints. Navigation is committed only after restoration
// succeeds, so a missing third-party plugin never consumes an undo step.
template <typename State>
class UndoHistory final
{
public:
    explicit UndoHistory (std::size_t maximumActions = 64,
                          std::size_t maximumBytes = 64 * 1024 * 1024)
        : actionLimit (maximumActions), byteLimit (maximumBytes) {}

    void reset (State state, std::size_t bytes)
    {
        checkpoints.clear();
        checkpoints.push_back ({ std::move (state), {}, bytes });
        cursor = 0;
        retainedBytes = bytes;
    }

    void record (State state, std::string name, std::size_t bytes)
    {
        while (checkpoints.size() > cursor + 1)
        {
            retainedBytes -= checkpoints.back().bytes;
            checkpoints.pop_back();
        }
        checkpoints.push_back ({ std::move (state), std::move (name), bytes });
        retainedBytes += bytes;
        cursor = checkpoints.size() - 1;

        // Always retain the current baseline, even if that single plugin
        // snapshot exceeds the budget. In that case no undo is available.
        while (checkpoints.size() > 1
               && (checkpoints.size() > actionLimit + 1 || retainedBytes > byteLimit))
        {
            retainedBytes -= checkpoints.front().bytes;
            checkpoints.erase (checkpoints.begin());
            --cursor;
        }
    }

    bool canUndo() const noexcept { return cursor > 0; }
    bool canRedo() const noexcept { return cursor + 1 < checkpoints.size(); }
    const State& current() const { return checkpoints[cursor].state; }
    const State& undoTarget() const { return checkpoints[cursor - 1].state; }
    const State& redoTarget() const { return checkpoints[cursor + 1].state; }
    std::string undoName() const { return canUndo() ? checkpoints[cursor].name : std::string {}; }
    std::string redoName() const { return canRedo() ? checkpoints[cursor + 1].name : std::string {}; }
    void completeUndo() noexcept { if (canUndo()) --cursor; }
    void completeRedo() noexcept { if (canRedo()) ++cursor; }
    std::size_t getRetainedBytes() const noexcept { return retainedBytes; }

    template <typename Visitor>
    void visitStates (Visitor visitor) const
    {
        for (const auto& checkpoint : checkpoints)
            visitor (checkpoint.state);
    }

    // Release distant actions when their inactive plugin instances exceed the
    // host's cache budget. The current checkpoint is never discarded.
    bool discardDistantAction()
    {
        if (canUndo())
        {
            retainedBytes -= checkpoints.front().bytes;
            checkpoints.erase (checkpoints.begin());
            --cursor;
            return true;
        }
        if (canRedo())
        {
            retainedBytes -= checkpoints.back().bytes;
            checkpoints.pop_back();
            return true;
        }
        return false;
    }

private:
    struct Checkpoint
    {
        State state;
        std::string name;
        std::size_t bytes;
    };
    std::vector<Checkpoint> checkpoints;
    std::size_t cursor = 0, retainedBytes = 0;
    const std::size_t actionLimit, byteLimit;
};
