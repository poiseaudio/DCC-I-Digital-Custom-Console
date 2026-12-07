#include "../Source/PluginHost.h"
#include "../Source/HostedEditorContainer.h"
#include "../Source/LinkControlsUI.h"
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/PluginBrowser.h"
#include "../Source/PluginRegistry.h"
#include "../Source/PluginCacheLock.h"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <functional>
#include <chrono>

namespace
{
void check (bool condition, const char* reason)
{
    if (! condition) { std::cerr << "FAIL: " << reason << '\n'; std::exit (1); }
}
void pump (int milliseconds = 70)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds);
}
void renderFeaturePreview (juce::Component& component, const char* name)
{
    const auto* path = std::getenv ("DCCI_TEST_PREVIEW_DIR");
    if (! path) return;
    const auto folder = juce::File (path); folder.createDirectory();
    juce::Image image (juce::Image::ARGB, component.getWidth(), component.getHeight(), true);
    juce::Graphics graphics (image); component.paintEntireComponent (graphics, true);
    auto stream = folder.getChildFile (name).createOutputStream();
    check (stream && stream->setPosition (0) && stream->truncate().wasOk(), "Feature preview output is writable");
    check (juce::PNGImageFormat().writeImageToStream (image, *stream), "Feature preview rendered");
}
template <typename Predicate> void waitFor (Predicate predicate)
{
    const auto end = juce::Time::getMillisecondCounterHiRes() + 4000.0;
    while (! predicate() && juce::Time::getMillisecondCounterHiRes() < end) pump (5);
    check (predicate(), "Asynchronous operation finished");
}

struct Gain final : juce::HostedAudioProcessorParameter
{
    std::atomic<float> value { 0.5f };
    juce::String key { "gain" };
    float getValue() const override { return value.load(); }
    void setValue (float v) override
    {
        if (rejectValue >= 0 && std::abs (v - rejectValue) < 0.0001f)
            throw std::runtime_error ("Test plugin rejected control");
        if (onSet) onSet();
        value.store (v);
    }
    static inline float rejectValue = -1;
    std::function<void()> onSet;
    float getDefaultValue() const override { return 0.5f; }
    juce::String getName (int) const override { return key == "tone" ? "Tone" : "Gain"; }
    juce::String getLabel() const override { return {}; }
    juce::String getText (float v, int) const override { return juce::String (v); }
    float getValueForText (const juce::String& text) const override { return text.getFloatValue(); }
    juce::String getParameterID() const override { return key; }
};

class TestEffect final : public juce::AudioPluginInstance
{
public:
    static BusesProperties makeBuses (const juce::PluginDescription& d)
    {
        const auto main = d.category == "MonoOnly" ? juce::AudioChannelSet::mono()
                        : d.category == "SurroundDefault" ? juce::AudioChannelSet::create5point1()
                        : juce::AudioChannelSet::stereo();
        auto buses = BusesProperties().withInput ("In", main, true).withOutput ("Out", main, true);
        if (d.category.contains ("Sidechain"))
            buses = buses.withInput ("Sidechain", juce::AudioChannelSet::stereo(), true);
        if (d.category == "AuxOutputs")
            buses = buses.withOutput ("Aux", juce::AudioChannelSet::stereo(), true);
        return buses;
    }
    explicit TestEffect (juce::PluginDescription d)
        : AudioPluginInstance (makeBuses (d)),
          description (std::move (d))
    {
        auto parameter = std::make_unique<Gain>();
        gain = parameter.get();
        addHostedParameter (std::move (parameter));
        auto extra = std::make_unique<Gain>();
        extra->key = "tone";
        tone = extra.get();
        addHostedParameter (std::move (extra));
        live[description.name.toStdString()] = this;
        serial = ++created;
        if (description.category == "MemoryFixture") { allocation.resize (1024 * 1024, 7); liveAllocationBytes += allocation.size(); }
    }
    ~TestEffect() override
    {
        if (description.category == "UiThreadCleanup")
        {
            // JUCE's real AU/VST3 wrappers use a synchronous UI-thread call
            // here. Reproduce that dependency, rather than timing a fast mock.
            juce::MessageManager::callSync ([]
            {
                check (juce::MessageManager::existsAndIsCurrentThread(), "Native cleanup runs on the UI thread");
            });
        }
        if (onDestroy) onDestroy();
        ++destroyed;
        liveAllocationBytes -= allocation.size();
        check (editorCount == 0, "Native editors destroyed before their plugin");
        const auto found = live.find (description.name.toStdString());
        if (found != live.end() && found->second == this) live.erase (found);
    }
    void fillInPluginDescription (juce::PluginDescription& d) const override { d = description; }
    const juce::String getName() const override { return description.name; }
    bool isBusesLayoutSupported (const BusesLayout& layout) const override
    {
        const auto main = layout.getMainInputChannelSet();
        if (main != layout.getMainOutputChannelSet()) return false;
        if (description.category == "MonoOnly") return main == juce::AudioChannelSet::mono();
        if (main != juce::AudioChannelSet::stereo()
            && ! (description.category == "SurroundDefault" && main == juce::AudioChannelSet::create5point1()))
            return false;
        if (description.category == "RequiredSidechain" && layout.inputBuses[1].isDisabled()) return false;
        if (description.category == "AuxOutputs" && layout.outputBuses[1].isDisabled()) return false;
        return true;
    }
    void prepareToPlay (double rate, int block) override
    {
        ++preparations;
        check (rate > 0 && block > 0, "Valid playback config");
        const int expected = description.category == "MonoOnly" ? 1 : 2;
        check (getMainBusNumInputChannels() == expected && getMainBusNumOutputChannels() == expected,
               "Main buses negotiated before prepare");
    }
    void releaseResources() override
    {
        ++releases;
        if (description.category == "UiThreadCleanup")
            check (juce::MessageManager::existsAndIsCurrentThread(), "Native resource release runs on the UI thread");
        if (onRelease) onRelease();
        if (rejectRelease) throw std::runtime_error ("Test plugin rejected release");
    }
    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        ++processCalls;
        if (onProcess) onProcess();
        check (audio.getNumChannels() == juce::jmax (getTotalNumInputChannels(), getTotalNumOutputChannels()),
               "Hosted processor receives all channels in its enabled layout");
        for (int channel = 2; channel < audio.getNumChannels(); ++channel)
        {
            for (int sample = 0; sample < audio.getNumSamples(); ++sample)
                check (audio.getSample (channel, sample) == 0.0f, "Unused auxiliary channels are silent every block");
            // Ensure stale auxiliary output cannot leak into the next block.
            for (int sample = 0; sample < audio.getNumSamples(); ++sample)
                audio.setSample (channel, sample, 1.0f);
        }
        audio.applyGain (gain->getValue());
    }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    struct Editor final : juce::AudioProcessorEditor
    {
        explicit Editor (TestEffect& e) : AudioProcessorEditor (&e), effect (e) { ++effect.editorCount; setSize (200, 100); }
        ~Editor() override
        {
            --effect.editorCount;
            if (effect.onEditorClose) effect.onEditorClose();
        }
        TestEffect& effect;
    };
    juce::AudioProcessorEditor* createEditor() override { return new Editor (*this); }
    void getStateInformation (juce::MemoryBlock& data) override
    {
        ++stateGets;
        check (! forbidStateCalls || ! hasSavedState, "History must never save full third-party state");
        hasSavedState = true; // One private snapshot on load supports nonblocking DAW saves.
        const auto value = gain->getValue();
        data.replaceAll (&value, sizeof (value));
    }
    void setStateInformation (const void* bytes, int size) override
    {
        ++stateSets;
        check (! forbidStateCalls, "History must never restore full third-party state");
        float value = 0;
        if (size == sizeof (value)) std::memcpy (&value, bytes, sizeof (value));
        if (rejectValue >= 0 && std::abs (value - rejectValue) < 0.0001f)
            throw std::runtime_error ("Test plugin rejected state");
        gain->setValueNotifyingHost (value);
        if (description.category == "OptionalSidechain")
            getBus (true, 1)->enable (true); // Preset reload re-enables the sidechain.
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
    }
    juce::PluginDescription description;
    Gain* gain = nullptr;
    Gain* tone = nullptr;
    std::vector<unsigned char> allocation;
    static inline std::size_t liveAllocationBytes = 0;
    int serial = 0;
    int editorCount = 0;
    int processCalls = 0;
    std::function<void()> onRelease, onDestroy, onEditorClose, onProcess;
    bool rejectRelease = false;
    bool hasSavedState = false;
    static inline int created = 0, destroyed = 0, preparations = 0, releases = 0;
    static inline int stateGets = 0, stateSets = 0;
    static inline bool forbidStateCalls = false;
    static inline float rejectValue = -1;
    static inline std::unordered_map<std::string, TestEffect*> live;
};

struct TestFormat final : juce::AudioPluginFormat
{
    juce::String failName;
    juce::String delayName;
    bool delayNext = false;
    PluginCreationCallback delayed;
    juce::PluginDescription delayedDescription;
    juce::String getName() const override { return "DCCITest"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& s) override { return s; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; }
    bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
    void createPluginInstance (const juce::PluginDescription& d, double, int, PluginCreationCallback callback) override
    {
        if (delayNext || d.name == delayName)
        {
            delayNext = false;
            delayedDescription = d;
            delayed = std::move (callback);
        }
        else if (d.name == failName) callback ({}, "Missing test effect");
        else callback (std::make_unique<TestEffect> (d), {});
    }
    void completeDelayed()
    {
        auto callback = std::move (delayed);
        callback (std::make_unique<TestEffect> (delayedDescription), {});
    }
};
juce::PluginDescription description (const char* name, int id)
{
    juce::PluginDescription d;
    d.name = name; d.pluginFormatName = "DCCITest"; d.fileOrIdentifier = name;
    d.manufacturerName = "DCCI Tests"; d.uniqueId = id;
    d.numInputChannels = d.numOutputChannels = 2;
    return d;
}
TestFormat& addFormat (PluginHost& host)
{
    auto format = std::make_unique<TestFormat>();
    auto& result = *format;
    host.getFormatManager().addFormat (std::move (format));
    return result;
}
template <typename Operation> void run (Operation operation, bool expected = true)
{
    bool done = false, succeeded = false;
    operation ([&] (bool ok, const juce::String& error)
    {
        succeeded = ok; done = true;
        if (ok != expected) std::cerr << error << '\n';
    });
    waitFor ([&] { return done; });
    check (succeeded == expected, "Operation returned expected result");
    pump (40);
}
void add (PluginHost& host, const juce::PluginDescription& d)
{
    run ([&] (auto callback) { host.addPluginAsync (d, callback); });
}
void undo (PluginHost& host, bool expected = true)
{
    run ([&] (auto callback) { host.undoAsync (callback); }, expected);
}
void redo (PluginHost& host)
{
    run ([&] (auto callback) { host.redoAsync (callback); });
}
TestEffect& effect (const char* name)
{
    auto* found = TestEffect::live.at (name);
    check (found != nullptr, "Test effect exists");
    return *found;
}
void edit (TestEffect& plugin, float value)
{
    plugin.gain->beginChangeGesture();
    plugin.gain->setValueNotifyingHost (value);
    plugin.gain->endChangeGesture();
    pump (70);
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto cacheFixture = juce::File::getSpecialLocation (juce::File::tempDirectory)
        .getNonexistentChildFile ("DCCITestCache-" + juce::Uuid().toString(), "");
    cacheFixture.createDirectory();
    DCCIFiles::testRoot() = cacheFixture;
    const auto removeFixture = juce::ScopeGuard ([cacheFixture] { cacheFixture.deleteRecursively(); });
    const auto a = description ("First", 1), b = description ("Second", 2);
    {
        PluginHost host;
        auto& format = addFormat (host);
        host.prepareToPlay (48000, 32);
        add (host, a);
        const auto idA = host.getPluginId (0);
        HostedEditorContainer panel (host, 0);
        panel.setSize (650, 500);
        auto* original = &effect ("First");
        check (TestEffect::stateGets == 1 && TestEffect::stateSets == 0, "An initial private save snapshot is separate from parameter-only history");
        TestEffect::forbidStateCalls = true;
        check (original->editorCount == 1, "Hosted native editor is open");
        host.setPluginBypassedById (idA, true);
        undo (host);
        check (! host.isPluginBypassedById (idA) && &effect ("First") == original,
               "Bypass undo keeps plugin and native editor");
        redo (host); undo (host);
        juce::AudioBuffer<float> audio (2, 32); juce::MidiBuffer midi;
        for (int c = 0; c < 2; ++c) for (int s = 0; s < 32; ++s) audio.setSample (c, s, 1);
        host.processBlock (audio, midi, nullptr);
        check (audio.getSample (0, 0) == 0.5f, "Restored bypass affects processing");
        original->gain->beginChangeGesture();
        original->gain->setValueNotifyingHost (0.7f);
        original->gain->setValueNotifyingHost (0.8f);
        pump (40);
        check (! host.canUndo(), "Undo waits for an active parameter drag");
        original->gain->endChangeGesture(); pump (70);
        std::thread unrelatedAutomation ([original] { original->tone->setValueNotifyingHost (0.4f); });
        unrelatedAutomation.join();
        undo (host);
        check (original->tone->getValue() == 0.4f, "Undo changes only edited controls, retaining unrelated automation");
        check (original->gain->getValue() == 0.5f && original->editorCount == 1, "Whole drag undoes in one step");
        redo (host);
        check (original->gain->getValue() == 0.8f && &effect ("First") == original, "Parameter redo restores same instance");
        const auto undoName = host.getUndoDescription();
        host.setPluginBypassedById (idA, false);
        check (host.getUndoDescription() == undoName, "No-op bypass adds no history");
        undo (host);
        edit (*original, 0.6f);
        check (! host.canRedo(), "New parameter edit discards redo");
        // No gesture: a preset notification is coalesced after its short burst.
        original->gain->setValueNotifyingHost (0.65f);
        TestEffect::forbidStateCalls = false; // Preset/private state refreshes the save cache on UI dispatch.
        original->updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withProgramChanged (true));
        pump (420);
        TestEffect::forbidStateCalls = true;
        undo (host);
        if (original->gain->getValue() != 0.6f) std::cerr << "Preset Undo gain=" << original->gain->getValue() << " nextUndo=" << host.getUndoDescription() << "\n";
        check (original->gain->getValue() == 0.6f, "Ungestured preset notification is undoable");
        // Reentrant native callbacks must not deadlock the audio chain lock.
        original->gain->onSet = [&host]
        {
            juce::AudioBuffer<float> buffer (2, 32); juce::MidiBuffer midi;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 32; ++i) buffer.setSample (c, i, 1);
            host.processBlock (buffer, midi, nullptr);
            check (buffer.getSample (0, 0) < 1.0f, "Control setter leaves the audio chain lock available");
        };
        // A rejected parameter setter leaves current settings and history usable.
        edit (*original, 0.9f);
        Gain::rejectValue = 0.6f;
        undo (host, false);
        check (original->gain->getValue() == 0.9f && host.canUndo(), "Failed setter rolls back without advancing history");
        Gain::rejectValue = -1; undo (host);
        original->gain->onSet = {};
        check (original->tone->getValue() == 0.4f, "Later control steps also leave unrelated automation unchanged");
        add (host, b);
        const auto idB = host.getPluginId (1);
        auto* second = &effect ("Second");
        host.movePluginById (idB, -1);
        undo (host);
        check (host.getPluginId (0) == idA && &effect ("Second") == second, "Reorder undo preserves effect identities");
        redo (host);
        const auto secondSerial = second->serial;
        TestEffect::forbidStateCalls = false; // Removing captures settings, then unloads the native instance.
        host.removePluginById (idB);
        waitFor ([] { return ! TestEffect::live.contains ("Second"); });
        check (! TestEffect::live.contains ("Second"), "Removed plugin is unloaded while its Undo settings remain");
        const auto cachedCreations = TestEffect::created;
        format.failName = "Second";
        const auto failedName = host.getUndoDescription();
        undo (host, false);
        check (host.getNumPlugins() == 1 && host.getUndoDescription() == failedName
               && &effect ("First") == original && original->editorCount == 1,
               "Failed settings-only reload preserves current chain, editor and history cursor");
        format.failName.clear();
        undo (host);
        check (host.getNumPlugins() == 2 && host.getPluginId (0) == idB
               && effect ("Second").serial != secondSerial && &effect ("First") == original
               && original->editorCount == 1, "Removal undo reloads the removed effect and retains the unaffected editor");
        check (TestEffect::created == cachedCreations + 1, "Only the removed plugin is reloaded for Undo");
        redo (host); undo (host);
        const auto saved = host.createState();
        check (! saved.toXmlString().contains ("historyId") && ! saved.toXmlString().contains ("historyParameters"),
               "Runtime history stays out of DAW state");
        PluginHost other;
        addFormat (other); add (other, description ("OtherFirst", 3));
        auto* otherOriginal = &effect ("OtherFirst");
        const auto otherOriginalId = other.getPluginId (0);
        edit (*otherOriginal, 0.2f);
        run ([&] (auto cb) { other.pasteEffectsAsync (saved, cb); });
        check (other.getNumPlugins() == 2 && host.getNumPlugins() == 2, "Paste changes only destination");
        TestEffect::forbidStateCalls = false;
        undo (other);
        check (other.getNumPlugins() == 1 && other.getPluginId (0) == otherOriginalId && effect ("OtherFirst").gain->getValue() == 0.2f, "Paste undo restores destination's original settings");
        redo (other);
        run ([&] (auto cb) { other.pasteEffectsAsync (juce::ValueTree ("DCCI_HOST"), cb); });
        check (other.getNumPlugins() == 0, "Empty paste clears effects");
        undo (other);
        check (other.getNumPlugins() == 2, "Empty paste is undoable");
        TestEffect::forbidStateCalls = false;
        auto invalid = saved.createCopy();
        invalid.getChild (0).setProperty ("pluginState", "invalid", nullptr);
        const auto beforeInvalid = other.createState();
        run ([&] (auto cb) { other.pasteEffectsAsync (invalid, cb); }, false);
        check (other.createState().isEquivalentTo (beforeInvalid), "Invalid paste preserves destination");
        other.restoreStateAsync (saved);
        waitFor ([&] { return ! other.isBusy(); }); pump (70);
        check (! other.canUndo() && ! other.canRedo(), "Project restore starts fresh history");
        auto* background = &effect ("First");
        std::thread automation ([background] { background->gain->setValueNotifyingHost (0.3f); });
        automation.join(); pump (400);
        check (! other.canUndo(), "Ungestured background changes do not flood history");
        undo (other, false);
        check (background->gain->getValue() == 0.3f, "Undo does not turn automation into a user step");
        PluginHost delayedHost;
        auto& delayedFormat = addFormat (delayedHost);
        delayedFormat.delayNext = true;
        bool done = false;
        delayedHost.addPluginAsync (a, [&] (bool ok, const auto&) { check (! ok, "Stale load was cancelled"); done = true; });
        waitFor ([&] { return bool (delayedFormat.delayed); });
        check (delayedHost.isBusy() && ! delayedHost.canUndo(), "Busy controls guard a pending load");
        delayedHost.restoreStateAsync (juce::ValueTree ("DCCI_HOST")); pump (40);
        delayedFormat.completeDelayed(); waitFor ([&] { return done; });
        check (delayedHost.getNumPlugins() == 0 && ! delayedHost.canUndo(), "Stale add cannot overwrite project restore");
        // Exercise the real toolbar, minimum layout, and keyboard route.
        DCCIAudioProcessor processor;
        auto& uiHost = processor.getPluginHost(); addFormat (uiHost); add (uiHost, a);
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        auto* ui = dynamic_cast<DCCIAudioProcessorEditor*> (editor.get());
        ui->setSize (1120, 720);
        const auto preview = [] (juce::AudioProcessorEditor& component, const char* name)
        {
            if (const auto* directory = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
            {
                juce::File folder (directory); folder.createDirectory();
                juce::Image image (juce::Image::ARGB, component.getWidth(), component.getHeight(), true);
                juce::Graphics graphics (image); component.paintEntireComponent (graphics, true);
                const auto file = folder.getChildFile (name); file.deleteFile();
                auto output = file.createOutputStream();
                check (output != nullptr && juce::PNGImageFormat().writeImageToStream (image, *output), "UI preview saved");
            }
        };
        preview (*editor, "DCC-I-1.0.3-minimum.png");
        if (! juce::Desktop::getInstance().isHeadless())
        {
            juce::TextEditor text;
            editor->addToDesktop (0); editor->setVisible (true);
            editor->addAndMakeVisible (text); text.setBounds (20, 100, 200, 30); text.setText ("base");
            text.grabKeyboardFocus(); pump (20);
            check (! ui->keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0)),
                   "Text editor focus retains text undo shortcuts");
            editor->removeChildComponent (&text); editor->removeFromDesktop();
        }
        else std::cout << "Native text-focus check skipped: no connected display.\n";
        check (ui->keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0)), "Undo shortcut is handled");
        waitFor ([&] { return ! uiHost.isBusy(); });
        check (uiHost.getNumPlugins() == 0, "Toolbar shortcut undoes on selected host");
        check (ui->keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)),
               "Redo shortcut is handled");
        waitFor ([&] { return ! uiHost.isBusy(); });
        check (uiHost.getNumPlugins() == 1, "Shortcut redoes the effect addition");
        pump (40); ui->setSize (1440, 820);
        preview (*editor, "DCC-I-1.0.3-default.png");
    }
    {
        // Exercise the actual A-window -> B-channel -> master-button route.
        DCCIAudioProcessor processorA, processorB, processorC;
        auto& hostA = processorA.getPluginHost();
        auto& hostB = processorB.getPluginHost();
        auto& hostC = processorC.getPluginHost();
        for (auto* host : { &hostA, &hostB, &hostC })
        {
            addFormat (*host);
            host->prepareToPlay (48000, 32);
        }
        add (hostA, description ("Master A", 310));
        add (hostB, description ("Master B first", 311));
        add (hostB, description ("Master B second", 312));
        add (hostC, description ("Master C", 313));
        auto* firstB = &effect ("Master B first");
        auto* secondB = &effect ("Master B second");
        const auto secondId = hostB.getPluginId (1);
        ChannelRegistry::get().setManualName (processorA.getChannelId(), "Track A");
        ChannelRegistry::get().setManualName (processorB.getChannelId(), "Track B");
        ChannelRegistry::get().setManualName (processorC.getChannelId(), "Track C");
        std::unique_ptr<juce::AudioProcessorEditor> editorB (processorB.createEditor());
        std::unique_ptr<juce::AudioProcessorEditor> editorA (processorA.createEditor());
        auto* uiA = dynamic_cast<DCCIAudioProcessorEditor*> (editorA.get());
        auto* buttonA = dynamic_cast<juce::TextButton*> (editorA->findChildWithID ("masterBypass"));
        auto* buttonB = dynamic_cast<juce::TextButton*> (editorB->findChildWithID ("masterBypass"));
        ChannelNavigator* navigator = nullptr;
        for (int i = 0; i < editorA->getNumChildComponents(); ++i)
            if (auto* child = dynamic_cast<ChannelNavigator*> (editorA->getChildComponent (i))) navigator = child;
        juce::ListBox* channels = nullptr;
        if (navigator != nullptr)
            for (int i = 0; i < navigator->getNumChildComponents(); ++i)
                if (auto* child = dynamic_cast<juce::ListBox*> (navigator->getChildComponent (i))) channels = child;
        check (uiA && buttonA && buttonB && channels, "Master bypass and channel navigator exist in real editors");
        const auto navigate = [&] (std::uint64_t id)
        {
            const auto rows = ChannelRegistry::get().list ("Main");
            int row = -1;
            for (int i = 0; i < static_cast<int> (rows.size()); ++i)
                if (rows[static_cast<size_t> (i)].id == id) row = i;
            check (row >= 0 && channels->getModel()->getNumRows() == static_cast<int> (rows.size()),
                   "Clicked channel matches the navigator's current rows");
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent click (juce::Desktop::getInstance().getMainMouseSource(), {}, {},
                                           0, 0, 0, 0, 0, channels, channels, now, {}, now, 1, false);
            channels->getModel()->listBoxItemClicked (row, click);
            pump (40);
        };
        navigate (processorB.getChannelId());
        check (! buttonA->getToggleState() && buttonA->getTooltip().contains ("Track B"),
               "A's window shows B's master state and target name");
        const auto creations = TestEffect::created, preparations = TestEffect::preparations;
        const auto releases = TestEffect::releases, gets = TestEffect::stateGets, sets = TestEffect::stateSets;
        TestEffect::forbidStateCalls = true;
        juce::AudioBuffer<float> audio (2, 32);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, juce::uint8 (100)), 3);
        const auto process = [&] (DCCIAudioProcessor& processor)
        {
            for (int c = 0; c < 2; ++c) for (int s = 0; s < 32; ++s) audio.setSample (c, s, 1.0f);
            processor.processBlock (audio, midi);
            return audio.getSample (0, 0);
        };
        check (process (processorB) == 0.25f, "B processes through its complete enabled chain");
        const auto firstCalls = firstB->processCalls, secondCalls = secondB->processCalls;
        buttonA->onClick(); pump (40);
        check (hostB.isMasterBypassed() && ! hostA.isMasterBypassed() && ! hostC.isMasterBypassed(),
               "Master bypass in A's window affects only selected channel B");
        check (buttonA->getToggleState() && buttonB->getToggleState(),
               "Both windows viewing B reflect the same bypass state");
        check (process (processorB) == 1.0f && process (processorA) == 0.5f && process (processorC) == 0.5f,
               "B returns dry audio while the other two DAW instances still process");
        for (int c = 0; c < 2; ++c) for (int s = 0; s < 32; ++s)
            audio.setSample (c, s, 0.03125f * float (s + 1) * (c == 0 ? 1.0f : -1.0f));
        processorB.processBlock (audio, midi);
        for (int c = 0; c < 2; ++c) for (int s = 0; s < 32; ++s)
            check (audio.getSample (c, s) == 0.03125f * float (s + 1) * (c == 0 ? 1.0f : -1.0f),
                   "Master bypass preserves every input sample");
        check (firstB->processCalls == firstCalls && secondB->processCalls == secondCalls,
               "Master bypass skips every hosted DSP callback");
        check (midi.getNumEvents() == 1 && (*midi.begin()).samplePosition == 3
               && (*midi.begin()).getMessage().getNoteNumber() == 60,
               "Master bypass preserves MIDI data and timestamps");
        check (! hostB.isPluginBypassedById (hostB.getPluginId (0)) && ! hostB.isPluginBypassedById (secondId),
               "Master bypass skips the chain without changing its individual switches");
        hostB.setPluginBypassedById (secondId, true); pump (40);
        check (hostB.isMasterBypassed() && process (processorB) == 1.0f,
               "Individual bypass edits leave the master switch engaged");
        for (const auto size : { 1120, 1440 })
        {
            editorA->setSize (size, 760);
            check (buttonA->getWidth() >= 34 && buttonA->getHeight() >= 30
                   && editorA->getLocalBounds().contains (buttonA->getBounds()),
                   "Master button fits the minimum and normal window sizes");
            if (const auto* directory = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
            {
                juce::File folder (directory); folder.createDirectory();
                juce::Image image (juce::Image::ARGB, editorA->getWidth(), editorA->getHeight(), true);
                juce::Graphics graphics (image); editorA->paintEntireComponent (graphics, true);
                auto output = folder.getChildFile ("master-bypass-on-" + juce::String (size) + ".png").createOutputStream();
                check (output != nullptr && juce::PNGImageFormat().writeImageToStream (image, *output),
                       "Master bypass preview saved");
            }
        }
        navigate (processorA.getChannelId());
        check (! buttonA->getToggleState() && hostB.isMasterBypassed(),
               "Returning to A shows its own state and leaves B bypassed");
        buttonA->onClick(); pump (40);
        check (hostA.isMasterBypassed() && hostB.isMasterBypassed() && ! hostC.isMasterBypassed(),
               "Different channels can be master-bypassed independently");
        check (uiA->keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0)),
               "Actual toolbar shortcut handles master bypass Undo");
        waitFor ([&] { return ! hostA.isBusy(); }); pump (40);
        check (! hostA.isMasterBypassed() && hostB.isMasterBypassed(),
               "Master bypass Undo is isolated to the selected channel's history");
        navigate (processorB.getChannelId());
        check (buttonA->getToggleState(), "B's saved master state follows channel navigation");
        buttonA->onClick(); pump (40);
        check (! hostB.isMasterBypassed() && ! buttonB->getToggleState() && process (processorB) == 0.5f,
               "Disabling master bypass restores B's original processing");
        check (! hostB.isPluginBypassedById (hostB.getPluginId (0)) && hostB.isPluginBypassedById (secondId),
               "Master bypass leaves every individual effect's bypass setting intact");
        // An unreported control drift must not be overwritten by master Undo.
        firstB->tone->setValue (0.9f);
        undo (hostB); check (hostB.isMasterBypassed(), "Undo restores master bypass on");
        redo (hostB); check (! hostB.isMasterBypassed(), "Redo restores master bypass off");
        check (firstB->tone->getValue() == 0.9f && firstB->editorCount == 1 && secondB->editorCount == 1
               && TestEffect::created == creations && TestEffect::preparations == preparations
               && TestEffect::releases == releases && TestEffect::stateGets == gets && TestEffect::stateSets == sets,
               "Master toggle/history preserves native instances, editors, controls and resources");
        TestEffect::forbidStateCalls = false;

        hostB.setMasterBypassed (true); pump (40);
        juce::MemoryBlock saved;
        processorB.getStateInformation (saved);
        DCCIAudioProcessor restored;
        auto& restoredHost = restored.getPluginHost(); addFormat (restoredHost);
        restored.prepareToPlay (48000, 32);
        restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
        waitFor ([&] { return ! restoredHost.isBusy(); });
        check (restoredHost.isMasterBypassed() && restoredHost.getNumPlugins() == 2
               && restoredHost.isPluginBypassedById (restoredHost.getPluginId (1))
               && ! restoredHost.canUndo() && process (restored) == 1.0f,
               "DAW binary project round-trip restores master and individual bypass states");
        restoredHost.setMasterBypassed (false);
        check (process (restored) == 0.5f, "Restored master bypass can re-enable the saved chain");
        auto legacy = restoredHost.createState(); legacy.removeProperty ("masterBypassed", nullptr);
        restoredHost.setMasterBypassed (true);
        restoredHost.restoreStateAsync (legacy);
        waitFor ([&] { return ! restoredHost.isBusy(); });
        check (! restoredHost.isMasterBypassed() && process (restored) == 0.5f,
               "Sessions predating master bypass load with normal processing enabled");
        std::cout << "Master bypass: selected-channel toolbar, audio/MIDI isolation, history and project state passed.\n";
    }
    {
        PluginHost source, destination, empty;
        addFormat (source); addFormat (destination); addFormat (empty);
        add (source, description ("Master copy", 314));
        source.setMasterBypassed (true);
        auto copied = source.createState();
        run ([&] (auto callback) { destination.pasteEffectsAsync (copied, callback); });
        check (! destination.isMasterBypassed(), "Copying a bypassed source never bypasses the destination instance");
        source.setMasterBypassed (false); destination.setMasterBypassed (true);
        copied = source.createState();
        run ([&] (auto callback) { destination.pasteEffectsAsync (copied, callback); });
        check (destination.isMasterBypassed(), "Paste preserves a destination's master bypass");
        undo (destination); redo (destination);
        check (destination.isMasterBypassed(), "Structural Undo/Redo preserves destination master bypass");
        empty.setMasterBypassed (true);
        const auto revision = empty.getStateRevision();
        empty.setMasterBypassed (true);
        check (empty.getStateRevision() == revision, "Repeated master-bypass values do not create history or dirty state");
        undo (empty); check (! empty.isMasterBypassed(), "Empty-channel master bypass can be undone");
        redo (empty); check (empty.isMasterBypassed(), "Empty-channel master bypass can be redone");
        auto emptyState = empty.createState();
        empty.setMasterBypassed (false); empty.restoreStateAsync (emptyState);
        waitFor ([&] { return ! empty.isBusy(); });
        check (empty.isMasterBypassed() && empty.getNumPlugins() == 0 && ! empty.canUndo(),
               "Empty-channel master bypass persists through project load");
        add (empty, description ("Added while master bypassed", 315));
        check (empty.isMasterBypassed(), "New effects respect an already enabled master bypass");
        empty.clearPlugins();
        check (empty.isMasterBypassed(), "Clearing effects preserves the instance's master switch");
    }
    {
        PluginHost masterStress;
        addFormat (masterStress); masterStress.prepareToPlay (48000, 32);
        add (masterStress, description ("Master stress first", 316));
        add (masterStress, description ("Master stress second", 317));
        TestEffect::forbidStateCalls = true;
        std::atomic<bool> running { true };
        std::atomic<int> blocks { 0 }, invalidBlocks { 0 };
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buffer (2, 32); juce::MidiBuffer midi;
            while (running.load())
            {
                for (int c = 0; c < 2; ++c) for (int s = 0; s < 32; ++s) buffer.setSample (c, s, 1.0f);
                masterStress.processBlock (buffer, midi, nullptr);
                for (int c = 0; c < 2; ++c) for (int s = 0; s < 32; ++s)
                    if (buffer.getSample (c, s) != 0.25f && buffer.getSample (c, s) != 1.0f) ++invalidBlocks;
                ++blocks;
                std::this_thread::yield();
            }
        });
        waitFor ([&] { return blocks.load() > 100; });
        for (int i = 0; i < 50; ++i)
        {
            masterStress.setMasterBypassed (true); pump (1);
            masterStress.setMasterBypassed (false); pump (1);
        }
        masterStress.setMasterBypassed (true);
        undo (masterStress); redo (masterStress);
        running.store (false); audio.join();
        check (blocks.load() > 100 && invalidBlocks.load() == 0,
               "Master toggle and history during audio always produce a complete wet chain or dry input");
        TestEffect::forbidStateCalls = false;
    }
    {
        PluginHost stress;
        auto& format = addFormat (stress);
        stress.prepareToPlay (48000, 32);
        add (stress, description ("Stress", 100));
        auto* plugin = &effect ("Stress");
        HostedEditorContainer panel (stress, 0); panel.setSize (650, 500);
        edit (*plugin, 0.8f);
        TestEffect::forbidStateCalls = true;
        std::atomic<bool> running { true };
        std::atomic<int> dryBlocks { 0 }, blocks { 0 };
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buffer (2, 32); juce::MidiBuffer midi;
            while (running.load())
            {
                for (int c = 0; c < 2; ++c) for (int j = 0; j < 32; ++j) buffer.setSample (c, j, 1.0f);
                stress.processBlock (buffer, midi, nullptr);
                if (buffer.getSample (0, 0) == 1.0f) ++dryBlocks;
                ++blocks;
                std::this_thread::yield();
            }
        });
        double longest = 0;
        const auto toggle = [&] (bool isUndo)
        {
            bool done = false;
            const auto start = juce::Time::getMillisecondCounterHiRes();
            auto callback = [&] (bool ok, const juce::String&) { check (ok, "Stress replay succeeds"); done = true; };
            if (isUndo) stress.undoAsync (callback); else stress.redoAsync (callback);
            waitFor ([&] { return done; });
            longest = juce::jmax (longest, juce::Time::getMillisecondCounterHiRes() - start);
        };
        const auto creations = TestEffect::created;
        for (int i = 0; i < 100; ++i) { toggle (true); toggle (false); }
        running.store (false); audio.join();
        check (blocks.load() > 100 && dryBlocks.load() == 0, "Repeated parameter history never bypasses processing");
        check (TestEffect::created == creations && plugin->editorCount == 1, "Repeated parameter history retains instance and editor");
        std::cout << "200 control Undo/Redo operations during " << blocks.load()
                  << " audio blocks: no dry blocks; longest dispatch " << longest << " ms.\n";
        TestEffect::forbidStateCalls = false;
        // Reload a removed effect at the start, preserving the editor at the next index.
        add (stress, description ("Inserted", 101));
        const auto inserted = stress.getPluginId (1);
        stress.movePluginById (inserted, -1); pump (40);
        stress.removePluginById (inserted); pump (40);
        const auto before = TestEffect::created;
        undo (stress);
        check (TestEffect::created == before + 1 && plugin->editorCount == 1,
               "Restoring an effect before another never recreates the unaffected editor");
        // Cache trimming and project teardown must never leave dangling listener references.
        for (int i = 0; i < 20; ++i)
        {
            const auto name = "Cache " + std::to_string (i);
            add (stress, description (name.c_str(), 200 + i));
            stress.removePluginById (stress.getPluginId (stress.getNumPlugins() - 1));
        }
        pump (200);
        check (TestEffect::created - TestEffect::destroyed == stress.getNumPlugins(), "Undo archives retain settings only, with no inactive native instances");
        TestEffect::forbidStateCalls = false;
        stress.restoreStateAsync (juce::ValueTree ("DCCI_HOST"));
        waitFor ([&] { return ! stress.isBusy(); }); pump (40);
        check (TestEffect::created == TestEffect::destroyed, "Project replacement releases all cached and active instances");
    }
    {
        auto host = std::make_shared<PluginHost>();
        addFormat (*host); add (*host, description ("Nested project", 290));
        auto* plugin = &effect ("Nested project");
        edit (*plugin, 0.7f);
        bool requested = false;
        plugin->gain->onSet = [&]
        {
            if (requested) return;
            requested = true;
            host->restoreStateAsync (juce::ValueTree ("DCCI_HOST"));
            pump (20);
            check (host->getNumPlugins() == 1, "Nested project loading defers destruction during a native setter");
        };
        undo (*host);
        waitFor ([&] { return ! host->isBusy(); });
        check (requested && host->getNumPlugins() == 0 && ! host->canUndo(), "Deferred project restore completes and clears history");
    }
    {
        auto host = std::make_shared<PluginHost>();
        addFormat (*host); add (*host, description ("Host lifetime", 291));
        auto* plugin = &effect ("Host lifetime");
        edit (*plugin, 0.7f);
        std::weak_ptr<PluginHost> lifetime = host;
        plugin->gain->onSet = [&] { host.reset(); pump (10); };
        auto* target = host.get();
        run ([target] (auto callback) { target->undoAsync (callback); });
        check (lifetime.expired(), "A native setter can release the last external host reference safely");
    }
    {
        DCCIAudioProcessor processor;
        auto& host = processor.getPluginHost();
        auto& format = addFormat (host);
        struct Observer final : juce::AudioProcessorListener
        {
            int dirty = 0;
            void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
            void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
            { if (details.nonParameterStateChanged) ++dirty; }
        } observer;
        processor.addListener (&observer);
        host.reloadKnownPlugins(); pump (40);
        check (observer.dirty == 0, "Browser refresh never marks the DAW state changed");
        format.delayNext = true;
        host.addPluginAsync (description ("Notifications", 300));
        waitFor ([&] { return bool (format.delayed); }); pump (40);
        check (observer.dirty == 0, "Pending load UI never marks the DAW state changed");
        format.completeDelayed(); waitFor ([&] { return ! host.isBusy(); }); pump (40);
        check (observer.dirty == 1, "Successful add notifies the DAW once");
        auto* plugin = &effect ("Notifications");
        plugin->gain->beginChangeGesture();
        for (int i = 0; i < 4; ++i) { plugin->gain->setValueNotifyingHost (0.6f + float (i) * 0.05f); pump (40); }
        check (observer.dirty == 1, "A continuing drag does not flood DAW state notifications");
        plugin->gain->endChangeGesture(); pump (70);
        check (observer.dirty == 2, "A completed drag notifies the DAW once");
        undo (host);
        check (observer.dirty == 3, "Undo completion notifies the DAW once");
        host.setMasterBypassed (true); pump (40);
        check (observer.dirty == 4, "Master bypass marks only its owning DAW processor dirty once");
        host.setMasterBypassed (true); pump (40);
        check (observer.dirty == 4, "An unchanged master switch does not mark the DAW dirty");
        undo (host);
        check (observer.dirty == 5 && ! host.isMasterBypassed(), "Master bypass Undo notifies the owning DAW once");
        redo (host);
        check (observer.dirty == 6 && host.isMasterBypassed(), "Master bypass Redo notifies the owning DAW once");
        processor.removeListener (&observer);
    }
    {
        // Reproduce the user's Pro-Q 4 cache entries in the real browser.
        PluginHost browserHost;
        auto& known = browserHost.getKnownPluginList(); known.clear();
        for (const auto* format : { "AudioUnit", "VST3" })
        {
            auto proQ = description ("Pro-Q 4", format[0] == 'A' ? 401 : 402);
            proQ.pluginFormatName = format; proQ.manufacturerName = "FabFilter";
            proQ.numInputChannels = 4; proQ.numOutputChannels = 2;
            proQ.category = format[0] == 'A' ? "Effect" : "Fx|EQ";
            known.addType (proQ);
        }
        auto unknown = description ("Negotiated layout", 403);
        unknown.numInputChannels = unknown.numOutputChannels = 0; known.addType (unknown);
        auto instrument = description ("Instrument", 404); instrument.isInstrument = true; known.addType (instrument);
        PluginBrowser browser (browserHost);
        juce::ListBox* list = nullptr;
        for (int i = 0; i < browser.getNumChildComponents(); ++i)
            if (auto* child = dynamic_cast<juce::ListBox*> (browser.getChildComponent (i))) list = child;
        check (list != nullptr && list->getModel()->getNumRows() == 3,
               "Browser shows both 4-in/2-out Pro-Q formats and unknown layouts, excluding instruments");
        for (int i = 0; i < browser.getNumChildComponents(); ++i)
            if (auto* field = dynamic_cast<juce::TextEditor*> (browser.getChildComponent (i))) field->setText ("Pro-Q 4");
        pump (40);
        check (list->getModel()->getNumRows() == 2, "Both Pro-Q 4 formats remain searchable");
        auto* categories = dynamic_cast<juce::ComboBox*> (browser.findChildWithID ("categoryFilter"));
        auto* manufacturers = dynamic_cast<juce::ComboBox*> (browser.findChildWithID ("manufacturerFilter"));
        check (categories && manufacturers, "Browser exposes both category and manufacturer filters");
        categories->setSelectedItemIndex (1); pump (20);
        check (categories->getText() == "EQ & filters" && list->getModel()->getNumRows() == 2,
               "The AU entry inherits its matching VST3's EQ metadata without hiding Pro-Q's sidechain layout");
        categories->setSelectedItemIndex (2); pump (20);
        check (list->getModel()->getNumRows() == 0, "Category combines with the text search");
        for (int i = 0; i < browser.getNumChildComponents(); ++i)
            if (auto* field = dynamic_cast<juce::TextEditor*> (browser.getChildComponent (i))) field->setText ({});
        pump (20);
        check (list->getModel()->getNumRows() == 1, "Plugins without usable categories remain available as Uncategorized");
        auto* scan = dynamic_cast<juce::TextButton*> (browser.findChildWithID ("scanPlugins"));
        check (scan && scan->getButtonText() == "Scan", "DAW plugin exposes the actual scanner");
        scan->onClick();
        waitFor ([&] { return ! browserHost.isScanning(); }); pump (100);
        check (browserHost.getScanStatus().contains ("missing") && scan->getButtonText() == "Scan"
               && scan->isEnabled(), "A missing worker fails promptly and leaves scanning available for retry");
    }
    {
        PluginHost resizeHost;
        addFormat (resizeHost); resizeHost.prepareToPlay (48000, 32);
        add (resizeHost, description ("Resized editor", 420));
        add (resizeHost, description ("Following editor", 421));
        HostedEditorContainer panel (resizeHost, 0);
        panel.setSize (850, 550); pump (20);
        auto* first = &effect ("Resized editor");
        auto* second = &effect ("Following editor");
        auto* native = first->getActiveEditor();
        auto* nextNative = second->getActiveEditor();
        check (native && nextNative, "Two native editors exist for resize regression");
        auto* frame = native->getParentComponent();
        auto* nextFrame = nextNative->getParentComponent();
        auto* canvas = frame->getParentComponent();
        const auto originalSecondWidth = nextFrame->getWidth();
        const auto created = TestEffect::created;
        for (const auto size : { juce::Point<int> (800, 600), juce::Point<int> (1200, 900),
                                 juce::Point<int> (600, 450), juce::Point<int> (900, 675) })
        {
            native->setSize (size.x, size.y); pump (30);
            check (frame->getLocalBounds().contains (native->getBounds()), "The carrier contains the enlarged native editor");
            check (nextFrame->getY() >= frame->getBottom() + 12, "Resizing moves following effects below the carrier");
            check (canvas->getWidth() >= frame->getRight() && canvas->getHeight() >= nextFrame->getBottom(),
                   "The viewport canvas exposes the whole enlarged chain");
            check (nextFrame->getWidth() == originalSecondWidth, "Only the resized plugin's carrier grows horizontally");
            check (first->getActiveEditor() == native && second->getActiveEditor() == nextNative
                   && TestEffect::created == created, "Editor resizing retains native editors and processor instances");
        }
    }
    {
        // Exercise actual cache reset, serialization and peer refresh in a
        // disposable profile, including the old support-directory fallback.
        PluginHost cacheHost;
        addFormat (cacheHost); cacheHost.prepareToPlay (48000, 32);
        add (cacheHost, description ("Retained during cache clear", 430));
        auto* plugin = &effect ("Retained during cache clear");
        HostedEditorContainer panel (cacheHost, 0);
        cacheHost.setMasterBypassed (true);
        juce::KnownPluginList cached;
        cached.addType (description ("Cached EQ", 431)); cached.addToBlacklist ("/old/failed.vst3");
        DCCIFiles::supportDirectory().createDirectory();
        DCCIFiles::legacySupportDirectory().createDirectory();
        const auto saveCache = [&]
        {
            const auto xml = cached.createXml();
            check (DCCIFiles::pluginRegistry().replaceWithText (xml->toString()), "Fixture cache written");
        };
        saveCache();
        DCCIFiles::legacySupportDirectory().getChildFile ("known-plugins.xml").replaceWithText (cached.createXml()->toString());
        DCCIFiles::deadMansPedal().replaceWithText ("/old/failed.vst3\n");
        DCCIFiles::scanReport().replaceWithText ("old failure\n");
        const auto preference = DCCIFiles::supportDirectory().getChildFile ("keep-user-setting.txt");
        preference.replaceWithText ("preserved");
        cacheHost.reloadKnownPlugins();
        PluginHost peer;
        check (peer.getKnownPluginList().getTypes().size() == 1, "Peer sees the cached list");
        juce::String error;
        {
            PluginCacheLock held;
            check (held.locked(), "First cache lock acquired");
            PluginCacheLock conflicting;
            check (! conflicting.locked(), "A second channel cannot acquire the scan/reset lock");
            check (! cacheHost.clearPluginCache (error) && DCCIFiles::deadMansPedal().existsAsFile(),
                   "Cache reset cannot race an active scanner");
        }
        const auto native = plugin->getActiveEditor();
        const auto gets = TestEffect::stateGets, sets = TestEffect::stateSets, releases = TestEffect::releases;
        check (cacheHost.clearPluginCache (error), "Cache reset succeeds after the scan lock is released");
        check (cacheHost.getKnownPluginList().getTypes().isEmpty()
               && cacheHost.getKnownPluginList().getBlacklistedFiles().isEmpty()
               && ! DCCIFiles::deadMansPedal().existsAsFile() && ! DCCIFiles::scanReport().existsAsFile()
               && ! DCCIFiles::legacySupportDirectory().getChildFile ("known-plugins.xml").existsAsFile(),
               "Reset clears discovery, skipped entries, reports and legacy fallback");
        waitFor ([&] { return peer.getKnownPluginList().getTypes().isEmpty(); });
        check (plugin->getActiveEditor() == native && cacheHost.isMasterBypassed() && cacheHost.getNumPlugins() == 1
               && TestEffect::stateGets == gets && TestEffect::stateSets == sets && TestEffect::releases == releases,
               "Clearing discovery preserves live processing, native editors, bypass and session state");
        check (preference.loadFileAsString() == "preserved", "Reset preserves unrelated DCCI preferences");
        {
            const auto standalone = juce::ScopedValueSetter<juce::JUCEApplicationBase::CreateInstanceFunction>
                (juce::JUCEApplicationBase::createInstance, []() -> juce::JUCEApplicationBase* { return nullptr; });
            PluginBrowser settings (cacheHost); settings.setSize (300, 386);
            auto* button = dynamic_cast<juce::TextButton*> (settings.findChildWithID ("pluginSettings"));
            check (button && ! button->isVisible(), "Settings are provided by the console toolbar in both formats");
            if (const auto* output = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
            {
                const auto folder = juce::File (juce::String::fromUTF8 (output)); folder.createDirectory();
                juce::Image image (juce::Image::ARGB, 300, 386, true); juce::Graphics graphics (image);
                settings.paintEntireComponent (graphics, true);
                const auto file = folder.getChildFile ("DCC-I-1.0.3-standalone-settings.png"); file.deleteFile();
                if (auto stream = file.createOutputStream())
                    juce::PNGImageFormat().writeImageToStream (image, *stream);
            }
        }
    }
   #if JUCE_LINUX
    {
        // Exercise the complete child-process discovery path from a plugin
        // host, including space-containing arguments, failures and cancellation.
        auto discovered = description ("Discovered EQ", 432);
        discovered.pluginFormatName = "VST3"; discovered.category = "Fx|EQ";
        discovered.fileOrIdentifier = "/fixture/FX with space.vst3";
        juce::XmlElement scanXml ("DCCI_SCAN"); scanXml.addChildElement (discovered.createXml().release());
        const auto worker = DCCIFiles::scanWorker();
        const auto script = juce::String ("#!/bin/sh\ncase \"$1\" in\n--self-test) exit 0;;\n--list) sleep 0.15; cat > \"$3\" <<'LISTXML'\n")
            + "<DCCI_LIST><ITEM id=\"/fixture/FX with space.vst3\"/><ITEM id=\"/fixture/Broken.vst3\"/>"
              "<ITEM id=\"/fixture/DCCI.vst3\"/></DCCI_LIST>\nLISTXML\n;;\n"
              "--scan) if [ \"$3\" = /fixture/Broken.vst3 ]; then exit 139; fi\ncat > \"$4\" <<'SCANXML'\n"
            + scanXml.toString() + "\nSCANXML\n;;\n*) exit 2;;\nesac\n";
        check (worker.replaceWithText (script, false, false, "\n") && worker.setExecutePermission (true), "Fixture scanner helper installed");
        PluginHost scanHost, competingHost;
        const auto creations = TestEffect::created;
        scanHost.startScan();
        waitFor ([&] { return DCCIFiles::supportDirectory().getChildFile ("ScanTemp").isDirectory(); });
        competingHost.startScan();
        waitFor ([&] { return ! competingHost.isScanning(); }); pump (30);
        check (competingHost.getScanStatus().contains ("unavailable"), "Concurrent plugin scans cannot overwrite the catalogue");
        waitFor ([&] { return ! scanHost.isScanning(); }); pump (80);
        check (scanHost.getKnownPluginList().getTypes().size() == 1
               && scanHost.getKnownPluginList().getTypes()[0].name == "Discovered EQ",
               "The DAW plugin imports descriptions discovered by its separate worker");
        check (scanHost.getKnownPluginList().getBlacklistedFiles().contains ("/fixture/Broken.vst3")
               && DCCIFiles::scanReport().loadFileAsString().contains ("scanner crashed")
               && TestEffect::created == creations, "A failing discovery is isolated, reported and skipped without loading native code in the DAW");
        check (! DCCIFiles::supportDirectory().getChildFile ("ScanTemp").exists(), "Scan temporary files are removed after completion");
        waitFor ([&] { return competingHost.getKnownPluginList().getTypes().size() == 1; });
        check (worker.replaceWithText ("#!/bin/sh\nexit 255\n", false, false, "\n") && worker.setExecutePermission (true),
               "Broken helper fixture installed");
        const auto failedBefore = scanHost.getKnownPluginList().getBlacklistedFiles();
        scanHost.startScan(); waitFor ([&] { return ! scanHost.isScanning(); }); pump (40);
        check (scanHost.getScanStatus().contains ("helper failed")
               && scanHost.getKnownPluginList().getBlacklistedFiles() == failedBefore,
               "A blocked helper fails before discovery and cannot blacklist installed plugins");
        auto closing = PluginHost::createShared();
        check (worker.replaceWithText ("#!/bin/sh\nexec sleep 10\n", false, false, "\n") && worker.setExecutePermission (true),
               "Slow discovery fixture installed");
        closing->startScan (true);
        waitFor ([&] { return DCCIFiles::supportDirectory().getChildFile ("ScanTemp").exists(); });
        const auto before = juce::Time::getMillisecondCounterHiRes();
        closing->shutdown();
        check (juce::Time::getMillisecondCounterHiRes() - before < 50.0,
               "Closing a scanning DAW instance does not join its worker in the close callback");
        std::weak_ptr<PluginHost> expired = closing; closing.reset();
        waitFor ([&] { return expired.expired() && ! DCCIFiles::supportDirectory().getChildFile ("ScanTemp").exists(); });
        worker.deleteFile();
    }
   #endif
    {
        PluginHost buses;
        addFormat (buses); buses.prepareToPlay (48000, 64);
        auto optional = description ("Optional sidechain", 410);
        optional.category = "OptionalSidechain"; optional.numInputChannels = 4;
        add (buses, optional);
        auto* optionalPlugin = &effect ("Optional sidechain");
        check (optionalPlugin->getTotalNumInputChannels() == 2, "Optional sidechain disabled on load");
        auto required = description ("Required sidechain", 411);
        required.category = "RequiredSidechain"; required.numInputChannels = 4;
        add (buses, required);
        auto* requiredPlugin = &effect ("Required sidechain");
        check (requiredPlugin->getTotalNumInputChannels() == 4, "Required auxiliary inputs preserved");
        const auto process = [&] (int samples)
        {
            juce::AudioBuffer<float> audio (2, samples); juce::MidiBuffer midi;
            for (int c = 0; c < 2; ++c) for (int s = 0; s < samples; ++s) audio.setSample (c, s, 1.0f);
            buses.processBlock (audio, midi, nullptr);
            return audio.getSample (0, 0);
        };
        check (process (64) == 0.25f && process (13) == 0.25f && process (64) == 0.25f,
               "Stereo signal processes through optional and required sidechain effects with variable block lengths");
        const auto calls = requiredPlugin->processCalls;
        check (process (65) == 0.5f && requiredPlugin->processCalls == calls,
               "Oversized blocks cannot overrun preallocated auxiliary storage");
        optionalPlugin->getBus (true, 1)->enable (true);
        const auto optionalCalls = optionalPlugin->processCalls;
        check (process (32) == 0.5f && optionalPlugin->processCalls == optionalCalls,
               "Unexpected layout change cannot process an undersized buffer");
        buses.prepareToPlay (48000, 64);
        const auto requiredId = buses.getPluginId (1);
        const auto before = TestEffect::preparations;
        buses.removePluginById (requiredId); undo (buses);
        check (effect ("Required sidechain").getTotalNumInputChannels() == 4 && TestEffect::preparations > before
               && process (17) == 0.25f, "Reloaded Undo renegotiates required auxiliary buffers and preserves processing");
        const auto saved = buses.createState();
        PluginHost destination; addFormat (destination); destination.prepareToPlay (48000, 64);
        run ([&] (auto cb) { destination.pasteEffectsAsync (saved, cb); });
        check (effect ("Optional sidechain").getTotalNumInputChannels() == 2,
               "Paste renegotiates a sidechain re-enabled by saved state");
        destination.restoreStateAsync (saved);
        waitFor ([&] { return ! destination.isBusy(); }); pump (40);
        check (effect ("Optional sidechain").getTotalNumInputChannels() == 2,
               "Project restore renegotiates a sidechain re-enabled by saved state");
        juce::AudioBuffer<float> restored (2, 19); juce::MidiBuffer midi;
        for (int c = 0; c < 2; ++c) for (int s = 0; s < 19; ++s) restored.setSample (c, s, 1.0f);
        destination.processBlock (restored, midi, nullptr);
        check (restored.getSample (0, 0) == 0.25f, "Restored sidechain effects receive safe audio buffers");
        auto mono = description ("Mono only", 412); mono.category = "MonoOnly";
        const auto count = buses.getNumPlugins(); const auto historyName = buses.getUndoDescription();
        run ([&] (auto cb) { buses.addPluginAsync (mono, cb); });
        check (buses.getNumPlugins() == count + 1 && buses.getPluginPlaybackWarning (count).isEmpty()
               && process (32) == .125f, "Mono effect replicated across both stereo channels");
        buses.removePluginById (buses.getPluginId (count));
        auto surround = description ("Surround default", 413); surround.category = "SurroundDefault";
        surround.numInputChannels = surround.numOutputChannels = 6;
        add (buses, surround);
        check (effect ("Surround default").getMainBusNumInputChannels() == 2,
               "Default surround metadata negotiated to stereo main buses");
        auto unknown = description ("Unknown layout", 414); unknown.numInputChannels = unknown.numOutputChannels = 0;
        add (buses, unknown);
        check (effect ("Unknown layout").getMainBusNumInputChannels() == 2, "Zero-count scan metadata does not prevent stereo loading");
        auto outputs = description ("Aux outputs", 415); outputs.category = "AuxOutputs"; outputs.numOutputChannels = 4;
        add (buses, outputs);
        check (process (31) == 0.03125f && process (31) == 0.03125f, "Required auxiliary outputs are discarded and cleared every block");
        PluginHost stopped; addFormat (stopped);
        run ([&] (auto cb) { stopped.addPluginAsync (mono, cb); });
        check (stopped.getNumPlugins() == 1, "Mono adaptation loads even while playback is stopped");
        stopped.removePluginById (stopped.getPluginId (0));
        add (stopped, required); stopped.prepareToPlay (96000, 128);
        juce::AudioBuffer<float> delayedAudio (2, 97);
        for (int c = 0; c < 2; ++c) for (int s = 0; s < 97; ++s) delayedAudio.setSample (c, s, 1.0f);
        stopped.processBlock (delayedAudio, midi, nullptr);
        check (delayedAudio.getSample (0, 0) == 0.5f, "Deferred preparation allocates auxiliary buffers at the actual playback size");
    }
    {
        auto processor = std::make_unique<DCCIAudioProcessor>();
        auto host = processor->getSharedPluginHost(); addFormat (*host);
        processor->prepareToPlay (48000, 64);
        auto d = description ("Main-thread session close", 499); d.category = "UiThreadCleanup";
        add (*host, d);
        auto panel = std::make_unique<HostedEditorContainer> (*host, processor->getChannelId());
        auto* plugin = &effect ("Main-thread session close");
        bool insideDawClose = false;
        int nativeCalls = 0;
        const auto nativeClose = [&]
        {
            check (! insideDawClose, "Native teardown waits until the DAW's UI-thread close callback returns");
            ++nativeCalls;
        };
        plugin->onRelease = nativeClose;
        plugin->onEditorClose = nativeClose;
        plugin->onDestroy = nativeClose;
        insideDawClose = true;
        processor->releaseResources();
        juce::AudioBuffer<float> stopped (2, 64); juce::MidiBuffer midi;
        for (int c = 0; c < 2; ++c) for (int s = 0; s < 64; ++s) stopped.setSample (c, s, 1);
        host->processBlock (stopped, midi, nullptr);
        check (stopped.getSample (0, 0) == 1, "Audio stops before deferred native deactivation");
        panel.reset();
        processor.reset();
        host.reset();
        insideDawClose = false;
        check (nativeCalls == 0, "No native release, editor deletion or processor deletion runs in the DAW close stack");
        waitFor ([&] { return nativeCalls == 3; });
    }
    {
        auto host = PluginHost::createShared(); addFormat (*host); host->prepareToPlay (48000, 64);
        auto d = description ("Audio awaiting UI at close", 497); d.category = "UiThreadCleanup";
        add (*host, d);
        auto* plugin = &effect ("Audio awaiting UI at close");
        std::atomic<bool> entered { false }, finished { false };
        juce::WaitableEvent resume;
        bool destroyed = false;
        plugin->onProcess = [&]
        {
            entered.store (true);
            check (resume.wait (2000), "Shutdown keeps UI dispatch available to an in-flight native audio block");
        };
        plugin->onDestroy = [&] { destroyed = true; };
        std::thread audio ([host, &finished]
        {
            juce::AudioBuffer<float> buffer (2, 64); buffer.clear(); juce::MidiBuffer midi;
            host->processBlock (buffer, midi, nullptr);
            finished.store (true);
        });
        waitFor ([&] { return entered.load(); });
        // The audio block owns the chain lock and cannot finish until a later
        // UI callback runs. Neither close nor its first cleanup callback may
        // wait on that lock and prevent the later callback from running.
        host->releaseResources(); host->shutdown(); host.reset();
        juce::MessageManager::callAsync ([&] { resume.signal(); });
        waitFor ([&] { return finished.load(); }); audio.join();
        waitFor ([&] { return destroyed; });
    }
    {
        auto host = PluginHost::createShared(); addFormat (*host); host->prepareToPlay (48000, 64);
        add (*host, description ("Reopened native view", 498));
        auto* original = &effect ("Reopened native view");
        auto panel = std::make_unique<HostedEditorContainer> (*host, 0);
        panel.reset();
        check (original->editorCount == 1, "Closing a DAW window detaches its native editor before deferred destruction");
        panel = std::make_unique<HostedEditorContainer> (*host, 0);
        check (original->editorCount == 1, "Immediate reopen never creates two native editors for the same processor");
        panel.reset();
        host->removePluginById (host->getPluginId (0));
        undo (*host);
        check (effect ("Reopened native view").editorCount == 0,
               "Remove and Undo during retirement safely reload settings and close the old view");
        host->shutdown();
        waitFor ([&] { return host->getNumPlugins() == 0; });
    }
    {
        // A DAW can wait for an unload worker while its UI cannot dispatch.
        // With synchronous native destructors on that worker this deadlocks.
        std::vector<std::shared_ptr<PluginHost>> session;
        for (int i = 0; i < 8; ++i)
        {
            auto host = PluginHost::createShared(); addFormat (*host); host->prepareToPlay (48000, 64);
            const auto name = "Closing active " + std::to_string (i);
            auto d = description (name.c_str(), 500 + i); d.category = "UiThreadCleanup";
            add (*host, d);
            const auto cachedName = "Closing cached " + std::to_string (i);
            d = description (cachedName.c_str(), 520 + i); d.category = "UiThreadCleanup";
            add (*host, d); host->removePluginById (host->getPluginId (1));
            auto* plugin = &effect (name.c_str());
            auto* target = host.get();
            plugin->onRelease = [plugin, target]
            {
                check (plugin->getPlayHead() == nullptr && target->createState().getNumChildren() == 0,
                       "Closing effects have no stale playhead and perform no state save");
            };
            session.push_back (std::move (host));
        }
        const auto destroyed = TestEffect::destroyed;
        const auto remaining = TestEffect::created - destroyed;
        TestEffect::forbidStateCalls = true;
        std::atomic<bool> finished { false };
        std::thread unload ([owners = std::move (session), &finished] () mutable
        {
            owners.clear();
            finished.store (true);
        });
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (2);
        // Do not pump UI messages here: the worker must return independently.
        while (! finished.load() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::yield();
        check (finished.load(), "Session unload worker returns without waiting for UI cleanup");
        unload.join();
        check (TestEffect::destroyed == destroyed, "Native destruction waits for the UI, not the unload worker");
        waitFor ([&] { return TestEffect::destroyed == destroyed + remaining; });
        check (TestEffect::created == TestEffect::destroyed, "Active and Undo-cached session instances all released");
        TestEffect::forbidStateCalls = false;
    }
    {
        auto processor = std::make_unique<DCCIAudioProcessor>();
        auto viewed = processor->getSharedPluginHost(); addFormat (*viewed); viewed->prepareToPlay (48000, 64);
        auto d = description ("Viewed closing channel", 550); d.category = "UiThreadCleanup"; add (*viewed, d);
        HostedEditorContainer panel (*viewed, processor->getChannelId()); panel.setSize (650, 500);
        auto* plugin = &effect ("Viewed closing channel");
        check (plugin->editorCount == 1, "Another channel view retains the native editor before unload");
        bool editorClosed = false, processorReleased = false;
        plugin->onEditorClose = [&] { editorClosed = true; };
        plugin->onRelease = [&, plugin]
        {
            check (editorClosed && plugin->editorCount == 0 && plugin->getPlayHead() == nullptr,
                   "Native editor closes and playhead detaches before processor release");
            processorReleased = true;
            // A plugin can call back into its host during native deactivation.
            check (viewed->createState().getNumChildren() == 0, "Shutdown does not re-enter state serialization");
        };
        const auto channelId = processor->getChannelId();
        ChannelRegistry::get().copyEffects (viewed->createState(), "Closing session");
        check (ChannelRegistry::get().hasCopiedEffects(), "Session clipboard populated before unload");
        std::atomic<bool> finished { false };
        std::thread unload ([owner = std::move (processor), &finished] () mutable
        {
            // Models hosts that unload while holding the UI lock. Native
            // callSync from this thread cannot run until the lock is released.
            juce::MessageManagerLock uiLock;
            owner.reset();
            finished.store (true);
        });
        waitFor ([&] { return finished.load(); }); unload.join();
        waitFor ([&] { return viewed->getNumPlugins() == 0 && processorReleased; });
        check (viewed->isShuttingDown() && ! viewed->canUndo() && ! viewed->canRedo()
               && ChannelRegistry::get().find (channelId) == std::nullopt,
               "An externally viewed host shuts down when its owning DAW processor unloads");
    }
    {
        auto host = PluginHost::createShared(); addFormat (*host); host->prepareToPlay (48000, 64);
        auto d = description ("Reentrant release", 560); d.category = "UiThreadCleanup"; add (*host, d);
        auto* plugin = &effect ("Reentrant release");
        bool released = false;
        plugin->onRelease = [&]
        {
            released = true;
            check (host->createState().getNumChildren() == 1, "Resource release keeps the chain lock available to reentrant callbacks");
            host->restoreStateAsync (juce::ValueTree ("DCCI_HOST"));
            pump (10);
            check (host->getNumPlugins() == 1, "Project replacement defers until resource release unwinds");
        };
        host->releaseResources();
        waitFor ([&] { return released && ! host->isBusy() && host->getNumPlugins() == 0; });
        check (released && host->getNumPlugins() == 0, "Deferred project load finishes after resource release");
    }
    {
        auto host = PluginHost::createShared(); addFormat (*host); host->prepareToPlay (48000, 64);
        auto d = description ("Background release", 561); d.category = "UiThreadCleanup"; add (*host, d);
        const auto releases = TestEffect::releases;
        std::thread release ([host] { host->releaseResources(); }); release.join();
        check (TestEffect::releases == releases, "Background resource release returns before native UI deactivation");
        host->prepareToPlay (96000, 128);
        const auto afterPrepare = TestEffect::releases; pump (40);
        check (TestEffect::releases == afterPrepare, "A delayed release cannot deactivate a newer playback configuration");
        std::thread stop ([host] { host->releaseResources(); }); stop.join();
        waitFor ([&] { return TestEffect::releases > afterPrepare; });
        const auto afterRelease = TestEffect::releases;
        host->releaseResources();
        pump (40);
        check (TestEffect::releases == afterRelease, "Repeated release does not deactivate the same instance twice");
    }
    {
        auto host = PluginHost::createShared(); auto& format = addFormat (*host); host->prepareToPlay (48000, 64);
        auto d = description ("Late add", 570); d.category = "UiThreadCleanup";
        format.delayNext = true; bool called = false;
        host->addPluginAsync (d, [&] (bool, const auto&) { called = true; });
        waitFor ([&] { return bool (format.delayed); });
        host->shutdown(); format.completeDelayed(); pump (40);
        check (! called && host->getNumPlugins() == 0, "An in-flight add cannot revive an unloading channel or call its closed UI");
        host->restoreStateAsync (juce::ValueTree ("DCCI_HOST"));
        host->shutdown(); pump (40);
        check (host->getNumPlugins() == 0, "Shutdown is idempotent and ignores late project requests");
    }
    {
        auto host = PluginHost::createShared(); auto& format = addFormat (*host);
        auto d = description ("Late background add", 571); d.category = "UiThreadCleanup";
        format.delayNext = true; bool called = false;
        host->addPluginAsync (d, [&] (bool, const auto&) { called = true; });
        waitFor ([&] { return bool (format.delayed); });
        // Model AUv3's OS-owned completion surviving destruction of its format.
        auto completion = std::move (format.delayed);
        std::weak_ptr<PluginHost> closed = host;
        host->shutdown(); host.reset();
        waitFor ([&] { return closed.expired(); });
        check (closed.expired(), "An in-flight native completion does not retain a closed channel");
        const auto destroyed = TestEffect::destroyed;
        std::atomic<bool> finished { false };
        std::thread loader ([callback = std::move (completion), d, &finished] () mutable
        {
            callback (std::make_unique<TestEffect> (d), {});
            finished.store (true);
        });
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (2);
        while (! finished.load() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::yield();
        check (finished.load(), "Late native loader returns without waiting for UI disposal");
        loader.join();
        check (! called && TestEffect::destroyed == destroyed,
               "A closed channel suppresses late callbacks and defers native destruction");
        waitFor ([&] { return TestEffect::destroyed == destroyed + 1; });
        check (! called, "Background completion cannot call the closed channel's UI");
    }
    {
        auto host = PluginHost::createShared(); auto& format = addFormat (*host);
        juce::ValueTree copy ("DCCI_HOST");
        for (int i = 0; i < 2; ++i)
        {
            auto d = description (i == 0 ? "Staged close" : "Delayed close", 580 + i); d.category = "UiThreadCleanup";
            juce::ValueTree item ("EFFECT"); item.setProperty ("pluginDescription", d.createXml()->toString(), nullptr);
            copy.addChild (item, -1, nullptr);
        }
        format.delayName = "Delayed close"; bool called = false;
        host->pasteEffectsAsync (copy, [&] (bool, const auto&) { called = true; });
        waitFor ([&] { return bool (format.delayed); });
        check (TestEffect::live.count ("Staged close") == 1, "Paste has a staged instance before unload");
        host->shutdown();
        waitFor ([&] { return TestEffect::live.count ("Staged close") == 0; });
        check (TestEffect::live.count ("Staged close") == 0, "Shutdown promptly releases staged paste processors");
        auto completion = std::move (format.delayed);
        auto delayedDescription = format.delayedDescription;
        std::weak_ptr<PluginHost> closed = host;
        host.reset();
        waitFor ([&] { return closed.expired(); });
        check (closed.expired(), "Paste completion does not keep its closed channel alive");
        completion (std::make_unique<TestEffect> (delayedDescription), {}); pump (40);
        check (! called && TestEffect::live.count ("Delayed close") == 0,
               "Late paste completion cannot publish or call a destroyed channel");
    }
    {
        auto host = PluginHost::createShared(); addFormat (*host); add (*host, description ("Closing during Undo", 590));
        auto* plugin = &effect ("Closing during Undo"); edit (*plugin, 0.7f);
        bool requested = false, completedCallback = false;
        plugin->gain->onSet = [&]
        {
            if (requested) return;
            requested = true; host->shutdown(); pump (10);
            check (host->getNumPlugins() == 1, "Shutdown defers destruction until a native Undo setter returns");
        };
        host->undoAsync ([&] (bool, const auto&) { completedCallback = true; });
        waitFor ([&] { return host->getNumPlugins() == 0; });
        check (requested && ! completedCallback && ! host->canUndo(), "Shutdown during history replay cancels its late UI callback");
    }
    {
        auto host = PluginHost::createShared(); addFormat (*host); host->prepareToPlay (48000, 64);
        add (*host, description ("Rejected close release", 591));
        effect ("Rejected close release").rejectRelease = true;
        host->shutdown();
        // Logical detachment precedes incremental native destruction.
        waitFor ([&] { return host->getNumPlugins() == 0 && TestEffect::live.count ("Rejected close release") == 0; });
        check (host->getNumPlugins() == 0 && TestEffect::live.count ("Rejected close release") == 0,
               "A throwing resource-release callback does not prevent the remaining unload sequence");
    }
    {
        auto host = PluginHost::createShared(); addFormat (*host); host->prepareToPlay (48000, 128);
        add (*host, description ("Linked controls", 610));
        const auto id = host->getPluginId (0); auto& fx = effect ("Linked controls");
        const auto controls = host->getPluginControls (id);
        check (controls.size() == 2 && controls[0].id == "id:gain" && controls[1].id == "id:tone", "Native controllable parameters have stable assignment IDs");
        juce::String error;
        auto panel = DCCIControlKeys::createPanel (*host, id, 0);
        check (panel != nullptr, "Link Controls content can be constructed without a native popup");
        const auto findControl = [&] (const juce::String& name)
        {
            for (auto* child : panel->getChildren()) if (child->getComponentID() == name) return dynamic_cast<juce::ComboBox*> (child);
            return static_cast<juce::ComboBox*> (nullptr);
        };
        check (findControl ("assignLead") && findControl ("assignFollow") && findControl ("linkDirection"), "Assignment window exposes both native parameter menus and direction");
        findControl ("assignLead")->setSelectedId (1, juce::sendNotificationSync);
        findControl ("assignFollow")->setSelectedId (2, juce::sendNotificationSync);
        findControl ("linkDirection")->setSelectedId (2, juce::sendNotificationSync);
        check (host->getControlLink (id, 0).enabled && host->getControlLink (id, 0).opposite, "Assignment UI enables the first complete inverse link");
        renderFeaturePreview (*panel, "DCC-I-1.0.3-link-controls.png");
        { juce::SharedResourcePointer<DCCIUiPreferences> preferences; preferences->setLanguage (5); pump();
          renderFeaturePreview (*panel, "DCC-I-1.0.3-link-controls-chinese.png"); preferences->setLanguage (0); pump(); }
        ControlLinks::Assignment link { "id:gain", "id:tone", true, true };
        check (host->setControlLink (id, 0, link, error), "Opposite-direction link is assignable");
        fx.gain->beginChangeGesture(); fx.gain->setValueNotifyingHost (.75f); fx.gain->endChangeGesture(); pump (90);
        check (std::abs (fx.tone->getValue() - .25f) < 1e-6f, "Lead movement moves Follow by equal opposite normalized travel");
        undo (*host); check (fx.gain->getValue() == .5f && fx.tone->getValue() == .5f, "Linked gesture Undo restores both controls together");
        redo (*host); check (fx.gain->getValue() == .75f && fx.tone->getValue() == .25f, "Linked gesture Redo restores both controls together");
        fx.tone->setValueNotifyingHost (.6f); pump (350);
        check (fx.gain->getValue() == .75f, "Manual Follow movement never moves Lead");
        check (host->toggleControlLink (id, 0, error), "Configured link can be disabled");
        edit (fx, .9f); check (fx.tone->getValue() == .6f, "Disabled link does not move Follow");
        check (! host->setControlLink (id, 1, { "id:tone", "id:gain", false, true }, error), "Feedback cycles are rejected before activation");
        link.opposite = false; link.enabled = true;
        check (host->setControlLink (id, 0, link, error), "Same-direction link is assignable");
        edit (fx, .8f); check (std::abs (fx.tone->getValue() - .5f) < 1e-6f, "Same-direction link follows relative movement");
        for (int slot = 1; slot < 4; ++slot)
            check (host->setControlLink (id, slot, { "id:gain", "id:tone", slot % 2 != 0, false }, error), "All four slots can store independent assignments");
        check (host->setControlLink (id, 1, {}, error), "Clear removes a slot's assignment");
        host->setChainLayout (1);
        auto s = host->getPreSpaceSettings(); s.open = true; s.deesser = true; s.filters = true;
        s.frequency = 5343; s.threshold = -35; s.hpPreset = 3; s.hpFrequency = 210; s.hpSlope = 20;
        s.lpPreset = 6; s.lpFrequency = 10000; s.lpOrder = 3; s.lpSlope = 44;
        host->setPreSpaceSettings (s);
        check (host->getLatencySamples() == 0, "Pre-Space FX adds no buffering latency");
        const auto saved = host->createStateForHost();
        check (saved.getProperty ("chainLayout") == juce::var (1) && saved.getProperty ("preSpace").toString().contains ("5343"), "Worker-safe save immediately includes built-in edits");
        auto clone = PluginHost::createShared(); addFormat (*clone); clone->restoreStateAsync (saved);
        waitFor ([&] { return ! clone->isBusy(); });
        const auto cloneId = clone->getPluginId (0);
        check (clone->getChainLayout() == 1 && clone->getPreSpaceSettings() == PreSpaceFX::sanitise (s), "Project reopen restores local layout and all Pre-Space controls");
        for (int slot = 0; slot < 4; ++slot)
            check (clone->getControlLink (cloneId, slot) == host->getControlLink (id, slot), "All four parameter links survive project reopen");
        DCCIControlKeys::arm (*host, id);
        check (DCCIControlKeys::keyPressed (juce::KeyPress ('1', 0, 0)) && ! host->getControlLink (id, 0).enabled, "Keyboard 1 toggles the armed effect's first link");
        DCCIControlKeys::arm (*clone, cloneId);
        check (! DCCIControlKeys::armed (*host, id) && DCCIControlKeys::armed (*clone, cloneId), "Arming a second instance immediately replaces the keyboard target");
        check (DCCIControlKeys::keyPressed (juce::KeyPress ('1', 0, 0)) && ! clone->getControlLink (cloneId, 0).enabled
               && ! host->getControlLink (id, 0).enabled, "Only the armed instance responds to keyboard slots");
        DCCIControlKeys::arm (*clone, cloneId); panel.reset();
        auto metadata = host->createState(); metadata.setProperty ("chainLayout", 0, nullptr);
        const auto gets = TestEffect::stateGets, sets = TestEffect::stateSets, preparations = TestEffect::preparations;
        run ([&] (auto callback) { host->synchroniseRemoteState (metadata, callback); });
        check (host->getChainLayout() == 0 && TestEffect::stateGets == gets && TestEffect::stateSets == sets
               && TestEffect::preparations == preparations, "Remote presentation-only edits keep native DSP running without private state calls");
        clone->shutdown(); host->shutdown(); pump (100);
    }
    {
        auto host = PluginHost::createShared(); addFormat (*host);
        host->prepareToPlay (48000, 128, juce::AudioChannelSet::create7point1());
        auto d = description ("Allocated lanes", 611); d.category = "MemoryFixture";
        add (*host, d); const auto id = host->getPluginId (0);
        waitFor ([&] { return TestEffect::liveAllocationBytes == 5 * 1024 * 1024; });
        const auto allocated = TestEffect::liveAllocationBytes;
        check (allocated == 5 * 1024 * 1024, "Surround routing keeps centre and LFE separate, using five native banks for eight channels");
        host->removePluginById (id);
        waitFor ([&] { return TestEffect::liveAllocationBytes == 0; });
        check (host->canUndo(), "Removed multichannel bank retains an Undo step without native allocations");
        undo (*host);
        waitFor ([&] { return TestEffect::liveAllocationBytes == allocated; });
        check (TestEffect::liveAllocationBytes == allocated && host->getPluginId (0) == id, "Structural Undo reloads the whole multichannel bank on demand");
        redo (*host); waitFor ([&] { return TestEffect::liveAllocationBytes == 0; });
        host->shutdown(); pump (100);
    }
    pump (40);
    check (TestEffect::created == TestEffect::destroyed, "All history, layout and unload instances are released");
    check (! ChannelRegistry::get().hasCopiedEffects(), "Closing the last channel releases the session clipboard");
    std::cout << "History, stereo buses, UI-thread unload, cached/staged teardown, reentrant release and session-close checks passed.\n";
}
