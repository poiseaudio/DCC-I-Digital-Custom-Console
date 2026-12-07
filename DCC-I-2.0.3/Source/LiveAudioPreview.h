#pragma once
#include "PreviewAudioStream.h"
#include "PluginHost.h"
#include <thread>
#include <chrono>

// Detached worker retains its host until the current native audio call exits.
// Stopping a view/session never joins a worker from the UI dispatcher.
class LiveAudioPreview final : public std::enable_shared_from_this<LiveAudioPreview>
{
public:
    static std::shared_ptr<LiveAudioPreview> start (const juce::File& file, std::shared_ptr<PluginHost> host)
    {
        auto stream = PreviewAudioStream::open (file);
        if (! stream) return {};
        auto result = std::shared_ptr<LiveAudioPreview> (new LiveAudioPreview (std::move (stream), std::move (host)));
        result->host->retainPreviewPlayHead (result->playHead);
        std::thread ([result] { result->run(); }).detach();
        return result;
    }
    void configure (double rate, int format) noexcept { expectedRate.store (rate); expectedFormat.store (format); }
    void setActive (bool on) noexcept { if (active.exchange (on) != on) wake.signal(); }
    void stop() noexcept { cancelled.store (true); active.store (false); wake.signal(); }
    bool isIdle() const noexcept { return ! processing.load(); }
private:
    LiveAudioPreview (std::unique_ptr<PreviewAudioStream> s, std::shared_ptr<PluginHost> h)
        : stream (std::move (s)), host (std::move (h)) {}
    struct PlayHead final : juce::AudioPlayHead
    {
        void update (const PreviewAudioStream::Metadata& m) { const juce::SpinLock::ScopedLockType guard (lock); metadata = m; }
        mutable juce::SpinLock lock;
        PreviewAudioStream::Metadata metadata;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PreviewAudioStream::Metadata metadata;
            { const juce::SpinLock::ScopedLockType guard (lock); metadata = this->metadata; }
            if (! metadata.positionValid) return {};
            PositionInfo info; info.setBpm (metadata.bpm); info.setPpqPosition (metadata.ppq);
            info.setTimeInSamples (metadata.samplePosition); info.setTimeInSeconds (metadata.samplePosition / metadata.rate);
            info.setIsPlaying (metadata.playing); return info;
        }
    };
    void run() noexcept
    {
        try
        {
            auto packet = std::make_unique<PreviewAudioStream::Packet>();
            juce::AudioBuffer<float> storage (ChannelFormats::maximumChannels, PreviewAudioStream::frames), view;
            view.setDataToReferTo (storage.getArrayOfWritePointers(), storage.getNumChannels(), storage.getNumSamples());
            juce::MidiBuffer raw, midi; raw.ensureSize (PreviewAudioStream::midiCapacity); midi.ensureSize (PreviewAudioStream::midiCapacity);
            PreviewAudioStream::Metadata metadata;
            auto lastInput = std::chrono::steady_clock::now(), lastSilence = lastInput;
            bool hadInput = false, wasActive = false;
            while (! cancelled.load() && ! host->isShuttingDown())
            {
                const bool on = active.load();
                if (! on || ! wasActive) stream->discard();
                wasActive = on;
                if (! on)
                {
                    // No polling/DSP while this track is not being viewed.
                    // The timeout only checks host shutdown; activation/stop
                    // wakes immediately and never joins native DSP on the UI.
                    wake.wait (1000);
                    continue;
                }
                if (on)
                {
                    const bool received = stream->pop (*packet);
                    const auto now = std::chrono::steady_clock::now();
                    const auto seconds = hadInput ? PreviewAudioStream::frames / metadata.rate : .025;
                    const bool silence = ! received && hadInput && now - lastInput > std::chrono::milliseconds (100)
                        && std::chrono::duration<double> (now - lastSilence).count() >= seconds;
                    if (received || silence)
                    {
                        if (received)
                        { metadata = packet->metadata; hadInput = true; lastInput = now; }
                        else { lastSilence = now; metadata.playing = false; metadata.samples = PreviewAudioStream::frames; }
                        const auto& m = metadata;
                        // UI performs native preparation at the DAW rate/layout.
                        // Discard packets from an old layout until it catches up.
                        if (m.format == host->getChannelFormat() && m.format == expectedFormat.load() && m.rate == expectedRate.load())
                        {
                            view.setDataToReferTo (storage.getArrayOfWritePointers(), m.channels, m.samples);
                            if (silence) view.clear();
                            else for (int c = 0; c < m.channels; ++c)
                                std::memcpy (view.getWritePointer (c), packet->audio[c], sizeof (float) * static_cast<std::size_t> (m.samples));
                            midi.clear();
                            if (received && m.midiBytes)
                            {
                                raw.data.resize (m.midiBytes);
                                std::memcpy (raw.data.begin(), packet->midi, static_cast<std::size_t> (m.midiBytes));
                                midi.addEvents (raw, m.midiOffset, m.samples, -m.midiOffset);
                            }
                            playHead->update (metadata);
                            processing.store (true);
                            // Pause is acknowledged without making UI preparation
                            // wait on a processor that may need UI dispatch.
                            if (active.load() && ! cancelled.load()) host->processBlock (view, midi, playHead.get());
                            processing.store (false);
                            // The computed output is deliberately discarded.
                        }
                    }
                }
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
            }
        }
        catch (...) { processing.store (false); active.store (false); juce::Logger::writeToLog ("DCC-I: silent live analyzer preview stopped after a native processing error."); }
    }
    std::shared_ptr<PlayHead> playHead = std::make_shared<PlayHead>();
    std::unique_ptr<PreviewAudioStream> stream;
    std::shared_ptr<PluginHost> host;
    std::atomic<bool> active { false }, cancelled { false }, processing { false };
    std::atomic<double> expectedRate { 0 };
    std::atomic<int> expectedFormat { -1 };
    juce::WaitableEvent wake;
};
