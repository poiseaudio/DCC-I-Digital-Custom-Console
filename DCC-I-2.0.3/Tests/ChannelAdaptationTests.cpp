#include "../Source/PluginHost.h"
#include "../Source/PluginRegistry.h"
#include <iostream>
#include <stdexcept>
#include <thread>

namespace
{
void check (bool value, const char* message) { if (! value) throw std::runtime_error (message); }
void near (float value, float expected, const char* message)
{ check (std::abs (value - expected) < 0.0001f, message); }
void pump (int ms = 70) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
struct Effect final : juce::AudioPluginInstance
{
    explicit Effect (bool monoOnly) : AudioPluginInstance (BusesProperties()
        .withInput ("In", monoOnly ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo(), true)
        .withInput ("Required sidechain", juce::AudioChannelSet::mono(), true)
        .withOutput ("Out", monoOnly ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo(), true)), mono (monoOnly)
    {
        auto parameter = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "gain", 1 }, "Gain", 0, 2, 1);
        gain = parameter.get(); addHostedParameter (std::move (parameter)); ++alive;
    }
    ~Effect() override { check (! active, "Replica destroyed without releasing resources"); --alive; }
    static inline int alive = 0, calls = 0, getters = 0, setters = 0;
    static inline bool crossfeed = false, forbidState = false, expectMidi = false;
    juce::AudioParameterFloat* gain;
    bool mono, active = false;
    float privateGain = .5f;
    bool isBusesLayoutSupported (const BusesLayout& b) const override
    {
        const auto wanted = mono ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        return b.getMainInputChannelSet() == wanted && b.getMainOutputChannelSet() == wanted
            && b.inputBuses.size() == 2 && b.inputBuses[1] == juce::AudioChannelSet::mono();
    }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    { d.name = mono ? "Mono adaptation fixture" : "Stereo adaptation fixture"; d.pluginFormatName = "AdaptationTest";
      d.fileOrIdentifier = mono ? "Mono" : "Stereo"; d.uniqueId = mono ? 1 : 2; }
    void prepareToPlay (double, int) override { active = true; }
    void releaseResources() override { active = false; }
    using AudioPluginInstance::processBlock;
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override
    {
        check (active, "Unprepared replica processed"); ++calls;
        if (expectMidi) check (midi.getNumEvents() == 1, "A previous lane consumed another lane's MIDI input");
        const int main = mono ? 1 : 2;
        check (b.getNumChannels() == main + 1, "Required auxiliary buffer missing");
        near (b.getMagnitude (main, 0, b.getNumSamples()), 0, "Auxiliary input was not silent");
        for (int s = 0; s < b.getNumSamples(); ++s)
        {
            const float left = b.getSample (0, s), right = mono ? 0 : b.getSample (1, s);
            b.setSample (0, s, (left + (crossfeed ? right * .25f : 0)) * gain->get() * privateGain);
            if (! mono) b.setSample (1, s, (right + (crossfeed ? left * .25f : 0)) * gain->get() * privateGain);
            b.setSample (main, s, 99); // Discard required sidechain output storage.
        }
        midi.clear(); // Every lane must receive the original input independently.
    }
    const juce::String getName() const override { return mono ? "Mono adaptation fixture" : "Stereo adaptation fixture"; }
    bool acceptsMidi() const override { return true; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {} const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& block) override
    { check (! forbidState, "Native getter during audio or history replay"); ++getters;
      juce::MemoryOutputStream stream (block, false); stream.writeFloat (privateGain); stream.writeFloat (gain->get()); }
    void setStateInformation (const void* data, int size) override
    { check (! forbidState, "Native setter during audio or history replay"); ++setters;
      if (size >= 8) { juce::MemoryInputStream stream (data, static_cast<std::size_t> (size), false); privateGain = stream.readFloat(); *gain = stream.readFloat(); } }
    bool hasEditor() const override { return false; } juce::AudioProcessorEditor* createEditor() override { return nullptr; }
};
struct Format final : juce::AudioPluginFormat
{
    Effect* primary = nullptr;
    bool failCopies = false;
    int made = 0;
    juce::String getName() const override { return "AdaptationTest"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& text) override { return text; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; } bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
    void createPluginInstance (const juce::PluginDescription& d, double, int, PluginCreationCallback callback) override
    {
        if (failCopies && made != 0) { callback (nullptr, "Injected copy failure"); return; }
        auto effect = std::make_unique<Effect> (d.fileOrIdentifier == "Mono");
        if (made++ == 0) primary = effect.get(); callback (std::move (effect), {});
    }
};
Format& format (PluginHost& host)
{ auto owned = std::make_unique<Format>(); auto* result = owned.get(); host.getFormatManager().addFormat (std::move (owned)); return *result; }
void load (PluginHost& host, bool mono)
{
    Effect temporary (mono); const auto description = temporary.getPluginDescription();
    bool done = false, ok = false; juce::String error;
    host.addPluginAsync (description, [&] (bool value, const juce::String& text) { done = true; ok = value; error = text; });
    for (int i = 0; ! done && i < 100; ++i) pump (10);
    if (! done || ! ok) throw std::runtime_error (("Load failed: " + error).toStdString());
}
juce::AudioBuffer<float> audio (int channels)
{ juce::AudioBuffer<float> result (channels, 32); for (int c = 0; c < channels; ++c) for (int s = 0; s < 32; ++s) result.setSample (c, s, .1f * (c + 1)); return result; }
void verify (PluginHost& host, float gain)
{
    auto buffer = audio (ChannelFormats::layout (host.getChannelFormat()).size());
    juce::MidiBuffer midi; midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    Effect::forbidState = true; Effect::expectMidi = true; host.processBlock (buffer, midi, nullptr); Effect::expectMidi = false; Effect::forbidState = false;
    for (int c = 0; c < buffer.getNumChannels(); ++c) near (buffer.getSample (c, 31), .1f * (c + 1) * gain, "Not every speaker received identical settings");
}
void matrix (bool mono)
{
    auto host = PluginHost::createShared(); auto& factory = format (*host);
    host->prepareToPlay (48000, 64, ChannelFormats::layout (11)); load (*host, mono);
    check (host->getNumPlugins() == 1, "Copies appeared as separate effects");
    check (factory.made == (mono ? 16 : 9), "Wrong speaker-aware replica count for 9.1.6");
    check (host->getPluginPlaybackWarning (0).isEmpty(), "Supported adaptation marked unavailable");
    for (const auto& layout : ChannelFormats::layouts())
    { host->prepareToPlay (48000, 64, layout); verify (*host, .5f); }
    host->prepareToPlay (48000, 64, ChannelFormats::layout (11));
    const int copiesBeforeGesture = factory.made;
    factory.primary->gain->beginChangeGesture(); factory.primary->gain->setValueNotifyingHost (.125f);
    pump(); verify (*host, .125f); factory.primary->gain->endChangeGesture(); pump();
    bool done = false, ok = false;
    Effect::forbidState = true;
    host->undoAsync ([&] (bool value, const juce::String&) { done = true; ok = value; });
    for (int i = 0; ! done && i < 100; ++i) pump (5);
    check (done && ok, "Linked parameter undo failed"); Effect::forbidState = false; pump(); verify (*host, .5f);
    host->redoAsync(); pump(); verify (*host, .125f);
    check (factory.made == copiesBeforeGesture, "Parameter edits or history reset live DSP instances/tails");
    factory.primary->privateGain = .8f;
    factory.primary->updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
    pump(); verify (*host, .2f);
    juce::String error; const auto clipboard = host->copyPluginSettings (host->getPluginId (0), error);
    check (clipboard.isValid(), "Copy settings failed on adapted effect");
    auto destination = PluginHost::createShared(); format (*destination);
    destination->prepareToPlay (44100, 64, ChannelFormats::layout (11)); load (*destination, mono);
    done = false; ok = false;
    destination->pastePluginSettingsAsync (destination->getPluginId (0), clipboard,
        [&] (bool value, const juce::String&) { done = true; ok = value; });
    for (int i = 0; ! done && i < 100; ++i) pump (10);
    check (done && ok, "Private preset paste failed on multichannel copies"); verify (*destination, .2f);
    destination->undoAsync(); pump(); verify (*destination, .5f);
    destination->redoAsync(); pump(); verify (*destination, .2f);
    auto restored = PluginHost::createShared(); format (*restored);
    restored->prepareToPlay (48000, 64, ChannelFormats::layout (11)); restored->restoreStateAsync (destination->createState());
    for (int i = 0; i < 100 && (restored->getNumPlugins() != 1 || restored->isBusy()); ++i) pump (10);
    check (restored->getNumPlugins() == 1, "Project restore lost adapted effect"); verify (*restored, .2f);
    destination->setPluginBypassedById (destination->getPluginId (0), true); verify (*destination, 1);
    destination->setPluginBypassedById (destination->getPluginId (0), false); verify (*destination, .2f);
    const int gettersBeforeSave = Effect::getters;
    juce::ValueTree workerSaved;
    Effect::forbidState = true;
    std::thread saveWorker ([&] { workerSaved = host->createState(); }); saveWorker.join();
    Effect::forbidState = false;
    check (workerSaved.getNumChildren() == 1 && Effect::getters == gettersBeforeSave,
        "Adapted DAW worker save entered native instance state");
    std::thread worker ([&] { host->prepareToPlay (96000, 64, ChannelFormats::layout (5)); }); worker.join(); pump(); verify (*host, .2f);
    restored->shutdown(); destination->shutdown(); host->shutdown(); pump();
}
void isolation()
{
    auto host = PluginHost::createShared(); format (*host);
    host->prepareToPlay (48000, 64, juce::AudioChannelSet::create5point1()); load (*host, false);
    Effect::crossfeed = true; auto buffer = audio (6); juce::MidiBuffer midi; host->processBlock (buffer, midi, nullptr);
    // JUCE 5.1 is L, R, C, LFE, Ls, Rs. Centre/LFE are separate
    // dual-mono lanes, not a coupled stereo pair.
    near (buffer.getSample (0, 0), (.1f + .2f * .25f) * .5f, "Front pair not coupled");
    near (buffer.getSample (2, 0), .3f * 1.25f * .5f, "Centre leaked from another speaker");
    near (buffer.getSample (3, 0), .4f * 1.25f * .5f, "LFE leaked from centre");
    Effect::crossfeed = false; host->shutdown(); pump();
    auto failed = PluginHost::createShared(); auto& factory = format (*failed); factory.failCopies = true;
    failed->prepareToPlay (48000, 64, ChannelFormats::layout (11));
    Effect temporary (false); bool done = false, ok = true;
    failed->addPluginAsync (temporary.getPluginDescription(), [&] (bool value, const juce::String&) { done = true; ok = value; });
    for (int i = 0; ! done && i < 100; ++i) pump (10);
    check (done && ! ok && failed->getNumPlugins() == 0, "Partial failed replica bank was committed");
    failed->shutdown(); pump();
}
}
int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-adaptation-tests", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
    try { matrix (false); matrix (true); isolation();
        // Native release/destruction yields between queue steps. Observe its
        // completion, rather than assuming every step fits in one 70 ms pump.
        const auto cleanupDeadline = juce::Time::getMillisecondCounterHiRes() + 4000.0;
        while (Effect::alive != 0 && juce::Time::getMillisecondCounterHiRes() < cleanupDeadline) pump (5);
        check (Effect::alive == 0, "Native replicas leaked after shutdown");
        root.deleteRecursively(); std::cout << "All 12 layouts: stereo/mono adaptation, speaker isolation, required aux silence, linked controls, presets, copy/paste, undo/redo, save/restore, bypass, worker prepare, failure rollback and cleanup passed.\n"; return 0; }
    catch (const std::exception& error) { Effect::forbidState = false; std::cerr << error.what() << '\n'; root.deleteRecursively(); return 1; }
}
