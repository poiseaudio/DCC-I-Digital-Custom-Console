#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ConsoleMath
{
inline constexpr float floorDb = -60.0f;
inline constexpr float ceilingDb = 12.0f;
inline constexpr std::array<std::uint32_t, 12> groupColours {
    0xfff44336, 0xffc52b97, 0xff9224ac, 0xff622caa,
    0xff2767d9, 0xff49b8bf, 0xff47a631, 0xff91cb3b,
    0xfff0ed43, 0xfff6cd42, 0xfff5a33c, 0xffed793b
};
inline constexpr std::array<const char*, 12> groupNames {
    "Red", "Red-violet", "Violet", "Blue-violet", "Blue", "Blue-green",
    "Green", "Yellow-green", "Yellow", "Yellow-orange", "Orange", "Red-orange"
};
inline float gain (float db) noexcept
{
    if (db == 0.0f) return 1.0f;
    return db <= floorDb ? 0.0f : std::pow (10.0f, std::clamp (db, floorDb, ceilingDb) / 20.0f);
}
inline float decibels (float amplitude) noexcept
{
    return amplitude > 0.0f && std::isfinite (amplitude)
        ? std::max (floorDb, 20.0f * std::log10 (amplitude)) : floorDb;
}
// A single scale serves faders and all three meter sizes. 0 dB occupies 80%
// of the +12 dB scale; the input scale ends at 0 dB and rescales accordingly.
inline constexpr std::array<float, 8> scaleDb { -60, -36, -24, -12, -6, 0, 6, 12 };
inline constexpr std::array<float, 8> scalePosition { 0, .25f, .42f, .59f, .69f, .8f, .9f, 1 };
inline float rawPosition (float db) noexcept
{
    db = std::clamp (db, floorDb, ceilingDb);
    for (std::size_t i = 1; i < scaleDb.size(); ++i)
        if (db <= scaleDb[i])
            return scalePosition[i - 1] + (scalePosition[i] - scalePosition[i - 1])
                * (db - scaleDb[i - 1]) / (scaleDb[i] - scaleDb[i - 1]);
    return 1.0f;
}
inline float position (float db, float maxDb = ceilingDb) noexcept
{
    return std::clamp (rawPosition (std::min (db, maxDb)) / rawPosition (maxDb), 0.0f, 1.0f);
}
inline float dbAtPosition (float p, float maxDb = ceilingDb) noexcept
{
    p = std::clamp (p, 0.0f, 1.0f) * rawPosition (maxDb);
    for (std::size_t i = 1; i < scalePosition.size(); ++i)
        if (p <= scalePosition[i])
            return scaleDb[i - 1] + (scaleDb[i] - scaleDb[i - 1])
                * (p - scalePosition[i - 1]) / (scalePosition[i] - scalePosition[i - 1]);
    return maxDb;
}
enum LinkControl : unsigned { output = 1, pan = 2, solo = 4, mute = 8, plugins = 16, nativeOutput = 32 };
inline constexpr unsigned allControls = output | pan | solo | mute | plugins;
inline std::array<float, 2> stereoBalance (float p) noexcept
{
    p = std::clamp (p, -1.0f, 1.0f);
    return { std::min (1.0f, 1.0f - p), std::min (1.0f, 1.0f + p) };
}
}
