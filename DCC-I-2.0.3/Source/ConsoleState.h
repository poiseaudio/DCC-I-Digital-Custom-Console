#pragma once
#include <JuceHeader.h>
#include "ConsoleMath.h"
#include "LoudnessMeter.h"
#include "PreviewAudioStream.h"
#include "ChannelFormats.h"
#include <atomic>
#include <functional>

// The audio thread only reads atomics and updates peak accumulators. Registry
// lookups, grouping, file communication and host APIs run on the message thread.
struct ConsoleState final
{
    PreviewAudioTap previewAudio;
    DCCILoudness::State loudness;
    // UI-only bridge callbacks; these never run from processBlock.
    std::function<void(bool)> changeLoudness;
    std::function<void()> requestLoudnessReset;
    void setLoudnessOnline (bool on)
    { loudness.setOnline (on); if (changeLoudness) changeLoudness (on); }
    void resetLoudness()
    { loudness.reset(); if (requestLoudnessReset) requestLoudnessReset(); }

    std::atomic<double> sourceSampleRate { 44100 };
    std::atomic<float> outputDb { 0 }, pan { 0 };
    std::atomic<bool> solo { false }, mute { false }, linked { false }, soloBlocked { false };
    std::atomic<float> dawDb { 0 }, dawPan { 0 };
    // Some control-surface protocols expose a normalized fader position and a
    // separate native dB readout. Never substitute one for the other.
    std::atomic<float> dawFaderPosition { 0 };
    std::atomic<float> dawDefaultPosition { -1 };
    std::atomic<unsigned> dawCapabilities { 15 };
    std::atomic<bool> nativeFader { false };
    std::atomic<bool> dawSolo { false }, dawMute { false }, bridgeAvailable { false };
    std::atomic<int> channelFormat { ChannelFormats::stereo };
    std::array<std::atomic<float>, ChannelFormats::maximumChannels> inputPeak {}, outputPeak {};
    std::array<std::atomic<bool>, ChannelFormats::maximumChannels> inputClip {}, outputClip {};
    std::array<std::atomic<float>, ChannelFormats::maximumChannels> inputLevel {}, outputLevel {};
    std::atomic<std::uint64_t> revision { 0 };
    std::atomic<bool> remoteReady { true };
    juce::String remoteError; // Message-thread-only mirror-load diagnostic.
    juce::String bridgeStatus; // Message-thread-only connection diagnostic.
    // Called only on the message thread; the processor owns the parameter API.
    std::function<void(unsigned, float)> change;
    std::function<void(bool)> changeLink;
    std::function<void()> focusTrack;
    std::function<void(unsigned, bool)> gesture;

    int numChannels() const noexcept { return ChannelFormats::layout (channelFormat.load()).size(); }
    void setFormat (int id) noexcept
    {
        if (! ChannelFormats::valid (id) || channelFormat.exchange (id) == id) return;
        for (auto& value : inputPeak) value.store (0);
        for (auto& value : outputPeak) value.store (0);
        for (auto& value : inputLevel) value.store (0);
        for (auto& value : outputLevel) value.store (0);
        clearClips();
    }
    bool isClipping (bool output) const noexcept
    {
        const auto& clips = output ? outputClip : inputClip;
        for (int i = 0; i < numChannels(); ++i) if (clips[static_cast<std::size_t> (i)].load()) return true;
        return false;
    }

    float displayed (unsigned control) const noexcept
    {
        const bool useDaw = false;
        switch (control)
        {
            case ConsoleMath::output: return useDaw ? dawDb.load() : outputDb.load();
            case ConsoleMath::nativeOutput: return dawFaderPosition.load();
            case ConsoleMath::pan: return useDaw ? dawPan.load() : pan.load();
            case ConsoleMath::solo: return (useDaw ? dawSolo.load() : solo.load()) ? 1.0f : 0.0f;
            case ConsoleMath::mute: return (useDaw ? dawMute.load() : mute.load()) ? 1.0f : 0.0f;
            default: return 0;
        }
    }
    void setLocal (unsigned control, float value) noexcept
    {
        switch (control)
        {
            case ConsoleMath::output: outputDb.store (juce::jlimit (-60.0f, 12.0f, value)); break;
            case ConsoleMath::pan: pan.store (juce::jlimit (-1.0f, 1.0f, value)); break;
            case ConsoleMath::solo: solo.store (value >= .5f); break;
            case ConsoleMath::mute: mute.store (value >= .5f); break;
            default: return;
        }
        ++revision;
    }
    static void accumulate (std::atomic<float>& destination, float peak) noexcept
    {
        auto previous = destination.load (std::memory_order_relaxed);
        while (previous < peak && ! destination.compare_exchange_weak (previous, peak,
                                                    std::memory_order_relaxed)) {}
    }
    template <typename Sample>
    void measure (const juce::AudioBuffer<Sample>& buffer, bool isInput) noexcept
    {
        auto& peaks = isInput ? inputPeak : outputPeak;
        auto& clips = isInput ? inputClip : outputClip;
        for (int channel = 0; channel < juce::jmin (numChannels(), buffer.getNumChannels()); ++channel)
        {
            const auto level = buffer.getMagnitude (channel, 0, buffer.getNumSamples());
            accumulate (peaks[static_cast<std::size_t> (channel)], static_cast<float> (level));
            if (level >= 1.0f) clips[static_cast<std::size_t> (channel)].store (true);
        }
    }
    void tickMeters() noexcept
    {
        for (std::size_t i = 0; i < inputLevel.size(); ++i)
        {
            inputLevel[i].store (juce::jmax (inputPeak[i].exchange (0), inputLevel[i].load() * .76f));
            outputLevel[i].store (juce::jmax (outputPeak[i].exchange (0), outputLevel[i].load() * .76f));
        }
    }
    void clearClips() noexcept
    {
        for (auto& value : inputClip) value.store (false);
        for (auto& value : outputClip) value.store (false);
    }
};
