#pragma once
#include <JuceHeader.h>
#include "ChannelFormats.h"
#include <atomic>
#include <cstring>
#include <new>

// One producer (DAW callback) and one consumer (selected app mirror). Mapping,
// allocation and file lifecycle stay on the UI; callbacks only try-lock/copy.
class PreviewAudioStream final
{
public:
    static constexpr int frames = 1024, slots = 16, midiCapacity = 4096;
    struct Metadata
    {
        int channels = 0, samples = 0, format = 0, midiBytes = 0, midiOffset = 0;
        double rate = 44100, bpm = 120, ppq = 0;
        std::int64_t samplePosition = 0;
        bool positionValid = false, playing = false;
    };
    struct Packet
    {
        Metadata metadata;
        float audio[ChannelFormats::maximumChannels][frames];
        juce::uint8 midi[midiCapacity];
    };
    struct alignas(64) Shared
    {
        std::atomic<std::uint64_t> magic { 0 }, written { 0 }, read { 0 }, dropped { 0 };
        Packet packets[slots];
    };
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    static constexpr std::uint64_t signature = 0x4443434950525601ULL;

    static std::unique_ptr<PreviewAudioStream> create (const juce::File& file)
    {
        { juce::FileOutputStream output (file);
          if (! output.openedOk() || ! output.setPosition (sizeof (Shared) - 1) || ! output.writeByte (0)) return {}; }
        auto result = std::unique_ptr<PreviewAudioStream> (new PreviewAudioStream (file, true));
        if (! result->mapping || result->mapping->getSize() != sizeof (Shared)) return {};
        result->shared = new (result->mapping->getData()) Shared {};
        result->shared->magic.store (signature, std::memory_order_release);
        return result;
    }
    static std::unique_ptr<PreviewAudioStream> open (const juce::File& file)
    {
        if (file.getSize() != sizeof (Shared)) return {};
        auto result = std::unique_ptr<PreviewAudioStream> (new PreviewAudioStream (file, false));
        if (! result->mapping || result->mapping->getSize() != sizeof (Shared)) return {};
        result->shared = static_cast<Shared*> (result->mapping->getData());
        if (result->shared->magic.load (std::memory_order_acquire) != signature) return {};
        return result;
    }
    ~PreviewAudioStream() { mapping.reset(); if (owner) file.deleteFile(); }

    template <typename Sample>
    void push (const juce::AudioBuffer<Sample>& audio, const juce::MidiBuffer& midi,
               double rate, int format, juce::AudioPlayHead* playHead) noexcept
    {
        if (! shared || midi.data.size() > midiCapacity || ! ChannelFormats::valid (format)
            || audio.getNumChannels() != ChannelFormats::layout (format).size() || ! std::isfinite (rate) || rate <= 0) return;
        Metadata meta; meta.channels = audio.getNumChannels(); meta.rate = rate; meta.format = format;
        meta.midiBytes = midi.data.size();
        if (playHead != nullptr)
            if (const auto position = playHead->getPosition())
            {
                meta.positionValid = true; meta.playing = position->getIsPlaying();
                meta.bpm = position->getBpm().orFallback (120.0);
                meta.ppq = position->getPpqPosition().orFallback (0.0);
                meta.samplePosition = position->getTimeInSamples().orFallback (0);
            }
        for (int offset = 0; offset < audio.getNumSamples(); offset += frames)
        {
            const auto write = shared->written.load (std::memory_order_relaxed);
            if (write - shared->read.load (std::memory_order_acquire) >= slots)
            { shared->dropped.fetch_add (1, std::memory_order_relaxed); return; }
            auto& packet = shared->packets[write % slots];
            packet.metadata = meta; packet.metadata.samples = juce::jmin (frames, audio.getNumSamples() - offset);
            packet.metadata.midiOffset = offset;
            packet.metadata.samplePosition += offset;
            packet.metadata.ppq += static_cast<double> (offset) * meta.bpm / (rate * 60.0);
            for (int c = 0; c < meta.channels; ++c)
                for (int s = 0; s < packet.metadata.samples; ++s)
                    packet.audio[c][s] = static_cast<float> (audio.getSample (c, offset + s));
            if (meta.midiBytes) std::memcpy (packet.midi, midi.data.begin(), static_cast<std::size_t> (meta.midiBytes));
            shared->written.store (write + 1, std::memory_order_release);
        }
    }
    bool pop (Packet& destination) noexcept
    {
        const auto read = shared->read.load (std::memory_order_relaxed);
        if (read == shared->written.load (std::memory_order_acquire)) return false;
        const auto& source = shared->packets[read % slots];
        const auto& m = source.metadata;
        if (m.channels > 0 && m.channels <= ChannelFormats::maximumChannels && m.samples > 0 && m.samples <= frames
            && m.midiBytes >= 0 && m.midiBytes <= midiCapacity && ChannelFormats::valid (m.format)
            && m.channels == ChannelFormats::layout (m.format).size() && std::isfinite (m.rate) && m.rate > 0)
        {
            destination.metadata = m;
            for (int c = 0; c < m.channels; ++c)
                std::memcpy (destination.audio[c], source.audio[c], sizeof (float) * static_cast<std::size_t> (m.samples));
            if (m.midiBytes) std::memcpy (destination.midi, source.midi, static_cast<std::size_t> (m.midiBytes));
            shared->read.store (read + 1, std::memory_order_release);
            return true;
        }
        shared->read.store (read + 1, std::memory_order_release);
        return false;
    }
    void discard() noexcept
    { shared->read.store (shared->written.load (std::memory_order_acquire), std::memory_order_release); }
    std::uint64_t dropped() const noexcept { return shared->dropped.load(); }
private:
    PreviewAudioStream (const juce::File& f, bool own) : file (f), owner (own),
        mapping (std::make_unique<juce::MemoryMappedFile> (f, juce::MemoryMappedFile::readWrite)) {}
    juce::File file;
    bool owner;
    std::unique_ptr<juce::MemoryMappedFile> mapping;
    Shared* shared = nullptr;
};

class PreviewAudioTap final
{
public:
    // UI only. Replacing ownership uses a fresh ring, so two app processes
    // never race to consume the same stream. Native audio never waits here.
    bool start (const juce::File& directory, const juce::String& client)
    {
        if (stream && ownerClient == client) { enabled.store (true); return true; }
        const auto file = directory.getChildFile ("audio-" + juce::Uuid().toString() + ".bin");
        auto replacement = PreviewAudioStream::create (file);
        if (! replacement) return false;
        { const juce::SpinLock::ScopedLockType guard (lock); stream.swap (replacement); }
        fileName = file.getFileName(); ownerClient = client; enabled.store (true);
        return true;
    }
    // UI only. Release the ring after capture acknowledges stop; never make
    // the audio callback wait. Subsequent service ticks retry a busy ring.
    void stop() noexcept
    {
        enabled.store (false);
        std::unique_ptr<PreviewAudioStream> retired;
        {
            const juce::SpinLock::ScopedTryLockType guard (lock);
            if (! guard.isLocked()) return;
            retired.swap (stream);
        }
        fileName.clear();
    }
    template <typename Sample>
    void capture (const juce::AudioBuffer<Sample>& audio, const juce::MidiBuffer& midi,
                  double rate, int format, juce::AudioPlayHead* playHead) noexcept
    {
        if (! enabled.load (std::memory_order_relaxed)) return;
        const juce::SpinLock::ScopedTryLockType guard (lock);
        if (guard.isLocked() && stream && enabled.load()) stream->push (audio, midi, rate, format, playHead);
    }
    juce::String fileName, ownerClient; // UI-owned metadata
private:
    std::atomic<bool> enabled { false };
    juce::SpinLock lock;
    std::unique_ptr<PreviewAudioStream> stream;
};
