#include "../Source/PreSpaceFX.h"
#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
void check (bool value, const char* message) { if (! value) throw std::runtime_error (message); }
void curves()
{
    PreSpaceFX fx;
    check (fx.settings().ratio == 4 && fx.settings().knee == 3, "New instances must start at 4:1 with a three-dB knee");
    for (std::size_t i = 0; i < PreSpaceFX::ratios.size(); ++i)
    {
        const auto ratio = PreSpaceFX::ratios[i], knee = PreSpaceFX::knees[i];
        check (knee > 0 && (i == 0 || knee > PreSpaceFX::knees[i - 1]), "Preset knees must become progressively softer and never be hard");
        check (std::abs (PreSpaceFX::defaultKnee (ratio) - knee) < 1e-6f, "Ratio preset has the wrong knee");
        const auto curve = PreSpaceFX::makeDeesserCurve (ratio, knee);
        const auto level = std::pow (10.0, 6.0 / 20);
        const auto reduction = -20 * std::log10 (curve.gain (level));
        check (std::abs (reduction - 6 * PreSpaceFX::ratioStrength (ratio)) < 1e-11, "Ratio does not produce its specified dB compression law above the knee");
    }
    for (float ratio : { 2.0f, 2.4f, 3.0f, 4.0f, 5.3f, 8.0f, 10.0f, 20.0f, 100.0f, 10000.0f, 0.0f })
        for (float knee : { .5f, 1.0f, 1.5f, 2.25f, 3.0f, 4.5f, 5.0f, 6.0f })
        {
            const auto curve = PreSpaceFX::makeDeesserCurve (ratio, knee);
            double previousGain = 1, previousOutput = 0;
            for (int step = 0; step <= 20000; ++step)
            {
                const auto level = static_cast<double> (step) / 1000;
                const auto gain = curve.gain (level), output = level * gain;
                check (std::isfinite (gain) && gain > 0 && gain <= previousGain + 1e-12 && gain <= 1,
                    "Rounded knee introduces expansion, nonfinite gain or reversed gain reduction");
                check (output >= previousOutput - 1e-12, "Knee transfer must not turn downward as the input rises");
                previousGain = gain; previousOutput = output;
            }
            for (const auto boundary : { curve.lo, curve.hi })
            {
                constexpr double epsilon = 1e-6;
                const auto value = curve.gain (boundary);
                const auto left = (value - curve.gain (boundary - epsilon)) / epsilon;
                const auto right = (curve.gain (boundary + epsilon) - value) / epsilon;
                check (std::abs (left - right) < 1e-4, "Fine knee has a discontinuous derivative");
            }
        }
    const auto legacy = PreSpaceFX::makeDeesserCurve (0, 6);
    for (int i = 0; i < 100000; ++i)
    {
        const auto level = static_cast<double> (i) / 3271;
        check (legacy.gain (level) == PreSpaceFX::gainForRatio (level), "INF:1 six-dB knee changed the preceding transfer curve");
    }
    auto invalid = fx.settings(); invalid.ratio = std::numeric_limits<float>::quiet_NaN(); invalid.knee = 0;
    const auto safe = PreSpaceFX::sanitise (invalid);
    check (safe.ratio == 4 && safe.knee == .5f, "Ratio/knee sanitizing failed");
}
void processing()
{
    constexpr int frames = 37;
    std::array<std::array<double, frames>, 16> audio {};
    std::array<double*, 16> pointers {};
    for (int channel = 0; channel < 16; ++channel) pointers[static_cast<std::size_t> (channel)] = audio[static_cast<std::size_t> (channel)].data();
    for (const auto rate : { 32000.0, 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        PreSpaceFX fx; fx.prepare (rate); auto settings = fx.settings();
        settings.open = settings.deesser = true; settings.threshold = -36;
        for (int block = 0; block < 1200; ++block)
        {
            if (block % 100 == 0)
            {
                const auto index = static_cast<std::size_t> ((block / 100) % 6);
                settings.ratio = PreSpaceFX::ratios[index]; settings.knee = PreSpaceFX::knees[index]; fx.setSettings (settings);
            }
            for (int channel = 0; channel < 16; ++channel) for (int sample = 0; sample < frames; ++sample)
                audio[static_cast<std::size_t> (channel)][static_cast<std::size_t> (sample)] = .4 * std::sin (2 * 3.14159265358979323846 * 7000 * (block * frames + sample) / rate);
            fx.process (pointers.data(), 16, frames);
            for (int channel = 0; channel < 16; ++channel) for (int sample = 0; sample < frames; ++sample)
            {
                const auto value = audio[static_cast<std::size_t> (channel)][static_cast<std::size_t> (sample)];
                check (std::isfinite (value) && std::abs (value) < 1, "Ratio changes destabilized the audio");
                check (value == audio[0][static_cast<std::size_t> (sample)], "Ratio processing shifted linked channel alignment");
            }
        }
        settings.ratio = 5.37f; settings.knee = 3.42f; fx.setSettings (settings);
        check (fx.settings() == settings, "Fine ratio/knee values did not survive settings storage");
    }
}
}
int main()
{
    try { curves(); processing(); std::cout << "Ratio laws, rounded progressive knees, legacy INF curve, fine values, sample rates and 16-channel alignment passed.\n"; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
