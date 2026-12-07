#pragma once
#include <functional>
#include <JuceHeader.h>
// Only the standalone target supplies these callbacks. The VST3/AU shared
// processor never creates a second device manager or opens an audio device.
struct StandaloneServices
{
    inline static std::function<void()> audioSettings, saveSession, loadSession;
    inline static std::function<void()> dawLinks;
    inline static std::function<void(bool)> inputMonitoring;
    inline static std::function<bool()> isMonitoring;
    inline static std::function<juce::String(int)> setChannelFormat;
};
