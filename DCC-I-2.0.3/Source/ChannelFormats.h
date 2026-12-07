#pragma once
#include <JuceHeader.h>
#include <array>

// Named speaker sets are shared by DAW negotiation, the hosted chain, meters
// and the standalone selector. Do not infer surround layouts from a count.
namespace ChannelFormats
{
inline constexpr int maximumChannels = 16;
inline constexpr int stereo = 1;
inline constexpr std::array<const char*, 12> names {
    "Mono", "Stereo", "LCR", "Quad", "5.0", "5.1", "5.1.2",
    "7.0", "7.1", "7.1.2", "7.1.4", "9.1.6"
};
inline const std::array<juce::AudioChannelSet, names.size()>& layouts()
{
    static const std::array<juce::AudioChannelSet, names.size()> sets {
        juce::AudioChannelSet::mono(), juce::AudioChannelSet::stereo(),
        juce::AudioChannelSet::createLCR(), juce::AudioChannelSet::quadraphonic(),
        juce::AudioChannelSet::create5point0(), juce::AudioChannelSet::create5point1(),
        juce::AudioChannelSet::create5point1point2(), juce::AudioChannelSet::create7point0(),
        juce::AudioChannelSet::create7point1(), juce::AudioChannelSet::create7point1point2(),
        juce::AudioChannelSet::create7point1point4(), juce::AudioChannelSet::create9point1point6()
    };
    return sets;
}
inline bool valid (int id) noexcept { return juce::isPositiveAndBelow (id, names.size()); }
inline const juce::AudioChannelSet& layout (int id) { return layouts()[static_cast<std::size_t> (valid (id) ? id : stereo)]; }
inline int identify (const juce::AudioChannelSet& set)
{
    for (std::size_t i = 0; i < layouts().size(); ++i) if (layouts()[i] == set) return static_cast<int> (i);
    return -1;
}
inline const char* name (int id) noexcept { return names[static_cast<std::size_t> (valid (id) ? id : stereo)]; }
// A balance control attenuates speaker pairs without routing audio between
// them. Mono, centre and LFE retain unity; this is not an object panner.
inline int balanceSide (juce::AudioChannelSet::ChannelType type) noexcept
{
    using Set = juce::AudioChannelSet;
    constexpr std::array left { Set::left, Set::leftSurround, Set::leftSurroundSide,
        Set::leftSurroundRear, Set::wideLeft, Set::topFrontLeft, Set::topSideLeft, Set::topRearLeft };
    constexpr std::array right { Set::right, Set::rightSurround, Set::rightSurroundSide,
        Set::rightSurroundRear, Set::wideRight, Set::topFrontRight, Set::topSideRight, Set::topRearRight };
    for (auto channel : left) if (channel == type) return -1;
    for (auto channel : right) if (channel == type) return 1;
    return 0;
}
inline juce::String channelOrder (int id)
{
    juce::String text;
    const auto& set = layout (id);
    for (int i = 0; i < set.size(); ++i)
    {
        if (i != 0) text += ", ";
        text += juce::String (i + 1) + "=" + juce::AudioChannelSet::getAbbreviatedChannelTypeName (set.getTypeOfChannel (i));
    }
    return text;
}
}
