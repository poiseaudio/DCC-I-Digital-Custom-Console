#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/PluginRegistry.h"
#include "../Source/ConsoleWidgets.h"
#include "ConsoleTestEffect.h"
#include <iostream>
#include <stdexcept>
#include <filesystem>

namespace
{
void check (bool ok, const char* message) { if (! ok) throw std::runtime_error (message); }
void near (float value, float expected, const char* message) { check (std::abs (value - expected) < .0005f, message); }
void pump (int ms = 20) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
void set (DCCIAudioProcessor& processor, const char* name, float value)
{
    for (auto* p : processor.getParameters()) if (p->getName (128) == name)
    {
        auto* parameter = dynamic_cast<juce::RangedAudioParameter*> (p); check (parameter != nullptr, "Missing parameter range");
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value)); pump(); return;
    }
    throw std::runtime_error (name);
}
void layout (DCCIAudioProcessor& processor, int format)
{
    auto buses = processor.getBusesLayout();
    buses.inputBuses.set (0, ChannelFormats::layout (format)); buses.outputBuses.set (0, ChannelFormats::layout (format));
    check (processor.setBusesLayout (buses), "Requested named layout rejected");
    processor.prepareToPlay (48000, 1024);
}
juce::AudioBuffer<float> audio (int count, float multiplier = 1.0f)
{
    juce::AudioBuffer<float> buffer (count, 1024);
    for (int c = 0; c < count; ++c) for (int s = 0; s < 1024; ++s)
        buffer.setSample (c, s, .01f * static_cast<float> (c + 1) * multiplier);
    return buffer;
}
void render (juce::Component& component, const juce::File& file)
{
    juce::Image image (juce::Image::ARGB, component.getWidth(), component.getHeight(), true);
    juce::Graphics g (image); component.paintEntireComponent (g, false);
    check (! file.exists() || file.deleteFile(), "Previous preview cannot be replaced");
    juce::FileOutputStream stream (file); check (stream.openedOk(), "Preview cannot be opened");
    juce::PNGImageFormat png; check (png.writeImageToStream (image, stream), "Preview could not be written");
}
struct AuxiliaryEffect final : juce::AudioPluginInstance
{
    explicit AuxiliaryEffect (bool all = true) : AudioPluginInstance (BusesProperties().withInput ("Main", juce::AudioChannelSet::stereo(), true)
        .withInput ("Required sidechain", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Main", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Required aux", juce::AudioChannelSet::stereo(), true)), supportsSurround (all) {}
    const bool supportsSurround;
    static inline int calls = 0;
    static inline bool changedLayout = false;
    bool isBusesLayoutSupported (const BusesLayout& buses) const override
    {
        return ChannelFormats::identify (buses.getMainInputChannelSet()) >= 0
            && (supportsSurround || buses.getMainInputChannelSet() == juce::AudioChannelSet::stereo())
            && buses.getMainInputChannelSet() == buses.getMainOutputChannelSet()
            && buses.inputBuses[1] == juce::AudioChannelSet::stereo() && buses.outputBuses[1] == juce::AudioChannelSet::stereo();
    }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    { d.name = "Multichannel aux fixture"; d.pluginFormatName = "MultichannelTest"; d.fileOrIdentifier = "Aux"; d.uniqueId = 916; d.numInputChannels = d.numOutputChannels = 4; d.category = supportsSurround ? "" : "StereoOnly"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    using AudioPluginInstance::processBlock;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        ++calls;
        const int n = getMainBusNumInputChannels();
        check (buffer.getNumChannels() == n + 2, "Wrong surround plus auxiliary buffer size");
        for (int c = n; c < n + 2; ++c)
        {
            near (buffer.getMagnitude (c, 0, buffer.getNumSamples()), 0, "Required auxiliary input retained stale signal");
            for (int s = 0; s < buffer.getNumSamples(); ++s) buffer.setSample (c, s, 10.0f);
        }
        for (int c = 0; c < n; ++c) buffer.applyGain (c, 0, buffer.getNumSamples(), .5f);
    }
    const juce::String getName() const override { return "Multichannel aux fixture"; }
    bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {} const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& block) override { const char value = 1; block.append (&value, 1); }
    void setStateInformation (const void*, int) override
    {
        // Reproduce a native preset restoring a different main layout.
        auto buses = getBusesLayout(); buses.inputBuses.set (0, juce::AudioChannelSet::create5point1());
        buses.outputBuses.set (0, juce::AudioChannelSet::create5point1());
        changedLayout = setBusesLayout (buses);
    }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
};
struct AuxiliaryFormat final : juce::AudioPluginFormat
{
    juce::String getName() const override { return "MultichannelTest"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& text) override { return text; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; } bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
    void createPluginInstance (const juce::PluginDescription& d, double, int, PluginCreationCallback cb) override { cb (std::make_unique<AuxiliaryEffect> (d.category != "StereoOnly"), {}); }
};
void load (PluginHost& host, const juce::PluginDescription& description)
{
    bool done = false, success = false; juce::String error;
    host.addPluginAsync (description, [&] (bool ok, const juce::String& message) { done = true; success = ok; error = message; });
    for (int i = 0; ! done && i < 100; ++i) pump (10);
    if (! done || ! success) throw std::runtime_error (("Could not load test effect: " + error).toStdString());
}
void processorMatrix()
{
    const int counts[] { 1, 2, 3, 4, 5, 6, 8, 7, 8, 10, 12, 16 };
    const int wide = static_cast<int> (ChannelFormats::names.size() - 1);
    check (ChannelFormats::layout (wide).getChannelIndexForType (juce::AudioChannelSet::wideLeft) >= 0,
           "9.1.6 must use the Atmos wide-front layout");
    DCCIAudioProcessor p;
    auto bad = p.getBusesLayout(); bad.inputBuses.set (0, juce::AudioChannelSet::mono());
    check (! p.isBusesLayoutSupported (bad), "Asymmetric buses accepted");
    bad.inputBuses.set (0, juce::AudioChannelSet::discreteChannels (16)); bad.outputBuses.set (0, bad.inputBuses[0]);
    check (! p.isBusesLayoutSupported (bad), "Anonymous channels accepted as surround speakers");
    juce::MidiBuffer midi;
    for (int format = 0; format < static_cast<int> (ChannelFormats::names.size()); ++format)
    {
        layout (p, format); check (p.getConsoleState()->numChannels() == counts[format], "Wrong main channel count");
        set (p, "DCC-I Output Trim", -6);
        auto buffer = audio (counts[format]); p.processBlock (buffer, midi);
        for (int c = 0; c < counts[format]; ++c)
            near (buffer.getSample (c, 1023), .01f * static_cast<float> (c + 1) * ConsoleMath::gain (-6), "Fader missed or mixed a speaker");
        set (p, "DCC-I Pan", 1);
        buffer = audio (counts[format]); p.processBlock (buffer, midi);
        const auto& speakers = ChannelFormats::layout (format);
        for (int c = 0; c < counts[format]; ++c)
            near (buffer.getSample (c, 1023), ChannelFormats::balanceSide (speakers.getTypeOfChannel (c)) < 0
                ? 0.0f : .01f * static_cast<float> (c + 1) * ConsoleMath::gain (-6), "Balance altered centre/LFE or missed a paired speaker");
        set (p, "DCC-I Mute", 1); buffer = audio (counts[format]); p.processBlock (buffer, midi);
        for (int c = 0; c < counts[format]; ++c) near (buffer.getSample (c, 1023), 0, "Mute missed a speaker");
        set (p, "DCC-I Mute", 0); set (p, "DCC-I Pan", 0); set (p, "DCC-I Output Trim", 0);
        buffer = audio (counts[format]); for (int s = 0; s < 1024; ++s) buffer.setSample (counts[format] - 1, s, 1.2f);
        p.processBlock (buffer, midi); auto state = p.getConsoleState(); state->tickMeters();
        check (state->inputClip[static_cast<std::size_t> (counts[format] - 1)].load()
            && state->outputClip[static_cast<std::size_t> (counts[format] - 1)].load(), "Clip on last speaker missed");
        near (state->inputLevel[static_cast<std::size_t> (counts[format] - 1)].load(), 1.2f, "Last speaker peak lost");
        state->clearClips(); check (! state->isClipping (true) && ! state->isClipping (false), "Multichannel clip reset failed");
    }
    layout (p, ChannelFormats::stereo); check (p.getConsoleState()->inputLevel[15].load() == 0, "Stale height meter survived layout shrink");
    DCCIAudioProcessor solo;
    layout (p, wide); layout (solo, wide); ChannelRegistry::get().setControl (solo.getChannelId(), ConsoleMath::solo, 1);
    auto buffer = audio (16); p.processBlock (buffer, midi);
    for (int c = 0; c < 16; ++c) near (buffer.getSample (c, 1023), 0, "Independent Solo missed a speaker");
}
void standaloneLayoutChecks()
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    DCCIAudioProcessor standalone;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    for (int i = 0; i < static_cast<int> (ChannelFormats::names.size()); ++i)
    {
        check (standalone.setStandaloneChannelFormat (i), "Standalone selector rejected a requested format");
        standalone.prepareToPlay (48000, 1024);
        check (standalone.getChannelLayoutOfBus (false, 0) == ChannelFormats::layout (i), "Standalone lost speaker identities");
        auto other = standalone.getBusesLayout();
        const auto& fallback = ChannelFormats::layout (i == ChannelFormats::stereo ? 0 : ChannelFormats::stereo);
        other.inputBuses.set (0, fallback); other.outputBuses.set (0, fallback);
        check (! standalone.isBusesLayoutSupported (other), "Audio device could override the selected standalone layout");
    }
    check (! standalone.setStandaloneChannelFormat (99), "Invalid standalone format accepted");
}
void hostedMatrix()
{
    DCCIAudioProcessor p; layout (p, ChannelFormats::stereo);
    auto& host = p.getPluginHost(); host.getFormatManager().addFormat (std::make_unique<AuxiliaryFormat>());
    AuxiliaryEffect temporary; juce::PluginDescription description; temporary.fillInPluginDescription (description); load (host, description);
    juce::MidiBuffer midi;
    for (int format = 0; format < static_cast<int> (ChannelFormats::names.size()); ++format)
    {
        layout (p, format);
        for (int block = 0; block < 2; ++block)
        {
            auto buffer = audio (ChannelFormats::layout (format).size()); const int before = AuxiliaryEffect::calls;
            p.processBlock (buffer, midi); check (AuxiliaryEffect::calls == before + 1, "Hosted effect not processed for requested layout");
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                near (buffer.getSample (c, 1023), .005f * static_cast<float> (c + 1), "Hosted routing mixed main and auxiliary speakers");
        }
        check (host.getPluginPlaybackWarning (0).isEmpty(), "Compatible effect flagged as unavailable");
    }
    const auto saved = host.createState(); bool done = false, ok = false;
    host.pasteEffectsAsync (saved, [&] (bool success, const juce::String&) { done = true; ok = success; });
    for (int i = 0; ! done && i < 100; ++i) pump (10);
    check (done && ok && AuxiliaryEffect::changedLayout, "Preset-layout regression fixture not restored");
    auto buffer = audio (16); p.processBlock (buffer, midi); near (buffer.getSample (15, 1023), .08f, "State restore lost 9.1.6 routing");
}
void uiChecks()
{
    DCCIAudioProcessor p; layout (p, ChannelFormats::stereo);
    p.getPluginHost().getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
    ConsoleTestFixture::GainEffect temporary; juce::PluginDescription description; temporary.fillInPluginDescription (description);
    load (p.getPluginHost(), description);
    p.getPluginHost().getFormatManager().addFormat (std::make_unique<AuxiliaryFormat>());
    AuxiliaryEffect fixed; fixed.fillInPluginDescription (description); description.category = "StereoOnly";
    load (p.getPluginHost(), description);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor()); pump (60);
    juce::GenericAudioProcessorEditor* generic = nullptr; HostedEditorContainer* container = nullptr;
    std::function<void(juce::Component&)> visit = [&] (juce::Component& component)
    {
        if (auto* found = dynamic_cast<juce::GenericAudioProcessorEditor*> (&component); found && ! generic) generic = found;
        if (auto* found = dynamic_cast<HostedEditorContainer*> (&component)) container = found;
        for (auto* child : component.getChildren()) visit (*child);
    };
    visit (*editor); check (generic && container, "Native generic editor is not visible");
    generic->setSize (700, 1500); pump (60);
    juce::Viewport* viewport = nullptr;
    for (auto* c : container->getChildren()) if (auto* v = dynamic_cast<juce::Viewport*> (c)) viewport = v;
    check (viewport && viewport->getViewedComponent()->getHeight() > viewport->getViewHeight(), "Scrollable processing pane missing");
    const auto now = juce::Time::getCurrentTime();
    juce::MouseEvent background (juce::Desktop::getInstance().getMainMouseSource(), { 650, 500 }, {}, 0, 0, 0, 0, 0,
        generic, generic, now, {}, now, 1, false);
    juce::MouseWheelDetails wheel { 0, -.1f, false, false, false };
    container->mouseWheelMove (background, wheel); check (viewport->getViewPositionY() > 0, "Wheel on plugin background did not scroll");
    juce::Slider* slider = nullptr;
    std::function<void(juce::Component&)> findSlider = [&] (juce::Component& component)
    { if (auto* value = dynamic_cast<juce::Slider*> (&component)) slider = value; for (auto* child : component.getChildren()) findSlider (*child); };
    findSlider (*generic); check (slider, "Generic parameter slider missing");
    const int y = viewport->getViewPositionY();
    juce::MouseEvent parameter (juce::Desktop::getInstance().getMainMouseSource(), { 2, 2 }, {}, 0, 0, 0, 0, 0,
        slider, slider, now, {}, now, 1, false);
    container->mouseWheelMove (parameter, wheel); check (viewport->getViewPositionY() == y, "Parameter wheel moved the chain");
    generic->setSize (500, 260);
    layout (p, static_cast<int> (ChannelFormats::names.size() - 1)); pump (240);
    bool linkedStatus = false; int visibleEditors = 0;
    std::function<void(juce::Component&)> inspectAdapted = [&] (juce::Component& component)
    {
        if (auto* label = dynamic_cast<juce::Label*> (&component); label && label->getComponentID() == "effectLayoutWarning")
            linkedStatus = linkedStatus || label->getText().contains ("All channels processed: 9 linked stereo instances");
        if (dynamic_cast<juce::GenericAudioProcessorEditor*> (&component) != nullptr && component.isVisible()) ++visibleEditors;
        for (auto* child : component.getChildren()) inspectAdapted (*child);
    };
    inspectAdapted (*editor);
    check (linkedStatus && visibleEditors == 2, "Adaptation status or visible native interfaces missing");
    check (p.getPluginHost().getNumPlugins() == 2 && p.getPluginHost().getPluginPlaybackWarning (1).isEmpty(), "Stereo-only effect did not adapt after surround switch");
    auto buffer = audio (16, 8); juce::MidiBuffer midi; p.processBlock (buffer, midi); p.getConsoleState()->tickMeters();
    if (const char* output = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
    {
        for (auto* component : editor->getChildren())
            if (component->getComponentID() == "browserToggle")
                if (auto* button = dynamic_cast<juce::Button*> (component); button && button->onClick) button->onClick();
        editor->setSize (1440, 960);
        pump (40);
        const juce::File directory (output); directory.createDirectory();
        render (*editor, directory.getChildFile ("DCC-I-1.0.3-multichannel.png"));
    }
    juce::MemoryBlock project; p.getStateInformation (project);
    DCCIAudioProcessor restored; layout (restored, static_cast<int> (ChannelFormats::names.size() - 1));
    restored.getPluginHost().getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
    restored.getPluginHost().getFormatManager().addFormat (std::make_unique<AuxiliaryFormat>());
    restored.setStateInformation (project.getData(), static_cast<int> (project.getSize()));
    for (int i = 0; i < 100 && (restored.getPluginHost().getNumPlugins() != 2 || restored.getPluginHost().isBusy()); ++i) pump (10);
    check (restored.getPluginHost().getNumPlugins() == 2 && restored.getPluginHost().getPluginPlaybackWarning (1).isEmpty(),
        "Project restore did not adapt a stereo-only effect");
    auto mirror = PluginHost::createShared(); mirror->setMirrorChannelFormat (static_cast<int> (ChannelFormats::names.size() - 1));
    mirror->getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
    mirror->getFormatManager().addFormat (std::make_unique<AuxiliaryFormat>());
    bool done = false, ok = false;
    mirror->synchroniseRemoteState (p.getPluginHost().createState(), [&] (bool value, const juce::String&) { done = true; ok = value; });
    for (int i = 0; ! done && i < 100; ++i) pump (10);
    check (done && ok && mirror->getNumPlugins() == 2 && mirror->getPluginPlaybackWarning (1).isEmpty(),
        "Standalone mirror did not adapt a stereo-only effect");
    layout (p, ChannelFormats::stereo); pump (60);
    check (p.getPluginHost().getPluginPlaybackWarning (1).isEmpty(), "Compatible layout did not resume the retained effect");
    buffer = audio (2); p.processBlock (buffer, midi); near (buffer.getSample (1, 1023), .01f, "Retained effect did not resume stereo processing");
}
void wrapperChecks (const juce::String& path)
{
    juce::VST3PluginFormat format; juce::OwnedArray<juce::PluginDescription> descriptions;
    const auto bundle = juce::File (path).getLinkedTarget().getFullPathName().toStdString();
    format.findAllTypesForFile (descriptions, bundle); check (! descriptions.isEmpty(), "Built VST3 not discovered");
    std::unique_ptr<juce::AudioPluginInstance> instance; bool done = false; juce::String error;
    format.createPluginInstanceAsync (*descriptions[0], 48000, 1024,
        [&] (std::unique_ptr<juce::AudioPluginInstance> value, const juce::String& message) { instance = std::move (value); error = message; done = true; });
    for (int i = 0; ! done && i < 200; ++i) pump (10);
    check (done && instance != nullptr, "Built VST3 could not be loaded");
    juce::MidiBuffer midi;
    for (const auto& set : ChannelFormats::layouts())
    {
        auto buses = instance->getBusesLayout(); buses.inputBuses.set (0, set); buses.outputBuses.set (0, set);
        check (instance->setBusesLayout (buses), "Real VST3 rejected a requested speaker layout");
        instance->setRateAndBufferSizeDetails (48000, 1024); instance->prepareToPlay (48000, 1024);
        auto buffer = audio (set.size()); instance->processBlock (buffer, midi);
        for (int c = 0; c < set.size(); ++c) near (buffer.getSample (c, 1023), .01f * static_cast<float> (c + 1), "Real VST3 reordered or lost a speaker");
        for (auto* parameter : instance->getParameters())
        {
            if (parameter->getName (128) == "DCC-I Output Trim") parameter->setValueNotifyingHost (.75f); // -6 dB in -60..+12.
            if (parameter->getName (128) == "DCC-I Pan") parameter->setValueNotifyingHost (1.0f);
        }
        buffer = audio (set.size()); instance->processBlock (buffer, midi);
        for (int c = 0; c < set.size(); ++c)
            near (buffer.getSample (c, 1023), ChannelFormats::balanceSide (set.getTypeOfChannel (c)) < 0 ? 0.0f
                : .01f * static_cast<float> (c + 1) * ConsoleMath::gain (-6), "VST3 speaker mapping sent balance or gain to the wrong speaker");
        for (auto* parameter : instance->getParameters())
        {
            if (parameter->getName (128) == "DCC-I Output Trim") parameter->setValueNotifyingHost (60.0f / 72.0f);
            if (parameter->getName (128) == "DCC-I Pan") parameter->setValueNotifyingHost (.5f);
        }
        instance->releaseResources();
    }
    instance.reset(); pump (100);
}
}
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-surround-tests", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
   #if JUCE_WINDOWS
    _putenv_s ("DCCI_TEST_ROOT", root.getFullPathName().toRawUTF8());
   #else
    setenv ("DCCI_TEST_ROOT", root.getFullPathName().toRawUTF8(), 1);
   #endif
    try
    {
        processorMatrix(); standaloneLayoutChecks(); hostedMatrix(); uiChecks(); if (argc > 1) wrapperChecks (argv[1]); pump (100);
        root.deleteRecursively(); std::cout << "All 12 layouts: processing, speaker identity, balance, mute/solo, 16-channel metering, aux buses, restore, UI wheel and VST3 wrapper passed.\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; pump (150); root.deleteRecursively(); return 1; }
}
