#pragma once
// Copyright (C) 2021 and later Cockos Incorporated.
// C++ adaptation Copyright (C) 2026 Poise Audio.
// SPDX-License-Identifier: LGPL-3.0-or-later
// Adapted from REAPER 7.86 Effects/analysis/loudness_meter. Original source
// and licence are included in vendor/Cockos. Filters, 100 ms windows,
// histogram gates/percentiles and sinc interpolation follow that source.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>

namespace DCCILoudness
{
inline constexpr int maximumChannels = 16;
inline constexpr double silence = -100.0;
struct Snapshot
{
    double momentary = silence, shortTerm = silence, integrated = silence;
    double range = 0, rms = silence, samplePeak = -150, truePeak = -150, seconds = 0;
    bool rangeReady = false, active = false;
};

class Engine final
{
public:
    void prepare (double sampleRate, int channelCount) noexcept
    {
        rate = std::isfinite (sampleRate) && sampleRate >= 8000 ? sampleRate : 44100;
        channels = std::clamp (channelCount, 1, maximumChannels);
        windowLength = std::max (1, static_cast<int> (rate * 0.1));
        const double k1 = std::tan (pi * 1681.974450955533 / rate);
        const double q1 = 0.7071752369554196, vh = std::pow (10.0, 3.999843853973347 / 20.0);
        const double vb = std::pow (vh, 0.4996667741545416), a0 = 1 + k1 / q1 + k1 * k1;
        shelf = { (vh + vb * k1 / q1 + k1 * k1) / a0, 2 * (k1 * k1 - vh) / a0,
                  (vh - vb * k1 / q1 + k1 * k1) / a0, 2 * (k1 * k1 - 1) / a0,
                  (1 - k1 / q1 + k1 * k1) / a0 };
        const double k2 = std::tan (pi * 38.13547087602444 / rate), q2 = 0.5003270373238773;
        highpass = { 1, -2, 1, 2 * (k2 * k2 - 1) / (1 + k2 / q2 + k2 * k2),
                    (1 - k2 / q2 + k2 * k2) / (1 + k2 / q2 + k2 * k2) };
        phases = rate < 96000 ? 3 : 1;
        for (int p = 0; p < phases; ++p)
            for (int t = 0; t < 32; ++t)
            {
                const double pos = static_cast<double> (t) + (phases == 3 ? (p + 1) * .25 : .5);
                const double x = pi * (pos - 16);
                sinc[static_cast<std::size_t> (p)][static_cast<std::size_t> (t)]
                    = (0.53836 - std::cos (2 * pi * pos / 32) * 0.46164) * std::sin (x) / x;
            }
        reset();
    }
    void reset() noexcept
    {
        states = {}; momentary = {}; shortTerm = {}; rawMomentary = {};
        integratedCounts = {}; integratedEnergy = {}; rangeCounts = {};
        momentarySum = shortSum = rawSum = windowEnergy = windowRaw = 0;
        absoluteEnergy = rangeEnergy = 0; absoluteCount = rangeCount = 0;
        position = momentaryPosition = shortPosition = windows = 0;
        totalSamples = 0; result = {};
    }
    template <typename Sample>
    void process (const Sample* const* audio, int inputChannels, int samples, bool integrate = true) noexcept
    {
        const int count = std::min (channels, inputChannels);
        if (! audio || count <= 0 || samples <= 0) return;
        double sampleHigh = 0, trueHigh = 0;
        for (int s = 0; s < samples; ++s)
        {
            double energy = 0, raw = 0;
            for (int c = 0; c < count; ++c)
            {
                auto& state = states[static_cast<std::size_t> (c)];
                const double sample = std::isfinite (audio[c][s]) ? static_cast<double> (audio[c][s]) : 0;
                sampleHigh = std::max (sampleHigh, std::abs (sample)); raw += sample * sample;
                state.head = (state.head + 31) & 31;
                state.history[static_cast<std::size_t> (state.head)] = sample;
                state.history[static_cast<std::size_t> (state.head + 32)] = sample;
                const double* history = state.history.data() + state.head;
                for (int p = 0; p < phases; ++p)
                {
                    double interpolated = 0;
                    for (int t = 0; t < 32; ++t)
                        interpolated += history[t] * sinc[static_cast<std::size_t> (p)][static_cast<std::size_t> (t)];
                    trueHigh = std::max (trueHigh, std::abs (interpolated));
                }
                // Cockos channel convention: L/R/C unity, LFE excluded, other
                // channels sqrt(2) amplitude for six or more channels.
                const double weight = channels < 6 || c < 3 ? 1.0 : c == 3 ? 0.0 : std::sqrt (2.0);
                const double p1 = sample * weight - shelf.a1 * state.s1 - shelf.a2 * state.s2;
                const double f1 = shelf.b0 * p1 + shelf.b1 * state.s1 + shelf.b2 * state.s2;
                state.s2 = state.s1; state.s1 = p1;
                const double p2 = f1 - highpass.a1 * state.h1 - highpass.a2 * state.h2;
                const double filtered = highpass.b0 * p2 + highpass.b1 * state.h1 + highpass.b2 * state.h2;
                state.h2 = state.h1; state.h1 = p2;
                energy += filtered * filtered;
            }
            windowEnergy += energy; windowRaw += raw;
            if (++position >= windowLength) finishWindow (integrate);
        }
        result.samplePeak = std::max (result.samplePeak, amplitudeDb (sampleHigh));
        result.truePeak = std::max ({ result.truePeak, amplitudeDb (trueHigh), result.samplePeak });
        if (integrate) totalSamples += static_cast<std::uint64_t> (samples);
        result.seconds = static_cast<double> (totalSamples) / rate;
        result.active = true;
    }
    Snapshot snapshot() const noexcept { return result; }
private:
    static constexpr double pi = 3.1415926535897932384626433832795;
    static constexpr int bins = 1024;
    struct Filter { double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0; } shelf, highpass;
    struct Channel
    {
        double s1 = 0, s2 = 0, h1 = 0, h2 = 0;
        std::array<double, 64> history {};
        int head = 0;
    };
    std::array<Channel, maximumChannels> states {};
    std::array<std::array<double, 32>, 3> sinc {};
    std::array<double, 4> momentary {}, rawMomentary {};
    std::array<double, 30> shortTerm {};
    std::array<std::uint64_t, bins> integratedCounts {}, rangeCounts {};
    std::array<double, bins> integratedEnergy {};
    double rate = 44100, momentarySum = 0, shortSum = 0, rawSum = 0, windowEnergy = 0, windowRaw = 0;
    double absoluteEnergy = 0, rangeEnergy = 0;
    std::uint64_t absoluteCount = 0, rangeCount = 0, totalSamples = 0;
    int channels = 2, phases = 3, position = 0, windowLength = 4410;
    int momentaryPosition = 0, shortPosition = 0, windows = 0;
    Snapshot result;
    static double amplitudeDb (double x) noexcept { return x > 0 ? 20 * std::log10 (x) : -150; }
    static double loudness (double energy) noexcept { return energy > 0 ? -0.691 + 10 * std::log10 (energy) : silence; }
    static int binFor (double db) noexcept { return std::clamp (static_cast<int> ((db + 70) * 10), 0, bins - 1); }
    void finishWindow (bool integrate) noexcept
    {
        position = 0; ++windows;
        auto& m = momentary[static_cast<std::size_t> (momentaryPosition)];
        auto& r = rawMomentary[static_cast<std::size_t> (momentaryPosition)];
        auto& st = shortTerm[static_cast<std::size_t> (shortPosition)];
        momentarySum += windowEnergy - m; shortSum += windowEnergy - st; rawSum += windowRaw - r;
        m = st = windowEnergy; r = windowRaw; windowEnergy = windowRaw = 0;
        momentaryPosition = (momentaryPosition + 1) % 4; shortPosition = (shortPosition + 1) % 30;
        const double me = std::max (0.0, momentarySum / (4 * windowLength));
        const double se = std::max (0.0, shortSum / (30 * windowLength));
        result.momentary = windows >= 4 ? loudness (me) : silence;
        result.shortTerm = windows >= 30 ? loudness (se) : silence;
        result.rms = windows >= 4 && rawSum > 0 ? 10 * std::log10 (rawSum / (4 * windowLength)) : silence;
        if (integrate && windows >= 4 && result.momentary >= -70)
        {
            const auto bin = static_cast<std::size_t> (binFor (result.momentary));
            ++integratedCounts[bin]; integratedEnergy[bin] += me;
            absoluteEnergy += me; ++absoluteCount;
            const int gate = binFor (loudness (absoluteEnergy / static_cast<double> (absoluteCount)) - 10);
            double sum = 0; std::uint64_t n = 0;
            for (int i = gate; i < bins; ++i) { n += integratedCounts[static_cast<std::size_t> (i)]; sum += integratedEnergy[static_cast<std::size_t> (i)]; }
            result.integrated = n > 0 ? loudness (sum / static_cast<double> (n)) : silence;
        }
        if (integrate && windows >= 30 && result.shortTerm >= -70)
        {
            ++rangeCounts[static_cast<std::size_t> (binFor (result.shortTerm))];
            rangeEnergy += se; ++rangeCount;
            const int gate = binFor (loudness (rangeEnergy / static_cast<double> (rangeCount)) - 20);
            std::uint64_t n = 0;
            for (int i = gate; i < bins; ++i) n += rangeCounts[static_cast<std::size_t> (i)];
            if (n >= 20)
            {
                std::uint64_t lowCount = 0, highCount = 0;
                int lo = gate, hi = bins - 1;
                while (lo < bins && static_cast<double> (lowCount) < static_cast<double> (n) * .10) lowCount += rangeCounts[static_cast<std::size_t> (lo++)];
                while (hi >= gate && static_cast<double> (highCount) < static_cast<double> (n) * .05) highCount += rangeCounts[static_cast<std::size_t> (hi--)];
                result.range = std::max (0.0, (hi + 1 - (lo - 1)) * .1); result.rangeReady = true;
            }
        }
    }
};

// Runtime-only control. Requests are atomic; the audio thread owns the engine,
// resets and transport history. Offline executes only one atomic load.
class State final
{
public:
    bool isOnline() const noexcept { return online.load (std::memory_order_acquire); }
    void setOnline (bool value) noexcept
    {
        if (value && ! isOnline()) reset();
        online.store (value, std::memory_order_release);
    }
    void reset() noexcept { requestedReset.fetch_add (1, std::memory_order_release); }
    void prepare (double rate, int count) noexcept
    {
        engine.prepare (rate, count); wasPlaying = false; lastPosition = -1; reset();
    }
    template <typename Sample>
    void process (const Sample* const* audio, int count, int samples, double rate,
                  bool playing, bool hasTransport, double positionSeconds) noexcept
    {
        if (! isOnline()) return;
        const auto request = requestedReset.load (std::memory_order_acquire);
        if (request != consumedReset || (hasTransport && playing && (! wasPlaying
            || (lastPosition >= 0 && std::abs (positionSeconds - lastPosition) > .1))))
        { engine.reset(); consumedReset = request; }
        wasPlaying = hasTransport && playing;
        lastPosition = wasPlaying ? positionSeconds + static_cast<double> (samples) / rate : -1;
        engine.process (audio, count, samples, ! hasTransport || playing);
        publish (engine.snapshot(), request);
    }
    Snapshot read() const noexcept
    {
        Snapshot s;
        if (! isOnline() || publishedReset.load (std::memory_order_acquire) != requestedReset.load (std::memory_order_acquire)) return s;
        s.momentary = values[0].load(); s.shortTerm = values[1].load(); s.integrated = values[2].load();
        s.range = values[3].load(); s.rms = values[4].load(); s.samplePeak = values[5].load();
        s.truePeak = values[6].load(); s.seconds = values[7].load(); s.rangeReady = rangeReady.load(); s.active = true;
        return s;
    }
    void receive (const Snapshot& s) noexcept { publish (s, requestedReset.load()); }
private:
    void publish (const Snapshot& s, std::uint64_t serial) noexcept
    {
        const std::array<double, 8> v { s.momentary, s.shortTerm, s.integrated, s.range, s.rms, s.samplePeak, s.truePeak, s.seconds };
        for (std::size_t i = 0; i < v.size(); ++i) values[i].store (v[i], std::memory_order_relaxed);
        rangeReady.store (s.rangeReady, std::memory_order_relaxed); publishedReset.store (serial, std::memory_order_release);
    }
    Engine engine;
    std::atomic<bool> online { false }, rangeReady { false };
    std::atomic<std::uint64_t> requestedReset { 1 }, publishedReset { 0 };
    std::uint64_t consumedReset = 0;
    std::array<std::atomic<double>, 8> values {};
    bool wasPlaying = false;
    double lastPosition = -1;
};
}
