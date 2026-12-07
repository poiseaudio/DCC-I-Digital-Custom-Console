#pragma once
#include "LogicRuntime.h"
#include "../ConsoleState.h"

// One lightweight endpoint per AU instance. These files are transient IPC,
// deliberately excluded from project state, automation and Undo history.
enum class DCCIBridgeHost { logic, live };
class DCCINativeBridgeClient final
{
public:
    DCCINativeBridgeClient (DCCIBridgeHost, juce::String token, std::uint64_t channel, std::shared_ptr<ConsoleState>);
    ~DCCINativeBridgeClient();
    void poll();
    void setName (const juce::String&);
    void setLinked();
    void change (unsigned control, float value);
    void gesture (unsigned control, bool beginning);
    void focus();
    DCCIBridgeHost host() const noexcept { return bridgeHost; }
private:
    void publish();
    const juce::String token;
    const DCCIBridgeHost bridgeHost;
    const std::uint64_t channelId;
    const juce::File directory;
    std::shared_ptr<ConsoleState> state;
    DCCILogic::Request request;
    juce::String name;
    std::uint64_t lastLease = 0, lastControl = 0;
};
