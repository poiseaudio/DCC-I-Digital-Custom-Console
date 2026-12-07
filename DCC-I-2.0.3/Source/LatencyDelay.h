#pragma once
#include <JuceHeader.h>

// UI-allocated storage. No allocation or locks in process/capture. This is
// used only for unequal parallel lanes and for a DAW's outer plugin bypass;
// an empty DCC-I adds neither a block delay nor a delay buffer.
class LatencyDelay final
{
public:
    LatencyDelay (int channels, int samples) : history (channels, samples) { history.clear(); }
    int samples() const noexcept { return history.getNumSamples(); }
    int channels() const noexcept { return history.getNumChannels(); }
    template <typename Sample>
    void process (juce::AudioBuffer<Sample>& audio) noexcept
    {
        if (samples() == 0 || audio.getNumChannels() != channels()) return;
        for (int s = 0; s < audio.getNumSamples(); ++s)
        {
            for (int c = 0; c < channels(); ++c)
            {
                const auto input = audio.getSample (c, s);
                audio.setSample (c, s, static_cast<Sample> (history.getSample (c, cursor)));
                history.setSample (c, cursor, static_cast<double> (input));
            }
            if (++cursor == samples()) cursor = 0;
        }
    }
    template <typename Sample>
    void capture (const juce::AudioBuffer<Sample>& audio) noexcept
    {
        if (samples() == 0 || audio.getNumChannels() != channels()) return;
        int offset = 0;
        while (offset < audio.getNumSamples())
        {
            const int count = juce::jmin (samples() - cursor, audio.getNumSamples() - offset);
            for (int c = 0; c < channels(); ++c)
                for (int i = 0; i < count; ++i)
                    history.setSample (c, cursor + i, static_cast<double> (audio.getSample (c, offset + i)));
            cursor = (cursor + count) % samples(); offset += count;
        }
    }
private:
    juce::AudioBuffer<double> history;
    int cursor = 0;
};
