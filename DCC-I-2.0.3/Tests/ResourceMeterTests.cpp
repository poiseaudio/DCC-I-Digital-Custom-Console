#include "../Source/LoudnessMeter.h"
#include "../Source/PluginCpuMeter.h"
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
void check (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); }
constexpr double pi = 3.14159265358979323846;
DCCILoudness::Snapshot tone (double rate, int block, int channels, double amplitude, double frequency = 1000)
{
    DCCILoudness::Engine engine; engine.prepare (rate, channels);
    std::array<std::vector<double>, 16> data;
    std::array<const double*, 16> pointers {};
    for (int c = 0; c < channels; ++c) { data[c].resize (block); pointers[c] = data[c].data(); }
    const int length = static_cast<int> (rate * 6);
    for (int offset = 0; offset < length; offset += block)
    {
        const int n = std::min (block, length - offset);
        for (int c = 0; c < channels; ++c) for (int i = 0; i < n; ++i)
            data[c][i] = amplitude * std::sin (2 * pi * frequency * (offset + i) / rate + pi / 4);
        engine.process (pointers.data(), channels, n);
    }
    return engine.snapshot();
}
}
int main()
{
    try
    {
        check (DCCICpu::normalReferencePercent == 2, "fixed reference changed");
        check (std::abs (DCCICpu::percentage (.533333333333, 512, 48000) - 5) < 1e-9, "CPU deadline calculation");
        check (DCCICpu::percentage (0, 0, 0) == 0, "invalid CPU input");
        for (const auto& pair : std::array<std::pair<double, int>, 10> {{{ .99, 0 }, {1, 1}, {2.99, 1}, {3, 2}, {6.99, 2}, {7, 3}, {14.99, 3}, {15, 4}, {100, 4}, {250, 4}}})
            check (DCCICpu::band (pair.first) == pair.second, "CPU colour boundary");
        DCCICpu::Meter cpu;
        for (int i = 0; i < 24; ++i) check (! cpu.shouldMeasure(), "CPU warmup");
        std::array<int, 8> phases {};
        for (int group = 0; group < 128; ++group)
        {
            int sampled = 0;
            for (int phase = 0; phase < 8; ++phase) if (cpu.shouldMeasure()) { ++sampled; ++phases[phase]; }
            check (sampled == 1, "CPU must time exactly one in eight blocks");
        }
        for (const auto n : phases) check (n > 0, "CPU sampling phase can hide periodic FFT work");
        cpu.record (.533333333333, 512, 48000, 1234);
        check (cpu.read (1300).active && std::abs (cpu.read (1300).equivalents() - 2.5) < 1e-9, "CPU reference ratio");
        check (! cpu.read (2400).active, "stale CPU reading");
        cpu.reset(); check (! cpu.read (2401).active, "CPU reset");
        for (double rate : {44100., 48000., 96000., 192000.})
        {
            const auto stereo = tone (rate, 257, 2, .1);
            check (std::abs (stereo.integrated + 20.0) < .12, "stereo LUFS calibration");
            check (std::abs (stereo.shortTerm - stereo.momentary) < .03, "steady-state loudness windows");
            check (stereo.rangeReady && stereo.range < .2, "constant tone LRA");
            check (std::abs (stereo.samplePeak + 20) < .03, "sample peak calibration");
            std::cout << rate << " Hz: " << stereo.integrated << " LUFS, " << stereo.truePeak << " dBTP\n";
        }
        const auto mono = tone (48000, 512, 1, .1), stereo = tone (48000, 512, 2, .1);
        check (std::abs (stereo.integrated - mono.integrated - 3.01029995664) < .001, "mono/stereo energy");
        check (std::abs (stereo.integrated - tone (48000, 127, 2, .1).integrated) < 1e-10, "block-boundary independence");
        const auto intersample = tone (48000, 512, 2, .9, 12000);
        check (intersample.truePeak - intersample.samplePeak > 2.8, "true peak detects intersample overs");
        check (std::abs (intersample.truePeak - 20 * std::log10 (.9)) < .15, "true peak calibration");
        DCCILoudness::State state; state.prepare (48000, 2);
        std::array<double, 512> audio; for (int i = 0; i < 512; ++i) audio[i] = std::sin (i * .123) * .7312345678901;
        const auto original = audio; const double* pointers[] { audio.data(), audio.data() };
        state.process (pointers, 2, 512, 48000, true, false, 0);
        check (! state.isOnline() && ! state.read().active, "meter must default offline");
        state.setOnline (true);
        for (int i = 0; i < 400; ++i) state.process (pointers, 2, 512, 48000, true, false, 0);
        check (std::memcmp (original.data(), audio.data(), sizeof (audio)) == 0, "meter altered audio");
        check (state.read().active && state.read().seconds > 4, "online meter did not advance");
        state.reset(); check (! state.read().active, "reset shows stale readings");
        state.process (pointers, 2, 512, 48000, true, false, 0);
        check (state.read().integrated == DCCILoudness::silence && state.read().seconds < .02, "reset did not clear integrated history");
        state.setOnline (false); state.setOnline (true); check (! state.read().active, "re-enable shows stale readings");
        std::cout << "CPU bands/cadence, loudness calibration, true peak, reset, offline and read-only audio tests passed\n";
        return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
