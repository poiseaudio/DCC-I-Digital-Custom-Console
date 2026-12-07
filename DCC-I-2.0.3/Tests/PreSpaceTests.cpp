#define DCCI_PRESPACE_RESPONSE_TEST 1
#include "../Source/PreSpaceFX.h"
#include "../Source/ControlLinks.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
void require (bool condition, const char* message) { if (! condition) throw std::runtime_error (message); }
double response (PreSpaceFX::Settings settings, double hz, double rate = 48000)
{
    PreSpaceFX fx; fx.setSettings (settings); fx.prepare (rate);
    std::vector<double> left (128), right (128); double* buffers[] { left.data(), right.data() };
    double input = 0, output = 0;
    for (int block = 0; block < 750; ++block)
    {
        for (int i = 0; i < 128; ++i) left[static_cast<std::size_t> (i)] = right[static_cast<std::size_t> (i)] = .4 * std::sin (2 * 3.14159265358979323846 * hz * (block * 128 + i) / rate);
        if (block >= 375) for (const auto x : left) input += x * x;
        fx.process (buffers, 2, 128);
        if (block >= 375) for (const auto x : left) { require (std::isfinite (x), "Nonfinite filter output"); output += x * x; }
        for (std::size_t i = 0; i < left.size(); ++i) require (std::abs (left[i] - right[i]) < 1e-12, "Stereo image shifted");
    }
    return 10 * std::log10 (output / input);
}
void tests()
{
    // Sweep all UI slope steps, both filters and low/high cutoff frequencies.
    // The old blend dropped to -5.73 dB at 18.8 and recovered near 24.
    PreSpaceFX calibrated;
    for (double sampleRate : { 32000., 44100., 48000., 96000., 192000. })
    {
        calibrated.prepare (sampleRate);
        for (bool highpass : { false, true })
            for (double cutoff : { 100., 1000., 3000., 14000., std::min (20000., sampleRate * .45) })
                for (int step = 60; step <= 480; ++step)
                {
                    const double slope = step * .1;
                    const double level = 20 * std::log10 (calibrated.filterMagnitudeForTest (cutoff, slope, highpass, cutoff));
                    require (std::abs (level + 3.01029995664) < .001, "Fine slope moved the -3 dB cutoff");
                    double previous = highpass ? 0 : 1;
                    for (int f = 0; f <= 32; ++f)
                    {
                        const double hz = 10 * std::pow ((sampleRate * .49) / 10, f / 32.0);
                        const double value = calibrated.filterMagnitudeForTest (cutoff, slope, highpass, hz);
                        const double warped = std::tan (3.14159265358979323846 * hz / sampleRate)
                                            / std::tan (3.14159265358979323846 * cutoff / sampleRate);
                        const double x = highpass ? 1 / warped : warped;
                        const double order = slope / 6;
                        const int lower = static_cast<int> (std::floor (order + 1e-10));
                        const double t = std::max (0.0, order - lower);
                        const double expected = 1 / std::sqrt (1 + (1-t)*std::pow (x, 2*lower) + t*std::pow (x, 2*(lower+1)));
                        require (std::abs (value - expected) < 1e-8, "Filter did not match the ordered power-response target");
                        if (step > 60)
                        {
                            const double preceding = calibrated.filterMagnitudeForTest (cutoff, slope - .1, highpass, hz);
                            const bool passband = highpass ? hz > cutoff : hz < cutoff;
                            require (passband ? value >= preceding - 1e-8 : value <= preceding + 1e-8,
                                     "Increasing slope made the knee gentler or weakened rejection");
                        }
                        require (std::isfinite (value) && value <= 1.000001, "Fine slope introduced gain or nonfinite response");
                        if (!(highpass ? value >= previous - .000001 : value <= previous + .000001)) { std::cerr << sampleRate << " " << highpass << " " << cutoff << " " << slope << " " << hz << " " << previous << " " << value << "\n"; throw std::runtime_error ("Fine slope introduced a ripple/notch"); }
                        previous = value;
                    }
                }
    }
    // Fixed button responses still match their original Butterworth orders.
    calibrated.prepare (48000);
    for (bool highpass : { false, true }) for (double slope : { 6., 12., 24., 48. })
        for (double hz : { 50., 100., 200., 1000., 5000., 16000. })
        {
            const double ratio = std::tan (3.14159265358979323846 * hz / 48000)
                               / std::tan (3.14159265358979323846 * 1000 / 48000);
            const double expected = 1 / std::sqrt (1 + std::pow (highpass ? 1 / ratio : ratio, slope / 3));
            require (std::abs (calibrated.filterMagnitudeForTest (1000, slope, highpass, hz) - expected) < 1e-9,
                     "Fixed Butterworth button response changed");
        }
    for (bool highpass : { false, true }) for (double boundary : { 12., 24. })
        for (double hz : { 100., 500., 1000., 2000., 10000. })
        {
            const auto at = calibrated.filterMagnitudeForTest (1000, boundary, highpass, hz);
            for (double offset : { -.0001, .0001 })
                require (std::abs (calibrated.filterMagnitudeForTest (1000, boundary + offset, highpass, hz) - at) < .0001,
                         "Fine slope jumped at a button boundary");
        }
    double previousGain = 1;
    for (double ratio = 0; ratio < 3; ratio += .0001)
    {
        const auto gain = PreSpaceFX::gainForRatio (ratio);
        require (gain > 0 && gain <= previousGain + 1e-12, "De-esser knee must be monotonic without expansion");
        previousGain = gain;
    }
    for (const auto boundary : { .7079457843841379, 1.4125375446227544 })
    {
        constexpr double epsilon = 1e-5;
        const auto left = (PreSpaceFX::gainForRatio (boundary) - PreSpaceFX::gainForRatio (boundary - epsilon)) / epsilon;
        const auto right = (PreSpaceFX::gainForRatio (boundary + epsilon) - PreSpaceFX::gainForRatio (boundary)) / epsilon;
        require (std::abs (left - right) < 1e-4, "Soft knee has a derivative discontinuity");
    }
    PreSpaceFX fx;
    require (! fx.settings().open && ! fx.settings().deesser && ! fx.settings().filters, "Defaults must be offline");
    require (fx.settings().frequency == 5000 && fx.settings().hpPreset == 0 && fx.settings().lpPreset == 0, "Incorrect defaults");
    require (fx.settings().ratio == 4 && fx.settings().knee == 3, "Incorrect 1.0.3 ratio/knee defaults");
    std::array<double, 128> data, original;
    for (std::size_t i = 0; i < data.size(); ++i) data[i] = static_cast<double> (i) / 137;
    original = data; double* pointer[] { data.data() };
    fx.process (pointer, 1, 128); require (data == original, "Offline DSP changed the signal");
    auto s = fx.settings(); s.open = true; fx.setSettings (s); fx.process (pointer, 1, 128);
    require (data == original, "Opening the surface enabled processing");
    auto r = PreSpaceFX::fineRange (PreSpaceFX::hpPresets, 3);
    require (r.minimum == 151 && r.centre == 200 && r.maximum == 299, "200 Hz fine range");
    r = PreSpaceFX::fineRange (PreSpaceFX::hpPresets, 1);
    require (r.minimum == 100 && r.centre == 100 && r.maximum == 149, "Lowest fine range");
    r = PreSpaceFX::fineRange (PreSpaceFX::lpPresets, 1);
    require (r.minimum == 18001 && r.centre == 20000 && r.maximum == 20000, "Highest fine range");
    s.filters = true; s.hpPreset = 5; s.hpFrequency = 400;
    for (const auto slope : PreSpaceFX::slopes)
    {
        s.hpSlope = slope; const auto stop = response (s, 100), pass = response (s, 6000);
        require (stop < -slope * 1.8 && pass > -.2, "High-pass slope/passband response");
    }
    s.hpPreset = 0; s.lpPreset = 12 - 1; s.lpFrequency = 3000;
    for (const auto slope : PreSpaceFX::slopes)
    {
        s.lpSlope = slope; const auto stop = response (s, 12000), pass = response (s, 100);
        require (stop < -slope * 1.8 && pass > -.2, "Low-pass slope/passband response");
    }
    for (float slope = 6; slope <= 48; slope += 1.5f)
    { s.lpSlope = slope; require (response (s, 3000) > -12, "Fine slope introduced a cancellation notch"); }
    // Measure the actual audio path as well as the analytic coefficient sweep.
    for (bool highpass : { false, true })
        for (float slope : { 6.1f, 9.f, 11.9f, 12.1f, 18.8f, 23.9f, 24.1f, 27.7f, 36.f, 47.9f })
        {
            s.hpPreset = highpass ? 1 : 0; s.lpPreset = highpass ? 0 : 1;
            s.hpFrequency = 1000; s.lpFrequency = 3000; s.hpSlope = s.lpSlope = slope;
            const auto measured = response (s, highpass ? 1000 : 3000); if (std::abs (measured + 3.01029995664) >= .002) { std::cerr << "audio " << highpass << " " << slope << " " << measured << "\n"; throw std::runtime_error ("Audio path did not retain calibrated cutoff"); }
        }
    // The user's exact Plugindoctor example: HPF 200 Hz, 24 -> 27.7.
    // Check actual processed samples, not just the design coefficients.
    s.hpPreset = 3; s.lpPreset = 0; s.hpFrequency = 200;
    for (double hz : { 100., 150., 180., 220., 250., 300., 400. })
    {
        s.hpSlope = 24; const double before = response (s, hz);
        s.hpSlope = 27.7f; const double after = response (s, hz);
        require (hz < 200 ? after < before : after > before,
                 "200 Hz / 27.7 slope screenshot regression in actual DSP");
    }
    // Repeated slope/frequency changes exercise the existing 5 ms transition
    // and filter state reuse with a full 16-channel bus.
    {
        PreSpaceFX moving; moving.prepare (48000);
        std::array<std::array<double, 128>, 16> audio {};
        std::array<double*, 16> pointers {};
        for (int c = 0; c < 16; ++c) pointers[c] = audio[c].data();
        auto settings = s; settings.hpPreset = settings.lpPreset = 1;
        for (int block = 0; block < 2000; ++block)
        {
            settings.hpSlope = 6 + (block % 421) * .1f;
            settings.lpSlope = 48 - (block % 421) * .1f;
            settings.hpFrequency = 100 + (block % 900);
            settings.lpFrequency = 3000 + (block % 17000);
            moving.setSettings (settings);
            for (auto& channel : audio) for (int i = 0; i < 128; ++i)
                channel[i] = .1 * std::sin ((block * 128 + i) * .123);
            moving.process (pointers.data(), 16, 128);
            for (const auto& channel : audio) for (double value : channel)
                require (std::isfinite (value) && std::abs (value) < 1, "Retuning produced unstable output");
        }
    }
    s.filters = false; s.deesser = true; s.frequency = 2000; s.threshold = -36;
    require (response (s, 14000) < -15, "De-esser is not reducing the high shelf");
    require (response (s, 40) > -.2, "De-esser is reducing the entire signal");
    s.ratio = 0; s.knee = 6; s.threshold = -84; require (response (s, 14000) < -50, "Unexpected INF de-esser range cap");
    s.open = false; fx.setSettings (s); require (fx.settings().threshold == -84 && fx.settings().deesser, "Closing discarded settings");
    for (const auto rate : { 32000., 44100., 48000., 96000., 192000. })
    {
        fx.prepare (rate); s.open = true; s.frequency = 16000; s.filters = true; s.hpPreset = 8; s.hpFrequency = 1000; s.hpSlope = 48; s.lpPreset = 1; s.lpFrequency = 20000; s.lpSlope = 48; fx.setSettings (s);
        for (int j = 0; j < 100; ++j)
        { for (auto& x : data) x = .3; fx.process (pointer, 1, 128); for (auto x : data) require (std::isfinite (x) && std::abs (x) < 3, "Filter stability/sample-rate safety"); }
    }
    ControlLinks bank;
    bank.slots[0].lead = 2; bank.slots[0].follow = 3; bank.slots[0].enabled = true; bank.slots[0].previous = .5f;
    bank.observe (3, .8f, true); require (bank.slots[0].pending == 0, "Follow changed Lead");
    bank.observe (2, .75f, true); require (std::abs (bank.slots[0].pending.exchange (0) - .25f) < 1e-6f, "Relative link delta");
    bank.slots[0].enabled = false; bank.observe (2, .9f, true); require (bank.slots[0].pending == 0, "Disabled link moved Follow");
    std::array<ControlLinks::Assignment, 4> links {};
    links[0] = { "A", "B", false, true }; links[1] = { "B", "A", false, true };
    require (ControlLinks::hasCycle (links), "Feedback cycle accepted"); links[1].follow = "C";
    require (! ControlLinks::hasCycle (links), "Acyclic links rejected");
    std::cout << "Pre-Space DSP, fine ranges, filter slopes, unbounded shelf reduction, sample rates and one-way links pass.\n";
}
void benchmark()
{
    constexpr int frames = 128, blocks = 16000; constexpr double rate = 96000;
    std::array<std::array<float, frames>, 16> audio {}; std::array<float*, 16> pointers {};
    for (int i = 0; i < 16; ++i) pointers[static_cast<std::size_t> (i)] = audio[static_cast<std::size_t> (i)].data();
    for (double sampleRate : { 48000., rate }) for (int channels : { 2, 16 }) for (int mode : { 0, 1, 2, 3 })
    {
        PreSpaceFX fx; fx.prepare (sampleRate); PreSpaceFX::Settings s;
        s.open = mode != 0; s.deesser = mode != 0; s.filters = mode >= 2;
        s.hpPreset = 3; s.hpFrequency = 200; s.lpPreset = 6; s.lpFrequency = 10000; s.hpSlope = s.lpSlope = mode == 2 ? 12 : 48; fx.setSettings (s);
        const auto start = std::chrono::steady_clock::now();
        for (int j = 0; j < blocks; ++j)
        {
            for (int c = 0; c < channels; ++c) for (int i = 0; i < frames; ++i) audio[static_cast<std::size_t> (c)][static_cast<std::size_t> (i)] = (i & 1) ? .3f : -.3f;
            fx.process (pointers.data(), channels, frames);
        }
        const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
        std::cout << sampleRate << " Hz, " << channels << " channels, " << (mode == 0 ? "offline" : mode == 1 ? "de-esser" : mode == 2 ? "de-esser + 12 dB HP/LP" : "de-esser + 48 dB HP/LP") << ": " << seconds * 1e6 / blocks << " us/block, " << seconds / (blocks * frames / sampleRate) * 100 << "% of one real-time core; checksum " << audio[0][0] << '\n';
    }
    std::cout << "Pre-Space fixed storage: " << sizeof (PreSpaceFX) << " bytes per chain.\n";
}
}
int main (int argc, char**)
{
    try { if (argc > 1) benchmark(); else tests(); }
    catch (const std::exception& error) { std::cerr << "FAIL: " << error.what() << '\n'; return 1; }
}
