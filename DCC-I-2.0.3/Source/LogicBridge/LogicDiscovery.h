#pragma once
#include <JuceHeader.h>

class DCCILogicDiscovery
{
public:
    virtual ~DCCILogicDiscovery() = default;
    virtual void pump() = 0;
    static std::unique_ptr<DCCILogicDiscovery> create (int localPort, const juce::String& localAddress, std::function<void(bool)> available,
                                                       std::function<void(juce::String)> error);
};
