#pragma once
#include "../Source/PluginProcessor.h"
#include "../Source/PluginRegistry.h"
#include <stdexcept>

namespace ReaperTestFixture
{
inline auto directory()
{ return ReaperRuntime::pathFromUtf8 (DCCIFiles::supportDirectory().getChildFile ("ReaperBridge").getFullPathName().toStdString()); }
inline std::string token (DCCIAudioProcessor& processor)
{
    for (auto* parameter : processor.getParameters())
    {
        const auto name = parameter->getName (128);
        if (name.startsWith (ReaperRuntime::parameterPrefix)) return name.substring (juce::String (ReaperRuntime::parameterPrefix).length()).toStdString();
    }
    throw std::runtime_error ("Runtime identity parameter missing");
}
inline void publish (DCCIAudioProcessor& processor, ReaperRuntime::Status status)
{
    status.heartbeat = ReaperRuntime::now();
    if (! ReaperRuntime::write (ReaperRuntime::file (directory(), token (processor), true), status))
        throw std::runtime_error ("Runtime status write failed");
}
inline ReaperRuntime::Request request (DCCIAudioProcessor& processor)
{
    ReaperRuntime::Request value;
    if (! ReaperRuntime::read (ReaperRuntime::file (directory(), token (processor), false), value))
        throw std::runtime_error ("Runtime request read failed");
    return value;
}
}
