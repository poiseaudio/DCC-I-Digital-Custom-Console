#pragma once
#include "LogicRuntime.h"
#include "LogicDiscovery.h"
#include <map>

// Shared by the standalone app and its setup page, never by a DAW processor.
// Opening --daw-links skips audio-device setup and hosted-effect loading.
class DCCILogicServer final : private juce::Timer
{
public:
    explicit DCCILogicServer (int localPort = DCCILogic::receivePort, bool discover = true);
    ~DCCILogicServer() override;
    bool start();
    void stop();
    void refresh();
    void setLogicPort (int);
    int getLogicPort() const noexcept { return configuredLogicPort; }
    juce::String status() const;
    int boundPort() const noexcept { return socket ? socket->getBoundPort() : 0; }
   #if DCCI_TEST_FILES
    void connectForTesting (int port);
    void tickForTesting() { timerCallback(); }
   #endif
private:
    struct Endpoint
    {
        juce::File infoFile;
        juce::String name;
        DCCILogic::Request request;
        std::uint64_t acknowledged = 0, lastWrite = 0, identity = 0;
        DCCILogic::Status lastStatus;
        int heldTrack = 0;
        unsigned gestures = 0;
    };
    void timerCallback() override;
    void connect (int port);
    void receive();
    void scanEndpoints (std::uint64_t now);
    void processEndpoints (std::uint64_t now);
    bool send (const std::string& path, float value);
    void release (Endpoint&);
    void updateGestures (Endpoint&, int track, unsigned gestures);
    std::string stripPath (int track, const char* field) const;
    std::unique_ptr<juce::DatagramSocket> socket;
    const int requestedPort;
    const bool automaticDiscovery;
    int logicPort = 0;
    int configuredLogicPort = 7000;
    juce::String localAddress;
    bool receivedFeedback = false;
    bool running = false;
    juce::InterProcessLock ownerLock { "audio.poise.dcci.logic-link" };
    bool ownsLock = false;
    juce::String error;
    const juce::File directory = DCCILogic::runtimeDirectory();
    DCCILogic::Model model;
    std::unique_ptr<DCCILogicDiscovery> discovery;
    std::map<juce::String, Endpoint> endpoints;
    std::uint64_t connection = 0, observedModel = 0, lastScan = 0, nextRequestPoll = 0, restoreBankAt = 0, lastProbe = 0, addressCheck = 0;
    int connectedChannels = 0;
};
