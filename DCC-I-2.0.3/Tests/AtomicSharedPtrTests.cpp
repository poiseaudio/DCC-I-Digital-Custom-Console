#include "AtomicSharedPtr.h"

#include <array>
#include <cstdint>
#include <iostream>
#include <thread>
#include <vector>

namespace
{
struct Snapshot final
{
    Snapshot (std::uint64_t value, std::atomic<int>& count)
        : sequence (value), liveCount (count)
    {
        for (std::size_t i = 0; i < data.size(); ++i)
            data[i] = (sequence * 0x9e3779b97f4a7c15ULL) ^ (i * 193ULL);
        liveCount.fetch_add (1);
    }

    ~Snapshot() { liveCount.fetch_sub (1); }

    bool valid() const
    {
        for (std::size_t i = 0; i < data.size(); ++i)
            if (data[i] != ((sequence * 0x9e3779b97f4a7c15ULL) ^ (i * 193ULL)))
                return false;
        return true;
    }

    const std::uint64_t sequence;
    std::array<std::uint64_t, 8> data {};
    std::atomic<int>& liveCount;
};

bool testOwnership()
{
    std::atomic<int> liveCount { 0 };
    AtomicSharedPtr<const Snapshot> slot;
    if (slot.load (std::memory_order_acquire))
        return false;

    auto first = std::make_shared<const Snapshot> (1, liveCount);
    const std::weak_ptr<const Snapshot> oldSnapshot (first);
    slot.store (first, std::memory_order_release);
    const auto& constSlot = slot;
    auto retained = constSlot.load (std::memory_order_acquire);
    first.reset();
    slot.store (std::make_shared<const Snapshot> (2, liveCount), std::memory_order_release);
    if (oldSnapshot.expired() || ! retained || retained->sequence != 1 || ! retained->valid())
        return false;

    retained.reset();
    if (! oldSnapshot.expired() || liveCount.load() != 1)
        return false;
    slot.store ({}, std::memory_order_release);
    return ! slot.load() && liveCount.load() == 0;
}

bool testConcurrentPublication()
{
    std::atomic<int> liveCount { 0 };
    AtomicSharedPtr<const Snapshot> slot;
    slot.store (std::make_shared<const Snapshot> (0, liveCount), std::memory_order_release);
    std::atomic<bool> start { false }, finished { false }, invalid { false };
    std::array<std::atomic<std::uint64_t>, 4> reads {};
    std::vector<std::thread> readers, writers;

    for (std::size_t i = 0; i < reads.size(); ++i)
        readers.emplace_back ([&, i]
        {
            while (! start.load (std::memory_order_acquire))
                std::this_thread::yield();
            do
            {
                const auto snapshot = slot.load (std::memory_order_acquire);
                if (! snapshot || ! snapshot->valid())
                    invalid.store (true);
                reads[i].fetch_add (1, std::memory_order_relaxed);
            }
            while (! finished.load (std::memory_order_acquire));
        });

    for (std::uint64_t writer = 0; writer < 2; ++writer)
        writers.emplace_back ([&, writer]
        {
            while (! start.load (std::memory_order_acquire))
                std::this_thread::yield();
            for (std::uint64_t i = 1; i <= 10000; ++i)
                slot.store (std::make_shared<const Snapshot> (writer * 10000 + i, liveCount),
                            std::memory_order_release);
        });

    start.store (true, std::memory_order_release);
    for (auto& thread : writers)
        thread.join();
    finished.store (true, std::memory_order_release);
    for (auto& thread : readers)
        thread.join();

    const auto last = slot.load (std::memory_order_acquire);
    const bool validLast = last && last->valid()
                           && (last->sequence == 10000 || last->sequence == 20000);
    slot.store ({}, std::memory_order_release);
    for (const auto& count : reads)
        if (count.load() == 0)
            return false;
    // Only this test's retained snapshot may still own an object.
    return ! invalid.load() && validLast && liveCount.load() == 1;
}
}

int main()
{
    if (! testOwnership() || ! testConcurrentPublication())
    {
        std::cerr << "Atomic shared snapshot ownership/publication failed\n";
        return 1;
    }
#if defined (__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
    std::cout << "Atomic snapshot ownership and concurrent publication pass (C++20 specialization)\n";
#else
    std::cout << "Atomic snapshot ownership and concurrent publication pass (C++11 fallback)\n";
#endif
}
