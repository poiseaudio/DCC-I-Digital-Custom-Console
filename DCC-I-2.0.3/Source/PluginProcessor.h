#pragma once

#include <JuceHeader.h>
#include "PluginHost.h"
#include "ChannelRegistry.h"
#include "ReaperRuntime.h"
class ConsoleLinkService;
class DCCINativeBridgeClient;
enum class DCCIBridgeHost;

class DCCIAudioProcessor final : public juce::AudioProcessor,
                                        private juce::ChangeListener,
                                        private juce::AudioProcessorParameter::Listener,
                                        private juce::AsyncUpdater,
                                        private juce::Timer
{
public:
    DCCIAudioProcessor();
    ~DCCIAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout&) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    void updateTrackProperties (const TrackProperties&) override;

    std::shared_ptr<ConsoleState> getConsoleState() const noexcept { return console; }
    std::shared_ptr<ConsoleLinkService> getLinkService() const noexcept { return linkService; }
    PluginHost& getPluginHost() noexcept { return *pluginHost; }
    std::shared_ptr<PluginHost> getSharedPluginHost() const noexcept { return pluginHost; }
    std::uint64_t getChannelId() const noexcept { return channelId; }
    // Used by the standalone device owner while playback is stopped.
    bool setStandaloneChannelFormat (int);
    juce::Point<int> getLastEditorSize() const noexcept;
    void rememberEditorSize (int width, int height) noexcept;
    void notifyEditorSizeChanged();
    bool isLogicHost() const;
    bool isLiveHost() const;
   #if DCCI_TEST_FILES
    void useLogicBridgeForTesting();
    void useLiveBridgeForTesting();
   #endif

private:
    std::uint64_t observedAutomationNames = 0;
    class StateChangeListener;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void parameterValueChanged (int, float) override;
    void parameterGestureChanged (int, bool) override {}
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void syncConsoleParameters();
    template <typename Sample> void processAudio (juce::AudioBuffer<Sample>&, juce::MidiBuffer&);
    void changeConsoleControl (unsigned, float);
    void changeConsoleLink (bool);
    void sendBridgeRequest (unsigned);
    void pollBridge();
    void selectNativeBridge (DCCIBridgeHost);
    std::unique_ptr<DCCINativeBridgeClient> nativeBridge;
    std::shared_ptr<ConsoleState> console = std::make_shared<ConsoleState>();
    std::shared_ptr<ConsoleLinkService> linkService;
    juce::AudioParameterFloat *outputParameter = nullptr, *panParameter = nullptr;
    juce::AudioParameterBool *soloParameter = nullptr, *muteParameter = nullptr, *linkParameter = nullptr;
    juce::AudioParameterFloat *dawVolume = nullptr, *dawPan = nullptr, *dawSolo = nullptr, *dawMute = nullptr;
    juce::AudioParameterFloat *bridgeHeartbeat = nullptr, *bridgeRequestMask = nullptr, *bridgeRequestSequence = nullptr;
    juce::AudioParameterFloat *bridgeProject = nullptr;
    std::vector<juce::AudioProcessorParameter*> listenedParameters;
    std::atomic<unsigned> pendingBridgeMask { 0 };
    std::atomic<bool> pendingParameterSync { false };
    std::shared_ptr<StateChangeListener> stateChangeListener;
    const juce::String runtimeToken = juce::Uuid().toString();
    ReaperRuntime::Path runtimeDirectory;
    ReaperRuntime::Request bridgeRequest;
    bool bridgeRequestPending = false;
    std::uint64_t lastBridgeLease = 0;
    std::array<juce::SmoothedValue<float>, ChannelFormats::maximumChannels> outputSmoothers;
    std::array<int, ChannelFormats::maximumChannels> balanceSides {};
    std::atomic<int> standaloneFormat { -1 };
    int savedGroup = 0;
    unsigned savedLinks = 0;
    std::uint64_t observedConsoleRevision = 0;
    std::shared_ptr<PluginHost> pluginHost;
    juce::AudioParameterFloat* reaperTrackIndex = nullptr; // owned by AudioProcessor
    std::uint64_t channelId = 0;
    std::uint64_t observedHostStateRevision = 0;
    juce::String savedName, savedBank;
    double savedOrder = 0.0;
    bool savedManualOrder = false;
    // One atomic pair: worker-thread session saves never need a UI lock.
    std::atomic<std::uint64_t> editorSize { (std::uint64_t (1440) << 32) | 820 };
    std::atomic<std::uint64_t> exportedEditorSize { (std::uint64_t (1440) << 32) | 820 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DCCIAudioProcessor)
};
