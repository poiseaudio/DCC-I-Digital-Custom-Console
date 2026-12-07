#include "../Source/PluginProcessor.h"
#include "../Source/PluginRegistry.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <vector>

// Optional steady-state benchmark, not a pass/fail test. No hosted plugins.
// Reports batch input-copy cost separately from the measured audio callback.
// GUI drawing, discovery, IPC/message timers and other host work are excluded.
namespace
{
struct Case { const char* name; double rate; int frames, channels; bool precision64, loudness, prespace; float trim; };
void preventElision (const void* pointer)
{
   #if defined (__GNUC__) || defined (__clang__)
    asm volatile ("" : : "r" (pointer) : "memory");
   #else
    (void) pointer; std::atomic_signal_fence (std::memory_order_seq_cst);
   #endif
}
template <typename Sample> void measure (const Case& c)
{
    DCCIAudioProcessor processor;
    processor.setProcessingPrecision (c.precision64 ? juce::AudioProcessor::doublePrecision : juce::AudioProcessor::singlePrecision);
    const auto layout = c.channels == 2 ? juce::AudioChannelSet::stereo() : ChannelFormats::layout (11);
    auto buses = processor.getBusesLayout(); buses.inputBuses.set (0, layout); buses.outputBuses.set (0, layout);
    if (! processor.setBusesLayout (buses)) throw std::runtime_error ("Unsupported benchmark layout");
    for (auto* parameter : processor.getParameters()) if (parameter->getName (128) == "DCC-I Output Trim")
        if (auto* value = dynamic_cast<juce::RangedAudioParameter*> (parameter)) value->setValueNotifyingHost (value->convertTo0to1 (c.trim));
    if (c.prespace)
    {
        auto s = processor.getPluginHost().getPreSpaceSettings();
        s.open = s.deesser = s.filters = true; s.hpPreset = 1; s.lpPreset = 3;
        s.hpFrequency = 100; s.lpFrequency = 16000; s.hpSlope = s.lpSlope = 12;
        processor.getPluginHost().setPreSpaceSettings (s, false);
    }
    processor.prepareToPlay (c.rate, c.frames); processor.getConsoleState()->setLoudnessOnline (c.loudness);
    juce::AudioBuffer<Sample> audio (c.channels, c.frames), input (c.channels, c.frames); juce::MidiBuffer midi;
    for (int ch = 0; ch < c.channels; ++ch) for (int i = 0; i < c.frames; ++i)
        input.setSample (ch, i, static_cast<Sample> (.18 * std::sin (i * .173 + ch * .17) + .06 * std::sin (i * .713 + ch * .31)));
    const int blocks = c.loudness ? (c.channels > 2 ? 700 : 2500) : c.prespace ? 4000 : 100000;
    const auto batch = [&] (bool process, int count)
    {
        const auto start = std::chrono::steady_clock::now();
        for (int n = 0; n < count; ++n)
        {
            for (int ch = 0; ch < c.channels; ++ch)
                std::memcpy (audio.getWritePointer (ch), input.getReadPointer (ch), static_cast<std::size_t> (c.frames) * sizeof (Sample));
            preventElision (audio.getReadPointer (0));
            if (process) processor.processBlock (audio, midi);
        }
        return std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - start).count() / count;
    };
    batch (true, c.loudness ? 700 : 2000);
    std::array<double, 7> with {}, copy {};
    for (std::size_t trial = 0; trial < with.size(); ++trial)
        if ((trial & 1u) == 0) { copy[trial] = batch (false, blocks); with[trial] = batch (true, blocks); }
        else { with[trial] = batch (true, blocks); copy[trial] = batch (false, blocks); }
    std::sort (with.begin(), with.end()); std::sort (copy.begin(), copy.end());
    const double own = std::max (0.0, with[3] - copy[3]);
    const double budgetUs = static_cast<double> (c.frames) / c.rate * 1e6;
    std::cout << c.name << ',' << (c.precision64 ? 64 : 32) << ',' << c.channels << ',' << c.rate << ',' << c.frames << ','
              << (c.loudness ? 1 : 0) << ',' << (c.prespace ? 1 : 0) << ',' << c.trim << ','
              << with[3] << ',' << copy[3] << ',' << own << ',' << own / budgetUs * 100 << '\n' << std::flush;
}
}
int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-self-cost", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
    std::cout << std::fixed << std::setprecision (6);
    std::cout << "case,precision_bits,channels,sample_rate,buffer_samples,loudness_online,prespace_on,trim_db,batch_us,copy_us,own_audio_us,one_core_audio_percent\n";
    try
    {
        const Case cases[] {
            { "default", 48000, 128, 2, false, false, false, 0 },
            { "default", 48000, 512, 2, false, false, false, 0 },
            { "default", 96000, 128, 2, true, false, false, 0 },
            { "default", 96000, 512, 2, true, false, false, 0 },
            { "default", 96000, 512, 2, false, false, false, 0 },
            { "trim-active", 96000, 512, 2, true, false, false, -6 },
            { "loudness-online", 48000, 512, 2, false, true, false, 0 },
            { "loudness-online", 96000, 512, 2, true, true, false, 0 },
            { "prespace-active", 96000, 512, 2, true, false, true, 0 },
            { "surround-default", 96000, 512, 16, true, false, false, 0 },
            { "surround-loudness", 96000, 512, 16, true, true, false, 0 }
        };
        for (const auto& c : cases) if (c.precision64) measure<double> (c); else measure<float> (c);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100); root.deleteRecursively(); return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
