#pragma once
#include <JuceHeader.h>
#include "../Source/ChannelFormats.h"

// Test-only native editor fixture. This effect is not bundled in the product.
namespace ConsoleTestFixture
{
struct GainEffect final : juce::AudioPluginInstance
{
    GainEffect() : AudioPluginInstance (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true).withOutput ("Out", juce::AudioChannelSet::stereo(), true))
    { auto value = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "gain", 1 }, "Gain", juce::NormalisableRange<float> { 0, 2 }, 1, juce::AudioParameterFloatAttributes().withCategory (juce::AudioProcessorParameter::inputGain)); gain = value.get(); addHostedParameter (std::move (value)); }
    juce::AudioParameterFloat* gain = nullptr;
    inline static std::atomic<int> processCalls { 0 }, processChannels { 0 };
    inline static std::atomic<int> editorsCreated { 0 };
    inline static std::atomic<float> inputPeak { 0 };
    inline static std::atomic<double> preparedRate { 0 };
    void fillInPluginDescription (juce::PluginDescription& d) const override { d.name = "Remote Gain"; d.pluginFormatName = "RemoteTest"; d.fileOrIdentifier = "RemoteGain"; d.uniqueId = 314; d.manufacturerName = "DCC-I Tests"; d.numInputChannels = d.numOutputChannels = 2; }
    bool isBusesLayoutSupported (const BusesLayout& layout) const override { return layout.getMainInputChannelSet() == layout.getMainOutputChannelSet() && ChannelFormats::identify (layout.getMainInputChannelSet()) >= 0; }
    void prepareToPlay (double rate, int) override { preparedRate.store (rate); } void releaseResources() override {}
    using AudioPluginInstance::processBlock;
    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override { inputPeak.store (audio.getMagnitude (audio.getNumChannels() - 1, 0, audio.getNumSamples())); processChannels.store (audio.getNumChannels()); ++processCalls; audio.applyGain (gain->get()); }
    const juce::String getName() const override { return "Remote Gain"; }
    bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {} const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& block) override { juce::MemoryOutputStream stream (block, false); stream.writeFloat (gain->get()); }
    void setStateInformation (const void* data, int size) override { if (size >= 4) { juce::MemoryInputStream stream (data, static_cast<std::size_t> (size), false); *gain = stream.readFloat(); } }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { ++editorsCreated; return new juce::GenericAudioProcessorEditor (*this); }
};
struct Format final : juce::AudioPluginFormat
{
    juce::String getName() const override { return "RemoteTest"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& s) override { return s; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; } bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
    void createPluginInstance (const juce::PluginDescription&, double, int, PluginCreationCallback cb) override { cb (std::make_unique<GainEffect>(), {}); }
};
}
