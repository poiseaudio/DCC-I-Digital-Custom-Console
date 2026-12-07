#include "../Source/PluginHost.h"
#include "../Source/HostedEditorContainer.h"
#include "../Source/ChannelRegistry.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <set>

namespace
{
bool backendOnly = false;
void check (bool ok, const char* message) { if (! ok) throw std::runtime_error (message); }
void near (float actual, float expected, const char* message) { check (std::abs (actual - expected) < 0.0001f, message); }
void pump (int ms = 70) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template <typename Operation> void run (Operation operation, bool expected = true)
{
    bool done = false, ok = false; juce::String error;
    operation ([&] (bool result, const juce::String& message) { done = true; ok = result; error = message; });
    const auto end = juce::Time::getMillisecondCounterHiRes() + 4000;
    while (! done && juce::Time::getMillisecondCounterHiRes() < end) pump (5);
    check (done && ok == expected, "Settings operation returned the expected result");
    check (ok || error.isNotEmpty(), "Rejected settings operation explains the failure"); pump();
}
struct Effect final : juce::AudioPluginInstance
{
    explicit Effect (juce::PluginDescription d)
        : AudioPluginInstance (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true).withOutput ("Out", juce::AudioChannelSet::stereo(), true)), description (std::move (d))
    {
        auto g = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "gain", 1 }, "Gain", 0, 1, 0.5f);
        gain = g.get(); addHostedParameter (std::move (g));
        auto t = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "tone", 1 }, "Tone", 0, 1, 0.5f);
        tone = t.get(); addHostedParameter (std::move (t));
        live.insert (this);
    }
    ~Effect() override { jassert (editors == 0); live.erase (this); }
    static inline std::set<const Effect*> live;
    juce::PluginDescription description;
    juce::AudioParameterFloat *gain = nullptr, *tone = nullptr;
    int privatePreset = 0, gets = 0, sets = 0, editors = 0;
    bool rejectGet = false, rejectSet = false;
    static inline std::atomic<bool> slowState { false };
    static inline bool forbidState = false;
    static inline std::atomic<unsigned> stateEpoch { 0 }, nextStateEpoch { 0 };
    void fillInPluginDescription (juce::PluginDescription& d) const override { d = description; }
    const juce::String getName() const override { return description.name; }
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void prepareToPlay (double, int) override {} void releaseResources() override {}
    using AudioPluginInstance::processBlock;
    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override { audio.applyGain (gain->get()); }
    bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {} const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    struct Editor final : juce::AudioProcessorEditor
    {
        explicit Editor (Effect& e) : AudioProcessorEditor (&e), effect (e) { ++effect.editors; setSize (400, 260); }
        ~Editor() override { --effect.editors; }
        Effect& effect;
    };
    juce::AudioProcessorEditor* createEditor() override { return new Editor (*this); }
    void getStateInformation (juce::MemoryBlock& block) override
    {
        check (! forbidState, "Undo/Redo must not call native state getters"); ++gets;
        if (rejectGet) throw std::runtime_error ("Copy rejected");
        const auto epoch = ++nextStateEpoch; stateEpoch.store (epoch);
        const auto stateCall = juce::ScopeGuard ([] { stateEpoch.store (0); });
        if (slowState.load()) std::this_thread::sleep_for (std::chrono::milliseconds (30));
        juce::MemoryOutputStream stream (block, false);
        stream.writeFloat (gain->get()); stream.writeFloat (tone->get()); stream.writeInt (privatePreset);
    }
    void setStateInformation (const void* bytes, int size) override
    {
        check (! forbidState, "Undo/Redo must not call native state setters"); ++sets;
        if (rejectSet || size != 12) throw std::runtime_error ("Paste rejected");
        const auto epoch = ++nextStateEpoch; stateEpoch.store (epoch);
        const auto stateCall = juce::ScopeGuard ([] { stateEpoch.store (0); });
        if (slowState.load()) std::this_thread::sleep_for (std::chrono::milliseconds (30));
        juce::MemoryInputStream stream (bytes, static_cast<std::size_t> (size), false);
        *gain = stream.readFloat(); *tone = stream.readFloat(); privatePreset = stream.readInt();
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
    }
};
struct Format final : juce::AudioPluginFormat
{
    Effect* newest = nullptr; int created = 0;
    bool rejectNextSet = false, rejectNextLoad = false, delayNext = false;
    PluginCreationCallback delayed; juce::PluginDescription delayedDescription;
    juce::String getName() const override { return "SettingsTest"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& id) override { return id; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; } bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
    void createPluginInstance (const juce::PluginDescription& d, double, int, PluginCreationCallback cb) override
    {
        if (delayNext) { delayNext = false; delayedDescription = d; delayed = std::move (cb); return; }
        if (rejectNextLoad) { rejectNextLoad = false; cb ({}, "Missing binary"); return; }
        auto e = std::make_unique<Effect> (d); newest = e.get(); ++created;
        newest->rejectSet = rejectNextSet; rejectNextSet = false; cb (std::move (e), {});
    }
    void finishDelayed() { auto cb = std::move (delayed); createPluginInstance (delayedDescription, 48000, 32, std::move (cb)); }
};
Format& addFormat (PluginHost& host)
{
    auto f = std::make_unique<Format>(); auto& ref = *f; host.getFormatManager().addFormat (std::move (f)); host.prepareToPlay (48000, 32); return ref;
}
juce::PluginDescription description (int id)
{
    juce::PluginDescription d; d.name = "Effect " + juce::String (id); d.pluginFormatName = "SettingsTest";
    d.fileOrIdentifier = "fixture/" + juce::String (id); d.uniqueId = id; d.manufacturerName = "Test Effects";
    d.numInputChannels = d.numOutputChannels = 2; return d;
}
Effect* add (PluginHost& host, Format& format, int id) { run ([&] (auto cb) { host.addPluginAsync (description (id), cb); }); return format.newest; }
juce::Component* child (juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id) return &root;
    for (auto* c : root.getChildren()) if (auto* result = child (*c, id)) return result;
    return nullptr;
}
juce::AccessibilityHandler* menuItem (juce::Component& root, const juce::String& title)
{
    if (auto* handler = root.getAccessibilityHandler(); handler && handler->getTitle() == title) return handler;
    for (auto* c : root.getChildren()) if (auto* item = menuItem (*c, title)) return item;
    return nullptr;
}
void chooseSettings (PluginHost& host, HostedEditorContainer& panel, std::uint64_t id, const juce::String& item, bool enabled = true)
{
    auto* button = dynamic_cast<juce::TextButton*> (child (panel, "effectSettings-" + juce::String (id)));
    check (button && button->onClick, "Actual wrapper menu button is actionable");
    if (backendOnly)
    {
        // The separate native-popup suite checks accessibility when a display
        // exists. This suite can still verify private-state/Undo semantics on
        // a headless build server, using the same public host operations.
        auto& registry = ChannelRegistry::get();
        if (item == "Copy settings")
        {
            juce::String error; const auto state = host.copyPluginSettings (id, error);
            check (state.isValid() && error.isEmpty(), "Headless settings copy succeeded");
            registry.copyPluginSettings (state, "Test effect");
        }
        else
        {
            const auto state = registry.copiedPluginSettings();
            check (state && host.canPastePluginSettings (id, state->state) == enabled, "Headless paste availability agrees with the menu contract");
            if (enabled) run ([&] (auto cb) { host.pastePluginSettingsAsync (id, state->state, cb); });
        }
        return;
    }
    button->onClick(); pump (20);
    auto* menu = juce::Component::getCurrentlyModalComponent(); check (menu != nullptr, "Wrapper opens its popup menu");
    auto* action = menuItem (*menu, item); check (action != nullptr, "Settings menu contains the requested action");
    check (action->getActions().invoke (juce::AccessibilityActionType::press) == enabled, "Menu enables Copy/Paste only when applicable");
    if (! enabled) juce::PopupMenu::dismissAllActiveMenus();
    pump (150);
}
void edit (Effect& e, float gain) { e.gain->beginChangeGesture(); e.gain->setValueNotifyingHost (gain); e.gain->endChangeGesture(); pump(); }
}
int main (int argc, char** argv)
{
    backendOnly = argc > 1 && juce::String (argv[1]) == "--headless";
    juce::ScopedJuceInitialiser_GUI gui;
    if (! backendOnly && juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
    { std::cout << "Native per-effect Copy/Paste popup tests skipped: no connected display.\n"; return 77; }
    const auto fixture = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCISettings", {}, false);
    fixture.createDirectory(); setenv ("DCCI_TEST_ROOT", fixture.getFullPathName().toRawUTF8(), 1);
    const auto cleanup = juce::ScopeGuard ([&] { fixture.deleteRecursively(); });
    try
    {
        {
            PluginHost source, destination; auto& sf = addFormat (source); auto& df = addFormat (destination);
            auto* from = add (source, sf, 11); auto* uncopied = add (source, sf, 12);
            auto* before = add (destination, df, 10); auto* target = add (destination, df, 11); auto* after = add (destination, df, 12);
            const auto originalId = destination.getPluginId (1), beforeId = destination.getPluginId (0), afterId = destination.getPluginId (2);
            edit (*from, 0.3f); *from->tone = 0.8f; from->privatePreset = 73; pump (300);
            *target->gain = 0.2f; *target->tone = 0.1f; target->privatePreset = 42;
            destination.setPluginBypassedById (originalId, true); destination.setMasterBypassed (true); pump();
            HostedEditorContainer panel (destination, 0), sourcePanel (source, 0); panel.setSize (650, 500); sourcePanel.setSize (650, 500);
            auto* firstEditor = before->getActiveEditor(); auto* lastEditor = after->getActiveEditor();
            for (int i = 0; i < 3; ++i)
            {
                auto* settings = dynamic_cast<juce::TextButton*> (child (panel, "effectSettings-" + juce::String (destination.getPluginId (i))));
                check (settings && settings->isVisible() && settings->getButtonText().isEmpty()
                       && settings->getTooltip().startsWith ("Plugin options:"), "Every wrapper exposes the gear settings menu");
                check (settings->getWidth() >= 30 && settings->getX() >= 0, "Gear fits the compact wrapper header");
                check (settings->getTooltip().contains ("copy or paste settings"), "Wrapper explains its per-plugin action");
            }
            auto& registry = ChannelRegistry::get(); registry.copyEffects (source.createState(), "Channel copy");
            const auto chainClipboard = registry.copiedEffects()->state;
            const auto revision = source.getStateRevision(); const auto undoName = source.getUndoDescription();
            const auto unrelatedGets = uncopied->gets; juce::String error;
            auto copied = source.copyPluginSettings (source.getPluginId (0), error);
            check (copied.hasType ("EFFECT") && ! copied.hasProperty ("bypassed") && error.isEmpty(), "Copy captures one effect's full current state without bypass");
            check (uncopied->gets == unrelatedGets, "Copy does not enter other effects' native getters");
            pump(); check (source.getStateRevision() == revision && source.getUndoDescription() == undoName, "Copy adds no edit and does not dirty the project");
            chooseSettings (source, sourcePanel, source.getPluginId (0), "Copy settings");
            check (registry.copiedPluginSettings() && registry.copiedPluginSettings()->state.isEquivalentTo (copied), "Real Copy menu captures settings into the clipboard");
            auto detached = registry.copiedPluginSettings(); detached->state.setProperty ("pluginState", "changed", nullptr);
            check (registry.copiedPluginSettings()->state.isEquivalentTo (copied), "Clipboard is immutable across callers");
            check (registry.copiedEffects()->state.isEquivalentTo (chainClipboard), "Per-plugin copy preserves the channel clipboard");
            check (destination.canPastePluginSettings (originalId, copied) && ! destination.canPastePluginSettings (beforeId, copied), "Paste accepts the same plugin only");
            auto wrongFormat = copied.createCopy(); auto wd = description (11); wd.pluginFormatName = "OtherFormat";
            wrongFormat.setProperty ("pluginDescription", wd.createXml()->toString(), nullptr);
            check (! destination.canPastePluginSettings (originalId, wrongFormat), "AU/VST3 or other format mismatches are rejected");
            chooseSettings (destination, panel, beforeId, "Paste settings", false);
            run ([&] (auto cb) { destination.pastePluginSettingsAsync (beforeId, copied, cb); }, false);
            chooseSettings (destination, panel, originalId, "Paste settings");
            check (! destination.isBusy(), "Real Paste menu completes the selected-effect replacement");
            auto* pasted = df.newest; const auto pastedId = destination.getPluginId (1);
            near (pasted->gain->get(), 0.3f, "Paste restores gain"); near (pasted->tone->get(), 0.8f, "Paste restores additional controls");
            check (pasted->privatePreset == 73, "Paste restores private/native preset state");
            check (destination.getNumPlugins() == 3 && destination.getPluginId (0) == beforeId && destination.getPluginId (2) == afterId, "Paste retains chain order and unrelated effect identities");
            check (destination.isPluginBypassedById (pastedId) && destination.isMasterBypassed(), "Destination effect/master bypass are retained");
            check (before->getActiveEditor() == firstEditor && after->getActiveEditor() == lastEditor && pasted->editors == 1 && ! Effect::live.contains (target), "Only the replaced editor changes; replacement is shown immediately");
            check (destination.getUndoDescription() == "Paste plugin settings", "Paste creates one named Undo action");
            const auto created = df.created;
            run ([&] (auto cb) { destination.undoAsync (cb); });
            auto* undone = df.newest;
            check (destination.getPluginId (1) == originalId && undone->privatePreset == 42 && undone->editors == 1, "Undo reloads the old private state and shows its native editor");
            near (undone->gain->get(), 0.2f, "Undo restores the original gain");
            const auto undoSave = destination.createStateForHost(); juce::MemoryBlock undoBlob;
            undoBlob.fromBase64Encoding (undoSave.getChild (1).getProperty ("pluginState").toString());
            juce::MemoryInputStream undoStream (undoBlob, false); undoStream.readFloat(); undoStream.readFloat();
            check (undoStream.readInt() == 42, "DAW saves immediately after Undo retain the exact previous private preset");
            run ([&] (auto cb) { destination.redoAsync (cb); });
            pasted = df.newest;
            check (destination.getPluginId (1) == pastedId && pasted->privatePreset == 73 && df.created == created + 2, "Redo reloads the replacement from settings without retaining an inactive processor");
            from->rejectGet = true;
            check (! source.copyPluginSettings (source.getPluginId (0), error).isValid() && error.isNotEmpty(), "Rejected copy reports failure instead of copying stale settings");
            check (registry.copiedPluginSettings()->state.isEquivalentTo (copied), "Rejected copy retains the previous clipboard"); from->rejectGet = false;
            const auto historyName = destination.getUndoDescription(); auto* pastedEditor = pasted->getActiveEditor();
            df.rejectNextSet = true; run ([&] (auto cb) { destination.pastePluginSettingsAsync (pastedId, copied, cb); }, false);
            df.rejectNextLoad = true; run ([&] (auto cb) { destination.pastePluginSettingsAsync (pastedId, copied, cb); }, false);
            auto invalid = copied.createCopy(); invalid.setProperty ("pluginState", "!!!!", nullptr);
            run ([&] (auto cb) { destination.pastePluginSettingsAsync (pastedId, invalid, cb); }, false);
            check (destination.getPluginId (1) == pastedId && pasted->getActiveEditor() == pastedEditor && destination.getUndoDescription() == historyName, "Failed pastes retain destination state/editor/history");
            edit (*from, 0.9f); from->privatePreset = 99; source.clearPlugins();
            destination.setMasterBypassed (false); destination.setPluginBypassedById (pastedId, false); pump();
            std::atomic<bool> stop { false }; std::atomic<int> blocks { 0 }, dry { 0 }, dryDuringState { 0 };
            std::thread audio ([&]
            {
                juce::AudioBuffer<float> buffer (2, 32); juce::MidiBuffer midi;
                while (! stop.load())
                {
                    for (int c = 0; c < 2; ++c) for (int s = 0; s < 32; ++s) buffer.setSample (c, s, 1);
                    const auto stateBefore = Effect::stateEpoch.load();
                    destination.processBlock (buffer, midi, nullptr);
                    if (buffer.getSample (0, 0) > 0.99f)
                    {
                        ++dry;
                        if (stateBefore != 0 && stateBefore == Effect::stateEpoch.load()) ++dryDuringState;
                    }
                    ++blocks;
                }
            });
            Effect::slowState.store (true);
            try { run ([&] (auto cb) { destination.pastePluginSettingsAsync (pastedId, copied, cb); }); }
            catch (...) { stop.store (true); audio.join(); throw; }
            Effect::slowState.store (false); stop.store (true); audio.join();
            check (blocks.load() > 0 && dryDuringState.load() == 0, "Native settings getters/setters never hold the audio lock or suspend processing");
            std::cout << "Settings staging during " << blocks.load() << " audio blocks; dry blocks: " << dry.load() << "; during native state calls: " << dryDuringState.load() << '\n';
            auto* latest = df.newest; near (latest->gain->get(), 0.3f, "Source removal does not alter copied controls");
            check (latest->privatePreset == 73, "Source removal does not alter copied private state");
            auto saved = destination.createState(); PluginHost restored; auto& rf = addFormat (restored); restored.restoreStateAsync (saved);
            for (int i = 0; i < 10 && restored.isBusy(); ++i) pump();
            check (! restored.isBusy() && restored.getNumPlugins() == 3 && ! restored.canUndo(), "Pasted settings survive project state without live history");
            auto middle = restored.copyPluginSettings (restored.getPluginId (1), error); juce::MemoryBlock blob;
            blob.fromBase64Encoding (middle.getProperty ("pluginState").toString()); juce::MemoryInputStream stream (blob, false);
            near (stream.readFloat(), 0.3f, "Project reload retains pasted gain"); stream.readFloat();
            check (stream.readInt() == 73 && rf.created == 3, "Project reload retains private preset state");
            const auto currentId = destination.getPluginId (1); edit (*latest, 0.4f);
            run ([&] (auto cb) { destination.undoAsync (cb); }); near (latest->gain->get(), 0.3f, "Ordinary parameter history follows Paste");
            edit (*latest, 0.6f); check (! destination.canRedo() && destination.getPluginId (1) == currentId, "New edits drop abandoned Redo without replacing the effect");
        }
        pump();
        {
            auto host = PluginHost::createShared(); auto& format = addFormat (*host); add (*host, format, 11); juce::String error;
            auto copied = host->copyPluginSettings (host->getPluginId (0), error); format.delayNext = true; bool called = false;
            host->pastePluginSettingsAsync (host->getPluginId (0), copied, [&] (bool, const auto&) { called = true; });
            check (host->isBusy(), "Delayed paste marks the channel busy"); host->shutdown(); format.finishDelayed(); pump();
            check (! called && host->getNumPlugins() == 0, "Shutdown cancels the paste and its late callback");
        }
        pump(); std::cout << "Per-plugin settings regressions passed\n";
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
