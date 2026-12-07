#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include "FilterSlopeTable.h"
#if defined (DCCI_PRESPACE_RESPONSE_TEST)
#include <complex>
#endif
#include <cstdint>

// Fixed-size, zero-latency DSP. No allocation, locks, FFT, oversampling or
// per-sample logarithms. Common ratios use exact root forms; arbitrary fine
// ratios use one power shared by all channels. Offline skips steady DSP.
class PreSpaceFX final
{
public:
    static constexpr int maximumChannels = 16;
    struct Settings
    {
        bool open = false, deesser = false, filters = false;
        float frequency = 5000, threshold = -24;
        float ratio = 4, knee = 3; // Ratio 0 represents INF:1 in saved state.
        int hpPreset = 0, lpPreset = 0, hpOrder = 1, lpOrder = 1;
        float hpFrequency = 100, lpFrequency = 20000, hpSlope = 12, lpSlope = 12;
        bool operator== (const Settings&) const = default;
    };
    inline static constexpr std::array<float, 9> hpPresets { 0, 100, 150, 200, 300, 400, 500, 600, 1000 };
    inline static constexpr std::array<float, 12> lpPresets { 0, 20000, 18000, 16000, 15000, 12000, 10000, 8000, 6000, 5000, 4000, 3000 };
    inline static constexpr std::array<float, 4> slopes { 6, 12, 24, 48 };
    inline static constexpr std::array<float, 6> ratios { 2, 3, 4, 8, 10, 0 };
    inline static constexpr std::array<float, 6> knees { 1.5f, 2.25f, 3, 4.5f, 5, 6 };
    static double ratioStrength (double value) noexcept { return value <= 0 ? 1 : 1 - 1 / value; }
    static float ratioFromStrength (double value) noexcept
    { return value >= 1 ? 0 : static_cast<float> (std::clamp (1 / (1 - value), 2.0, 10000.0)); }
    static float defaultKnee (float value) noexcept
    {
        const auto strength = ratioStrength (value);
        for (std::size_t i = 1; i < ratios.size(); ++i)
        {
            const auto a = ratioStrength (ratios[i - 1]), b = ratioStrength (ratios[i]);
            if (strength <= b) return static_cast<float> (knees[i - 1] + (knees[i] - knees[i - 1]) * std::clamp ((strength - a) / (b - a), 0.0, 1.0));
        }
        return knees.back();
    }

    struct FineRange { float minimum, centre, maximum; };
    template <std::size_t N>
    static FineRange fineRange (const std::array<float, N>& choices, int selected, float step = 1)
    {
        const auto centre = choices[static_cast<std::size_t> (std::clamp (selected, 0, static_cast<int> (N) - 1))];
        float lo = centre, hi = centre;
        bool below = false, above = false;
        for (const auto value : choices)
            if (value > 0)
            {
                if (value < centre && (! below || value > lo)) { lo = value; below = true; }
                if (value > centre && (! above || value < hi)) { hi = value; above = true; }
            }
        return { below ? lo + step : centre, centre, above ? hi - step : centre };
    }

    Settings settings() const noexcept
    {
        Settings s;
        s.open = open.load(); s.deesser = deesser.load(); s.filters = filters.load();
        s.frequency = frequency.load(); s.threshold = threshold.load();
        s.ratio = deesserRatio.load(); s.knee = deesserKnee.load();
        s.hpPreset = hpPreset.load(); s.lpPreset = lpPreset.load();
        s.hpOrder = hpOrder.load(); s.lpOrder = lpOrder.load();
        s.hpFrequency = hpFrequency.load(); s.lpFrequency = lpFrequency.load();
        s.hpSlope = hpSlope.load(); s.lpSlope = lpSlope.load();
        return s;
    }
    static Settings sanitise (Settings s) noexcept
    {
        const auto bounded = [] (float v, float lo, float hi, float fallback)
        { return std::isfinite (v) ? std::clamp (v, lo, hi) : fallback; };
        s.frequency = bounded (s.frequency, 2000, 16000, 5000);
        s.threshold = bounded (s.threshold, -96, 0, -24);
        s.ratio = ! std::isfinite (s.ratio) ? 4 : s.ratio <= 0 ? 0 : std::clamp (s.ratio, 2.0f, 10000.0f);
        s.knee = bounded (s.knee, .5f, 6, defaultKnee (s.ratio));
        s.hpPreset = std::clamp (s.hpPreset, 0, static_cast<int> (hpPresets.size()) - 1);
        s.lpPreset = std::clamp (s.lpPreset, 0, static_cast<int> (lpPresets.size()) - 1);
        s.hpOrder = std::clamp (s.hpOrder, 0, 3); s.lpOrder = std::clamp (s.lpOrder, 0, 3);
        s.hpFrequency = bounded (s.hpFrequency, 100, 1000, 100);
        s.lpFrequency = bounded (s.lpFrequency, 3000, 20000, 20000);
        s.hpSlope = bounded (s.hpSlope, 6, 48, 12); s.lpSlope = bounded (s.lpSlope, 6, 48, 12);
        return s;
    }
    void setSettings (Settings input) noexcept
    {
        const auto s = sanitise (input);
        open = s.open; deesser = s.deesser; filters = s.filters;
        frequency = s.frequency; threshold = s.threshold;
        deesserRatio = s.ratio; deesserKnee = s.knee;
        hpPreset = s.hpPreset; lpPreset = s.lpPreset;
        hpOrder = s.hpOrder; lpOrder = s.lpOrder;
        hpFrequency = s.hpFrequency; lpFrequency = s.lpFrequency;
        hpSlope = s.hpSlope; lpSlope = s.lpSlope;
    }
    void prepare (double sampleRate) noexcept
    {
        rate = std::isfinite (sampleRate) && sampleRate >= 8000 ? sampleRate : 44100;
        state = {}; mixDeesser = mixFilters = 0; envelope = sustained = 0; reduction = 1; filterReady = false; retune = 0;
        ramp = 1.0 - std::exp (-1.0 / (rate * .002));
        attackFast = std::exp (-1.0 / (rate * .00008));
        attackNormal = std::exp (-1.0 / (rate * .00035));
        releaseFast = std::exp (-1.0 / (rate * .012));
        releaseSlow = std::exp (-1.0 / (rate * .040));
        sustainCoefficient = std::exp (-1.0 / (rate * .020));
        detectorPole = pole (settings().frequency);
        preparedRatio = preparedKnee = -1;
    }
    float gainReduction() const noexcept { return meter.load (std::memory_order_relaxed); }
#if defined (DCCI_PRESPACE_RESPONSE_TEST)
    double filterMagnitudeForTest (double cutoff, double slope, bool highpass, double frequencyHz) const
    {
        const auto c = coefficients (cutoff, slope, highpass);
        const auto z = std::polar (1.0, -2 * 3.14159265358979323846 * frequencyHz / rate);
        std::complex<double> h { 1, 0 };
        for (int i = 0; i < c.count; ++i)
        {
            const auto& b = c.sections[static_cast<std::size_t> (i)];
            const auto stage = (b.b0 + b.b1 * z + b.b2 * z * z) / (1.0 + b.a1 * z + b.a2 * z * z);
            if (i == 0 && c.firstBlend < 1)
            {
                const double g = c.onePole / (1 - c.onePole);
                const auto first = highpass ? (1.0 - z) / ((1 + g) + (g - 1) * z)
                                            : g * (1.0 + z) / ((1 + g) + (g - 1) * z);
                h = first + c.firstBlend * (stage - first);
            }
            else h *= stage;
        }
        return std::abs (h);
    }
#endif
    static double gainForRatio (double ratio) noexcept
    {
        constexpr double lo = .7079457843841379, hi = 1.4125375446227544;
        if (ratio <= lo) return 1;
        if (ratio >= hi) return 1 / ratio;
        const double t = (ratio - lo) / (hi - lo);
        // Cubic Hermite knee: unity and zero slope at -3 dB, joining the
        // infinite-ratio curve and its derivative at +3 dB. No threshold kink
        // and no per-sample log/pow or coefficient-rate reduction.
        return 1 + (1 / hi - 1) * t * t * (3 - 2 * t)
                 - (hi - lo) / (hi * hi) * t * t * (t - 1);
    }

    struct DeesserCurve
    {
        double strength = 1, lo = .7079457843841379, hi = 1.4125375446227544, endGain = 1 / 1.4125375446227544, endTangent = 0;
        bool legacy = true;
        double aboveKnee (double level) const noexcept
        {
            if (strength == 1) return 1 / level;
            if (strength == .5) return 1 / std::sqrt (level);
            if (strength == .75 || strength == .875)
            {
                const auto root = std::sqrt (level), fourth = std::sqrt (root);
                return strength == .75 ? 1 / (root * fourth) : 1 / (root * fourth * std::sqrt (fourth));
            }
            return std::pow (level, -strength);
        }
        double gain (double level) const noexcept
        {
            // Keep old projects and the nominal INF preset sample-identical
            // to 1.0.2, including its existing rounded six-dB knee.
            if (legacy) return gainForRatio (level);
            if (level <= lo) return 1;
            if (level >= hi) return aboveKnee (level);
            const auto t = (level - lo) / (hi - lo);
            return 1 + (endGain - 1) * t * t * (3 - 2 * t) + endTangent * t * t * (t - 1);
        }
    };
    static DeesserCurve makeDeesserCurve (float ratio, float knee) noexcept
    {
        DeesserCurve curve;
        curve.legacy = ratio == 0 && knee == 6;
        curve.strength = ratioStrength (ratio);
        curve.lo = std::pow (10.0, -static_cast<double> (knee) / 40);
        curve.hi = std::pow (10.0, static_cast<double> (knee) / 40);
        curve.endGain = curve.aboveKnee (curve.hi);
        curve.endTangent = -curve.strength * curve.endGain / curve.hi * (curve.hi - curve.lo);
        return curve;
    }

    template <typename Sample>
    void process (Sample* const* audio, int channels, int samples) noexcept
    {
        const auto s = settings();
        const bool ess = s.open && s.deesser, fil = s.open && s.filters && (s.hpPreset != 0 || s.lpPreset != 0);
        if (! ess && ! fil && mixDeesser < 1e-7 && mixFilters < 1e-7)
        { mixDeesser = mixFilters = 0; meter.store (0, std::memory_order_relaxed); return; }
        channels = std::clamp (channels, 0, maximumChannels);
        const double targetPole = pole (s.frequency), thresholdGain = std::pow (10.0, s.threshold / 20.0);
        const bool filterWork = fil || mixFilters > 1e-7;
        if (filterWork && (! filterReady || (retune <= 0 && (s.hpPreset != filterSettings.hpPreset || s.lpPreset != filterSettings.lpPreset
            || s.hpFrequency != filterSettings.hpFrequency || s.lpFrequency != filterSettings.lpFrequency
            || s.hpSlope != filterSettings.hpSlope || s.lpSlope != filterSettings.lpSlope))))
        {
            previousSettings = filterSettings; hpPrevious = hpCurrent; lpPrevious = lpCurrent;
            for (auto& channel : state) { channel.oldHp = channel.hp; channel.oldLp = channel.lp; channel.hp = {}; channel.lp = {}; }
            retune = filterReady && mixFilters > 1e-7 ? 1.0 : 0.0;
            filterSettings = s; hpCurrent = coefficients (s.hpFrequency, s.hpSlope, true); lpCurrent = coefficients (s.lpFrequency, s.lpSlope, false); filterReady = true;
        }
        const bool deessWork = ess || mixDeesser > 1e-7;
        if (deessWork && (preparedRatio != s.ratio || preparedKnee != s.knee))
        { deesserCurve = makeDeesserCurve (s.ratio, s.knee); preparedRatio = s.ratio; preparedKnee = s.knee; }
        std::array<double, maximumChannels> input {};
        for (int i = 0; i < samples; ++i)
        {
            if (deessWork) detectorPole += ramp * (targetPole - detectorPole);
            const double dc = detectorPole;
            mixDeesser += ramp * ((ess ? 1.0 : 0.0) - mixDeesser);
            mixFilters += ramp * ((fil ? 1.0 : 0.0) - mixFilters);
            double peak = 0;
            for (int c = 0; c < channels; ++c)
            {
                auto& ch = state[static_cast<std::size_t> (c)];
                const double x = std::isfinite (audio[c][i]) ? audio[c][i] : 0;
                input[static_cast<std::size_t> (c)] = x;
                if (deessWork)
                {
                    const double v = (x - ch.deessLow) * dc;
                    const double low = v + ch.deessLow; ch.deessLow = low + v;
                    peak = std::max (peak, std::abs (x - low));
                }
            }
            SectionCoefficients shelf;
            double shelfM1 = 0;
            if (deessWork)
            {
                sustained = sustainCoefficient * sustained + (1 - sustainCoefficient) * peak;
                const double time = peak > envelope ? (peak > thresholdGain * 2 ? attackFast : attackNormal)
                                                    : (sustained > thresholdGain ? releaseSlow : releaseFast);
                envelope = time * envelope + (1 - time) * peak;
                const double detectorLevel = envelope / std::max (thresholdGain, 1e-12);
                const double target = deesserCurve.gain (detectorLevel);
                const double gainTime = target < reduction ? attackFast : releaseFast;
                reduction = gainTime * reduction + (1 - gainTime) * target;
                const double a = std::sqrt (std::max (reduction, 1e-15));
                const double g = dc / (1 - dc) * std::sqrt (a), k = 1.4142135623730951;
                const double a1 = 1 / (1 + g * (g + k));
                shelf = { a1, g * a1, g * g * a1, k };
                shelfM1 = k * a * (1 - a);
            }
            for (int c = 0; c < channels; ++c)
            {
                auto& ch = state[static_cast<std::size_t> (c)];
                const auto x = input[static_cast<std::size_t> (c)];
                // A genuine dynamic high shelf: low-frequency gain is unity,
                // high-frequency gain is reduction, with no bell or range cap.
                const double shelved = deessWork ? ch.shelf.runShelf (x, shelf, reduction, shelfM1, 1 - reduction) : x;
                const double deessed = x + mixDeesser * (shelved - x);
                double filtered = deessed;
                if (filterWork)
                {
                    if (filterSettings.hpPreset != 0) filtered = ch.hp.run (filtered, hpCurrent, true);
                    if (filterSettings.lpPreset != 0) filtered = ch.lp.run (filtered, lpCurrent, false);
                    if (retune > 0)
                    {
                        double old = deessed;
                        if (previousSettings.hpPreset != 0) old = ch.oldHp.run (old, hpPrevious, true);
                        if (previousSettings.lpPreset != 0) old = ch.oldLp.run (old, lpPrevious, false);
                        filtered += retune * (old - filtered);
                    }
                }
                audio[c][i] = static_cast<Sample> (deessed + mixFilters * (filtered - deessed));
            }
            if (retune > 0) retune = std::max (0.0, retune - 1.0 / (rate * .005));
        }
        // The host enables denormal flushing. Also clear tiny stored states at
        // block boundaries for standalone callers, without per-sample branches.
        for (int c = 0; c < channels; ++c)
        {
            auto& ch = state[static_cast<std::size_t> (c)];
            ch.hp.clearTiny(); ch.lp.clearTiny(); ch.oldHp.clearTiny(); ch.oldLp.clearTiny();
        }
        meter.store (static_cast<float> (-20 * std::log10 (std::max (reduction, 1e-15))), std::memory_order_relaxed);
    }

private:
    struct SectionCoefficients { double a1 = 1, a2 = 0, a3 = 0, k = 1; };
    struct FilterCoefficients
    {
        struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
        std::array<Biquad, 4> sections;
        double onePole = .1, firstBlend = 1;
        int count = 1;
    };
    struct Section
    {
        double s1 = 0, s2 = 0;
        double run (double x, const SectionCoefficients& c, bool highpass) noexcept
        {
            const double v3 = x - s2, v1 = c.a1 * s1 + c.a2 * v3;
            const double v2 = s2 + c.a2 * s1 + c.a3 * v3;
            s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
            if (std::abs (s1) < 1e-25) s1 = 0;
            if (std::abs (s2) < 1e-25) s2 = 0;
            return highpass ? x - c.k * v1 - v2 : v2;
        }
        double runShelf (double x, const SectionCoefficients& c, double m0, double m1, double m2) noexcept
        {
            const double v3 = x - s2, v1 = c.a1 * s1 + c.a2 * v3;
            const double v2 = s2 + c.a2 * s1 + c.a3 * v3;
            s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
            if (std::abs (s1) < 1e-25) s1 = 0;
            if (std::abs (s2) < 1e-25) s2 = 0;
            return m0 * x + m1 * v1 + m2 * v2;
        }
    };
    struct Filter
    {
        struct BiquadState
        {
            double s1 = 0, s2 = 0;
            double run (double x, const FilterCoefficients::Biquad& c) noexcept
            {
                const double y = c.b0 * x + s1;
                s1 = c.b1 * x - c.a1 * y + s2;
                s2 = c.b2 * x - c.a2 * y;
                return y;
            }
        };
        std::array<BiquadState, 4> sections;
        double low = 0;
        double run (double x, const FilterCoefficients& c, bool highpass) noexcept
        {
            double result = x;
            if (c.firstBlend < 1)
            {
                const double v = (x - low) * c.onePole, l = low + v; low = l + v;
                const double first = highpass ? x - l : l;
                if (c.firstBlend <= 0) return first;
                result = first + c.firstBlend * (sections[0].run (x, c.sections[0]) - first);
            }
            else result = sections[0].run (x, c.sections[0]);
            for (int i = 1; i < c.count; ++i)
                result = sections[static_cast<std::size_t> (i)].run (result, c.sections[static_cast<std::size_t> (i)]);
            return result;
        }
        void clearTiny() noexcept
        {
            if (std::abs (low) < 1e-25) low = 0;
            for (auto& s : sections)
            { if (std::abs (s.s1) < 1e-25) s.s1 = 0; if (std::abs (s.s2) < 1e-25) s.s2 = 0; }
        }
    };
    struct Channel { double deessLow = 0; Section shelf; Filter hp, lp, oldHp, oldLp; };
    std::array<Channel, maximumChannels> state {};
    std::atomic<bool> open { false }, deesser { false }, filters { false };
    std::atomic<float> frequency { 5000 }, threshold { -24 }, hpFrequency { 100 }, lpFrequency { 20000 }, hpSlope { 12 }, lpSlope { 12 }, meter { 0 };
    std::atomic<float> deesserRatio { 4 }, deesserKnee { 3 };
    std::atomic<int> hpPreset { 0 }, lpPreset { 0 }, hpOrder { 1 }, lpOrder { 1 };
    double rate = 44100, mixDeesser = 0, mixFilters = 0, envelope = 0, sustained = 0, reduction = 1;
    double ramp = .01, attackFast = .8, attackNormal = .95, releaseFast = .998, releaseSlow = .999, sustainCoefficient = .999, detectorPole = .1;
    Settings filterSettings, previousSettings;
    FilterCoefficients hpCurrent, lpCurrent, hpPrevious, lpPrevious;
    bool filterReady = false;
    double retune = 0;
    DeesserCurve deesserCurve;
    float preparedRatio = -1, preparedKnee = -1;
    double pole (double hz) const noexcept
    {
        const double g = std::tan (3.14159265358979323846 * std::clamp (hz, 10.0, rate * .49) / rate);
        return g / (1 + g);
    }
    FilterCoefficients coefficients (double hz, double slope, bool highpass) const noexcept
    {
        // Each prototype is a stable spectral factor of a monotonic power
        // response, not a pole or dry/wet morph. It holds the cutoff AND the
        // direction of the complete slope progression. Table steps match the
        // existing 0.1 dB/Oct controls; no solving/iteration on the audio thread.
        const int index = std::clamp (static_cast<int> (std::lround ((slope - 6) * 10)), 0, 420);
        const auto& prototype = DCCIFilterSlopes::prototypes[static_cast<std::size_t> (index)];
        FilterCoefficients result; result.onePole = pole (hz); result.firstBlend = 1;
        const double g = result.onePole / (1 - result.onePole);
        result.count = prototype.count;
        for (int i = 0; i < result.count; ++i)
        {
            const auto& section = prototype.sections[static_cast<std::size_t> (i)];
            const double stageG = highpass ? g / section.frequency : g * section.frequency;
            if (section.firstOrder)
            {
                const double inverse = 1 / (1 + stageG);
                const double b0 = (highpass ? 1 : stageG) * inverse;
                result.sections[static_cast<std::size_t> (i)] = {
                    b0, highpass ? -b0 : b0, 0, (stageG - 1) * inverse, 0 };
            }
            else
            {
                const double inverse = 1 / (1 + stageG * (stageG + section.damping));
                const double b0 = (highpass ? 1 : stageG * stageG) * inverse;
                result.sections[static_cast<std::size_t> (i)] = {
                    b0, (highpass ? -2 : 2) * b0, b0,
                    2 * (stageG * stageG - 1) * inverse,
                    (1 - stageG * section.damping + stageG * stageG) * inverse };
            }
        }
        return result;
    }

};
