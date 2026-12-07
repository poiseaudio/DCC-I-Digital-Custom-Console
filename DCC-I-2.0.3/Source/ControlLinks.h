#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <string>

// Four one-way links. The native notification path performs bounded atomic
// work only; the existing UI maintenance timer applies follow controls.
struct ControlLinks final
{
    struct Assignment
    {
        std::string lead, follow;
        bool opposite = false, enabled = false;
        bool operator== (const Assignment&) const = default;
    };
    struct Slot
    {
        Assignment assignment; // UI thread only
        std::atomic<int> lead { -1 }, follow { -1 };
        std::atomic<bool> enabled { false }, opposite { false };
        std::atomic<float> previous { 0 }, pending { 0 }, pendingAutomated { 0 };
    };
    std::array<Slot, 4> slots;

    bool observe (int index, float value, bool apply, bool automated = false) noexcept
    {
        if (! std::isfinite (value)) return false;
        bool changed = false;
        for (auto& slot : slots)
            if (slot.lead.load (std::memory_order_relaxed) == index)
            {
                const auto old = slot.previous.exchange (value, std::memory_order_relaxed);
                if (! apply || ! slot.enabled.load (std::memory_order_relaxed)) continue;
                const float delta = value - old;
                if (delta == 0) continue;
                auto& destination = automated ? slot.pendingAutomated : slot.pending;
                auto total = destination.load (std::memory_order_relaxed);
                while (! destination.compare_exchange_weak (total, total + delta, std::memory_order_relaxed)) {}
                changed = true;
            }
        return changed;
    }

    static bool hasCycle (const std::array<Assignment, 4>& links)
    {
        // Assignment is infrequent and UI-owned. Reject cycles even when a
        // slot is disabled, so activating a saved slot cannot create feedback.
        const auto visit = [&] (auto&& self, const std::string& key, const std::string& start, int depth) -> bool
        {
            if (depth > 4) return true;
            for (const auto& link : links)
                if (! link.lead.empty() && ! link.follow.empty() && link.lead == key)
                    if (link.follow == start || self (self, link.follow, start, depth + 1)) return true;
            return false;
        };
        for (const auto& link : links)
            if (! link.lead.empty() && ! link.follow.empty()
                && visit (visit, link.lead, link.lead, 0)) return true;
        return false;
    }
};
