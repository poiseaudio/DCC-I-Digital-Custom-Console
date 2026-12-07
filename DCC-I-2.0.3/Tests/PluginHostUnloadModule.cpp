#include "../Source/PluginHost.h"

namespace
{
std::unique_ptr<juce::ScopedJuceInitialiser_GUI> gui;
std::shared_ptr<PluginHost> host;
std::atomic<int> destroyed { 0 };

class Effect final : public juce::AudioPluginInstance
{
public:
    Effect() : AudioPluginInstance (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true)
                                                    .withOutput ("Out", juce::AudioChannelSet::stereo(), true)) {}
    ~Effect() override { juce::MessageManager::callSync ([] { ++destroyed; }); }
    const juce::String getName() const override { return "Unload probe"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    { d.name = getName(); d.pluginFormatName = "UnloadProbe"; d.fileOrIdentifier = d.name; d.uniqueId = 1; }
    bool isBusesLayoutSupported (const BusesLayout& buses) const override
    { return buses.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && buses.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void prepareToPlay (double, int) override {}
    void releaseResources() override { juce::MessageManager::callSync ([] {}); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
};

struct Format final : juce::AudioPluginFormat
{
    juce::String getName() const override { return "UnloadProbe"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& name) override { return name; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; }
    bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
    void createPluginInstance (const juce::PluginDescription&, double, int, PluginCreationCallback callback) override
    { callback (std::make_unique<Effect>(), {}); }
};
}

#if JUCE_WINDOWS
 #define DCCI_PROBE_EXPORT __declspec(dllexport)
#else
 #define DCCI_PROBE_EXPORT __attribute__((visibility("default")))
#endif

extern "C" DCCI_PROBE_EXPORT int dcciUnloadProbeCreate()
{
    gui = std::make_unique<juce::ScopedJuceInitialiser_GUI>();
    host = PluginHost::createShared();
    host->getFormatManager().addFormat (std::make_unique<Format>());
    host->prepareToPlay (48000, 64, ChannelFormats::layout (11));
    for (int i = 0; i < 2; ++i)
    {
        juce::PluginDescription d;
        d.name = d.fileOrIdentifier = "Unload probe"; d.pluginFormatName = "UnloadProbe"; d.uniqueId = 1;
        bool loaded = false;
        host->addPluginAsync (d, [&] (bool ok, const auto&) { loaded = ok; });
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
        while (! loaded && juce::Time::getMillisecondCounterHiRes() < deadline)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
        if (! loaded) return 0;
        if (i == 0) host->removePluginById (host->getPluginId (0));
    }
    return 1;
}

extern "C" DCCI_PROBE_EXPORT void dcciUnloadProbeRelease()
{
    host->shutdown();
    host.reset();
}

extern "C" DCCI_PROBE_EXPORT int dcciUnloadProbeDrain()
{
    // Simulate the outer wrapper dropping its GUI owner before deferred work.
    // PluginHost must keep the module's dispatcher alive across that gap.
    gui.reset();
    if (juce::MessageManager::getInstanceWithoutCreating() == nullptr) return -1;
    // As with any JUCE dispatch loop, its caller owns GUI infrastructure for
    // the duration of dispatch. Release that owner after leaving the loop.
    juce::ScopedJuceInitialiser_GUI dispatchLifetime;
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
    while (destroyed.load() != 18 && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
    return destroyed.load();
}
