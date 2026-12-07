#pragma once
#include <JuceHeader.h>
class DCCILogicServer;

namespace DCCIBridgeSetup
{
struct AutomaticInstallResult
{
    bool logicReady = false;
    int liveLibraries = 0;
    juce::String status;
};
juce::File resources();
juce::String installLogic (const juce::File& source, const juce::File& musicDirectory);
juce::String installLive (const juce::File& source, const juce::File& userLibrary);
AutomaticInstallResult installAutomatically (const juce::File& source, const juce::File& musicDirectory,
    const juce::File& defaultLiveLibrary, const juce::File& livePreferences, bool includeLogic);
AutomaticInstallResult installForCurrentUser();
bool logicIsInstalled();
std::shared_ptr<DCCILogicServer> sharedLogicServer();
juce::String openCompanion();
std::unique_ptr<juce::DocumentWindow> createWindow (std::function<void()> close);
}

#if DCCI_TEST_FILES
namespace DCCIBridgeSetup { std::unique_ptr<juce::Component> createPageForTesting(); }
#endif
