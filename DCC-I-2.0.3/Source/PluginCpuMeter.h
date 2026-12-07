#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

// Poise Audio. Uses Plugin Load Analyzer's processing-time / block-time
// measurement, 24-block warm-up, reference ratio and fixed five load bands.
// All writes below are audio-thread owned; the UI reads atomics only.
namespace DCCICpu
{
inline constexpr double normalReferencePercent = 2.0;
inline constexpr double barMaximumPercent = 15.0;
inline int band (double percent) noexcept
{
    return percent < 1 ? 0 : percent < 3 ? 1 : percent < 7 ? 2 : percent < 15 ? 3 : 4;
}
inline const char* label (double percent) noexcept
{
    constexpr const char* names[] { "Featherweight", "Light load", "Moderate", "Heavy", "Extreme" };
    return names[band (percent)];
}
inline double percentage (double milliseconds, int samples, double rate) noexcept
{
    return samples > 0 && rate > 0 && std::isfinite (milliseconds) && milliseconds >= 0
        ? milliseconds * rate / (10.0 * static_cast<double> (samples)) : 0;
}
struct Snapshot
{
    double current = 0, average = 0, peak = 0;
    bool active = false;
    double equivalents() const noexcept { return average / normalReferencePercent; }
};
class Meter final
{
public:
    void reset() noexcept
    {
        warmup = 24; stride = 0; selected = 0; random = 0x6d2b79f5u; smooth = high = 0; initialised = false;
        current.store (0); average.store (0); peak.store (0); updated.store (-1);
    }
    bool shouldMeasure() noexcept
    {
        if (warmup > 0) { --warmup; return false; }
        // Pick one position in each group of eight. A fixed phase can miss
        // every expensive callback in FFT/batched processors indefinitely.
        if (stride == 0)
        {
            random ^= random << 13; random ^= random >> 17; random ^= random << 5;
            selected = static_cast<int> (random & 7u);
        }
        const bool chosen = stride == selected;
        stride = (stride + 1) & 7;
        return chosen;
    }
    void record (double elapsedMs, int samples, double rate, double nowMs) noexcept
    {
        if (samples <= 0 || rate <= 0) return;
        const double value = percentage (elapsedMs, samples, rate);
        const double alpha = -std::expm1 (-static_cast<double> (samples) * 8.0 / rate / 0.5);
        smooth = initialised ? smooth + alpha * (value - smooth) : value;
        initialised = true;
        high = std::max (high, value);
        current.store (value, std::memory_order_relaxed);
        average.store (smooth, std::memory_order_relaxed);
        peak.store (high, std::memory_order_relaxed);
        updated.store (nowMs, std::memory_order_release);
    }
    Snapshot read (double nowMs) const noexcept
    {
        const double time = updated.load (std::memory_order_acquire);
        return { current.load (std::memory_order_relaxed), average.load (std::memory_order_relaxed),
                 peak.load (std::memory_order_relaxed), time >= 0 && nowMs >= time && nowMs - time < 1000 };
    }
private:
    int warmup = 24, stride = 0, selected = 0;
    std::uint32_t random = 0x6d2b79f5u;
    double smooth = 0, high = 0;
    bool initialised = false;
    std::atomic<double> current { 0 }, average { 0 }, peak { 0 }, updated { -1 };
};
}
