#include "../Source/PreviewAudioStream.h"
#include <iostream>
#include <stdexcept>
void check (bool ok, const char* message) { if (! ok) throw std::runtime_error (message); }
int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-preview-test", ""); root.createDirectory();
    try
    {
        auto file = root.getChildFile ("preview.bin");
        auto producer = PreviewAudioStream::create (file), consumer = PreviewAudioStream::open (file);
        check (producer && consumer, "Shared memory creation/open failed");
        const auto format = ChannelFormats::identify (juce::AudioChannelSet::create9point1point6());
        juce::AudioBuffer<double> input (16, 2049); juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, .8f), 1027);
        for (int c = 0; c < 16; ++c) for (int s = 0; s < 2049; ++s) input.setSample (c, s, c * .1 + s * .0001);
        producer->push (input, midi, 96000, format, nullptr);
        auto packet = std::make_unique<PreviewAudioStream::Packet>();
        for (int offset : { 0, 1024, 2048 })
        {
            check (consumer->pop (*packet), "Split audio packet missing");
            auto m = packet->metadata;
            check (m.rate == 96000 && m.channels == 16 && m.midiOffset == offset && m.samples == juce::jmin (1024, 2049-offset), "Packet metadata incorrect");
            check (std::abs (packet->audio[15][0] - static_cast<float> (input.getSample (15, offset))) < .000001f, "Last channel lost or double conversion incorrect");
            juce::MidiBuffer raw, sliced; raw.data.resize (m.midiBytes); std::memcpy (raw.data.begin(), packet->midi, m.midiBytes);
            sliced.addEvents (raw, m.midiOffset, m.samples, -m.midiOffset);
            check (sliced.getNumEvents() == (offset == 1024 ? 1 : 0), "Split block MIDI repeated/lost");
            if (offset == 1024) check ((*sliced.begin()).samplePosition == 3, "MIDI offset wrong");
        }
        check (! consumer->pop (*packet), "Unexpected extra packet");
        juce::AudioBuffer<float> block (16, 64); block.clear();
        for (int n = 0; n < 30; ++n) producer->push (block, {}, 48000, format, nullptr);
        check (producer->dropped() == 14, "Full preview queue did not drop without blocking");
        consumer->discard(); check (! consumer->pop (*packet), "Discard left stale audio");
        producer->push (block, {}, 48000, format, nullptr); check (consumer->pop (*packet), "Queue did not recover after overflow");
        PreviewAudioTap tap; check (tap.start (root, "first"), "Tap start failed");
        const auto first = tap.fileName; tap.start (root, "first"); check (tap.fileName == first, "Same client unnecessarily replaced stream");
        auto old = PreviewAudioStream::open (root.getChildFile (first));
        tap.start (root, "second"); check (tap.fileName != first, "Different client shared a consumer cursor");
        auto next = PreviewAudioStream::open (root.getChildFile (tap.fileName));
        tap.capture (block, {}, 48000, format, nullptr); check (next->pop (*packet) && ! old->pop (*packet), "Ownership replacement sent audio to old app");
        const auto retiredFile = tap.fileName;
        tap.stop(); tap.capture (block, {}, 48000, format, nullptr); check (! next->pop (*packet), "Stopped tap still sends audio");
        check (tap.fileName.isEmpty(), "Stopped tap retained its published memory ring");
        next.reset();
        check (tap.start (root, "second") && tap.fileName != retiredFile, "Reselecting a track reused stale analyzer audio");
        auto restarted = PreviewAudioStream::open (root.getChildFile (tap.fileName));
        tap.capture (block, {}, 48000, format, nullptr); check (restarted && restarted->pop (*packet), "Released preview ring could not restart");
        tap.stop();
        check (input.getSample (15, 2048) == 1.5 + 2048*.0001, "Preview modified source audio");
        std::cout << "Preview transport passed: 16 channels, double input, block splitting, MIDI, rates, bounded overflow, recovery, ownership and stop.\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; root.deleteRecursively(); return 1; }
    root.deleteRecursively(); return 0;
}
