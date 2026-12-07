#include "../Source/PluginProcessor.h"
#include "../Source/ChannelRegistry.h"
#include "../Source/Localisation.h"
#include "../Source/ConsoleLinkService.h"
#include "../Source/PluginRegistry.h"
#include "../Source/HostedEditorContainer.h"
#include "../Source/DCCILookAndFeel.h"
#include <iostream>
#include <stdexcept>
#include <thread>
#include <mutex>
namespace
{
void check (bool v, const char* message) { if (! v) throw std::runtime_error (message); }
void near (float a, float b, const char* m) { check (std::abs (a - b) < 1e-5f, m); }
void pump (int ms = 20) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template<class P> void wait (P predicate, const char* m)
{ const auto end = juce::Time::getMillisecondCounterHiRes() + 6000; while (! predicate() && juce::Time::getMillisecondCounterHiRes() < end) pump(); check (predicate(), m); }
struct Effect final : juce::AudioPluginInstance
{
    explicit Effect (int t) : AudioPluginInstance (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true).withOutput ("Out", juce::AudioChannelSet::stereo(), true)), type (t)
    { auto p = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "gain", 1 }, "Gain", juce::NormalisableRange<float> { 0.0f, 1.0f }, .5f); gain = p.get(); addHostedParameter (std::move (p));
      auto secondary = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "secondary", 1 }, "Secondary", juce::NormalisableRange<float> { 0, 1 }, .25f, juce::AudioParameterFloatAttributes().withAutomatable (false));
      extra = secondary.get(); addHostedParameter (std::move (secondary));
      auto readout = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "meter", 1 }, "Meter", juce::NormalisableRange<float> { 0, 1 }, 0, juce::AudioParameterFloatAttributes().withCategory (juce::AudioProcessorParameter::inputMeter));
      meter = readout.get(); addHostedParameter (std::move (readout)); ++alive; }
    ~Effect() override { --alive; }
    int type; bool brokenIdentity = false;
    juce::AudioParameterFloat *gain, *extra, *meter;
    inline static int alive = 0, editors = 0;
    const juce::String getName() const override { return "Same display name"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    { if (brokenIdentity) throw std::runtime_error ("fixture identity failure"); d.name = getName(); d.pluginFormatName = "GroupTest"; d.fileOrIdentifier = "group-" + juce::String (type); d.manufacturerName = "Fixture"; d.uniqueId = type; d.version = "1"; d.numInputChannels = d.numOutputChannels = 2; }
    void prepareToPlay (double, int) override {} void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override { b.applyGain (gain->get()); }
    double getTailLengthSeconds() const override { return 0; } bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; } void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& b) override { juce::MemoryOutputStream out (b, false); out.writeFloat (gain->get()); }
    void setStateInformation (const void* b, int n) override { if (n >= 4) { juce::MemoryInputStream in (b, static_cast<size_t> (n), false); gain->setValueNotifyingHost (in.readFloat()); } }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { ++editors; return new juce::GenericAudioProcessorEditor (*this); }
};
struct Format final : juce::AudioPluginFormat
{
    std::atomic<bool> holdNext { false };
    std::mutex heldMutex;
    std::function<void()> held;
    bool hasHeld() { const std::lock_guard<std::mutex> lock (heldMutex); return static_cast<bool> (held); }
    void finishHeld()
    { std::function<void()> finish; { const std::lock_guard<std::mutex> lock (heldMutex); finish = std::move (held); } check (static_cast<bool> (finish), "No held native load"); finish(); }
    juce::String getName() const override { return "GroupTest"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& s) override { return s; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; } bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
    void createPluginInstance (const juce::PluginDescription& d, double, int, PluginCreationCallback cb) override
    {
        if (holdNext.exchange (false))
        { const std::lock_guard<std::mutex> lock (heldMutex); held = [type = d.uniqueId, cb = std::move (cb)] { cb (std::make_unique<Effect> (type), {}); }; return; }
        cb (std::make_unique<Effect> (d.uniqueId), {});
    }
};
Format* setup (DCCIAudioProcessor& p)
{ auto format = std::make_unique<Format>(); auto* result = format.get(); p.getPluginHost().getFormatManager().addFormat (std::move (format)); p.prepareToPlay (48000, 64); return result; }
void add (DCCIAudioProcessor& p, int type)
{ juce::PluginDescription d; { Effect temp (type); temp.fillInPluginDescription (d); } bool done = false; p.getPluginHost().addPluginAsync (d, [&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); done = true; }); wait ([&] { return done && ! p.getPluginHost().isBusy(); }, "Load timeout"); }
struct View
{
    explicit View (DCCIAudioProcessor& p, int slot) : editor (p.getPluginHost().createHostedEditor (slot)) { check (editor != nullptr, "Editor missing"); }
    ~View() { editor->getAudioProcessor()->editorBeingDeleted (editor.get()); }
    Effect& effect() { return *dynamic_cast<Effect*> (editor->getAudioProcessor()); }
    float value() { return effect().gain->get(); }
    void set (float v) { effect().gain->setValueNotifyingHost (v); }
    std::unique_ptr<juce::AudioProcessorEditor> editor;
};
juce::String pluginOrder (DCCIAudioProcessor& processor)
{
    juce::String result;
    const auto state = processor.getPluginHost().createStateForHost();
    for (const auto& effect : state)
    {
        juce::PluginDescription description; auto xml = juce::parseXML (effect.getProperty ("pluginDescription").toString());
        if (xml) description.loadFromXml (*xml);
        result += (result.isEmpty() ? "" : ",") + juce::String (description.uniqueId);
    }
    return result;
}
int server (const juce::File& root)
{
    DCCIFiles::testRoot() = root;
    DCCIAudioProcessor a, b; setup (a); setup (b); add (a, 1); add (b, 1);
    auto& registry = ChannelRegistry::get(); registry.setManualName (a.getChannelId(), "Grouped DAW A"); registry.setManualName (b.getChannelId(), "Grouped DAW B");
    registry.setGroup (a.getChannelId(), 4); registry.setGroup (b.getChannelId(), 4); registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
    const auto until = juce::Time::getMillisecondCounterHiRes() + 32000;
    while (! root.getChildFile ("stop").exists() && juce::Time::getMillisecondCounterHiRes() < until)
    {
        pump (20); juce::ValueTree proof ("PROOF");
        proof.setProperty ("a", a.getPluginHost().getNumPlugins(), nullptr); proof.setProperty ("b", b.getPluginHost().getNumPlugins(), nullptr);
        proof.setProperty ("aOrder", pluginOrder (a), nullptr); proof.setProperty ("bOrder", pluginOrder (b), nullptr);
        proof.setProperty ("aGroupBypass", registry.find (a.getChannelId())->groupLinkBypassed, nullptr);
        proof.setProperty ("bGroupBypass", registry.find (b.getChannelId())->groupLinkBypassed, nullptr);
        proof.setProperty ("aBypass", a.getPluginHost().isPluginBypassedById (a.getPluginHost().getPluginId (1)), nullptr);
        proof.setProperty ("bBypass", b.getPluginHost().isPluginBypassedById (b.getPluginHost().getPluginId (1)), nullptr);
        for (auto* pair : { &a, &b })
        {
            const auto packet = pair->getPluginHost().groupParameterValues (1);
            proof.setProperty (pair == &a ? "aValue" : "bValue", packet.getChild (0).getChild (0).getProperty ("value", -1), nullptr);
        }
        const auto temp = root.getChildFile ("proof.tmp"); proof.createXml()->writeTo (temp); temp.moveFileTo (root.getChildFile ("proof.xml"));
    }
    return 0;
}
void remoteTest()
{
    auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-group-remote", ""); root.createDirectory();
    DCCIFiles::testRoot() = root; juce::ChildProcess child;
    check (child.start (juce::StringArray { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(), "--server", root.getFullPathName() }), "Group server failed to launch");
    const auto proof = [&] { if (auto xml = juce::parseXML (root.getChildFile ("proof.xml"))) return juce::ValueTree::fromXml (*xml); return juce::ValueTree(); };
    try
    {
        auto service = ConsoleLinkService::acquire (true); auto& registry = ChannelRegistry::get();
        std::uint64_t a = 0, b = 0;
        wait ([&] { for (const auto& c : registry.all()) if (c.remote) { if (c.name == "Grouped DAW A") a = c.id; if (c.name == "Grouped DAW B") b = c.id; } return a != 0 && b != 0; }, "Group DAW tracks not discovered");
        auto host = registry.findHost (a, registry.find (a)->bank); check (host != nullptr, "Remote host missing");
        host->getFormatManager().addFormat (std::make_unique<Format>()); service->watch (a);
        wait ([&] { return registry.controls (a)->remoteReady.load() && ! host->isBusy() && host->getNumPlugins() == 1; }, "Remote chain did not load");
        juce::PluginDescription d; { Effect temp (2); temp.fillInPluginDescription (d); }
        bool loaded = false; host->addPluginAsync (d, [&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); loaded = true; });
        wait ([&] { return loaded && static_cast<int> (proof().getProperty ("a")) == 2 && static_cast<int> (proof().getProperty ("b")) == 2; }, "Companion append did not propagate at DAW source");
        {
            auto editor = host->createHostedEditor (1); auto* parameter = editor->getAudioProcessor()->getParameters()[0]; parameter->setValueNotifyingHost (.83f);
            wait ([&] { const auto state = proof(); return std::abs (static_cast<float> (state.getProperty ("aValue", -1)) - .83f) < 1e-5f && std::abs (static_cast<float> (state.getProperty ("bValue", -1)) - .83f) < 1e-5f; }, "Companion control did not propagate at DAW source");
            editor->getAudioProcessor()->editorBeingDeleted (editor.get());
        }
        const auto other = registry.findHost (b, registry.find (b)->bank);
        check (other && other->getNumPlugins() == 0, "Unviewed companion chain was loaded just for group control");
        host->setPluginBypassedById (host->getPluginId (1), true);
        wait ([&] { const auto state = proof(); return static_cast<bool> (state.getProperty ("aBypass")) && static_cast<bool> (state.getProperty ("bBypass")); }, "Companion bypass did not follow at the DAW source");
        bool bypassUndone = false;
        host->undoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); bypassUndone = true; });
        wait ([&] { return bypassUndone && ! host->isBusy() && ! static_cast<bool> (proof().getProperty ("aBypass")); }, "Companion bypass Undo did not reach the source");
        pump (250); check (static_cast<bool> (proof().getProperty ("bBypass")), "Companion bypass Undo changed another track");
        bool bypassRedone = false;
        host->redoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); bypassRedone = true; });
        wait ([&] { return bypassRedone && ! host->isBusy() && static_cast<bool> (proof().getProperty ("aBypass")); }, "Companion bypass Redo did not reach the source");
        host->setPluginBypassedById (host->getPluginId (1), false);
        wait ([&] { const auto state = proof(); return ! static_cast<bool> (state.getProperty ("aBypass")) && ! static_cast<bool> (state.getProperty ("bBypass")); }, "Companion bypass enable did not follow at the DAW source");
        check (other->getNumPlugins() == 0, "Bypass linking loaded an unviewed companion chain");
        registry.setGroupLinkBypassed (a, true);
        wait ([&] { const auto state = proof(); return static_cast<bool> (state.getProperty ("aGroupBypass"))
            && ! static_cast<bool> (state.getProperty ("bGroupBypass")); }, "Companion temporary bypass did not reach only its source channel");
        host->movePluginToIndexById (host->getPluginId (1), 0);
        wait ([&] { return proof().getProperty ("aOrder").toString() == "2,1"; }, "A temporarily bypassed companion could not reorder locally");
        pump (350); check (proof().getProperty ("bOrder").toString() == "1,2", "Temporary bypass leaked a companion reorder to another DAW track");
        bool suspendedUndo = false; host->undoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); suspendedUndo = true; });
        wait ([&] { return suspendedUndo && ! host->isBusy() && proof().getProperty ("aOrder").toString() == "1,2"; }, "Suspended companion reorder Undo failed");
        registry.setGroupLinkBypassed (a, false);
        wait ([&] { const auto state = proof(); return ! static_cast<bool> (state.getProperty ("aGroupBypass"))
            && ! static_cast<bool> (state.getProperty ("bGroupBypass")); }, "Companion group link restoration did not reach its source");
        pump (300); check (proof().getProperty ("bOrder").toString() == "1,2", "Restoring group links replayed an old companion reorder");
        host->movePluginToIndexById (host->getPluginId (1), 0);
        wait ([&] { const auto state = proof(); return state.getProperty ("aOrder").toString() == "2,1"
            && state.getProperty ("bOrder").toString() == "2,1"; }, "Companion reorder did not propagate at the DAW source");
        bool reorderUndone = false; host->undoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); reorderUndone = true; });
        wait ([&] { return reorderUndone && ! host->isBusy() && proof().getProperty ("aOrder").toString() == "1,2"; }, "Companion reorder Undo did not reach the source");
        pump (300); check (proof().getProperty ("bOrder").toString() == "2,1", "Companion reorder Undo changed another track");
        host->redoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); });
        wait ([&] { return ! host->isBusy() && proof().getProperty ("aOrder").toString() == "2,1"; }, "Companion reorder Redo did not reach the source");
        pump (300); check (proof().getProperty ("bOrder").toString() == "2,1", "Companion reorder Redo changed another track");
        check (other->getNumPlugins() == 0, "Reorder linking loaded an unviewed companion chain");
        host->removePlugin (1);
        wait ([&] { const auto state = proof(); return static_cast<int> (state.getProperty ("a")) == 1 && static_cast<int> (state.getProperty ("b")) == 1; }, "Companion removal did not propagate at DAW source");
        bool undone = false;
        host->undoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); undone = true; });
        wait ([&] { return undone && ! host->isBusy() && static_cast<int> (proof().getProperty ("a")) == 2; }, "Companion removal Undo did not reach the source");
        pump (300); check (static_cast<int> (proof().getProperty ("b")) == 1, "Companion Undo was misidentified as a grouped insertion");
        bool redone = false;
        host->redoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); redone = true; });
        wait ([&] { return redone && ! host->isBusy() && static_cast<int> (proof().getProperty ("a")) == 1; }, "Companion removal Redo did not reach the source");
        check (other->getNumPlugins() == 0, "Group removal loaded an unviewed companion chain");
        service->setConnected (false); service.reset(); host.reset();
        root.getChildFile ("stop").create(); child.waitForProcessToFinish (3000); check (child.getExitCode() == 0, "Group server did not exit cleanly");
    }
    catch (...) { child.kill(); std::cerr << child.readAllProcessOutput(); throw; }
    DCCIFiles::testRoot() = juce::File(); root.deleteRecursively();
}
}
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc == 3 && juce::String (argv[1]) == "--server") return server (juce::File (argv[2]));
    if (argc == 2 && juce::String (argv[1]) == "--remote-client")
    { try { remoteTest(); pump (600); return 0; } catch (const std::exception& e) { std::cerr << "FAIL remote: " << e.what() << '\n'; pump (600); return 1; } }
    try
    {
        auto localRoot = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-group-local", ""); localRoot.createDirectory(); DCCIFiles::testRoot() = localRoot;
        auto& registry = ChannelRegistry::get();
        {
            DCCIAudioProcessor x, y, z, outside, wrong; for (auto* p : { &x, &y, &z, &outside, &wrong }) setup (*p);
            // Build divergent chains before enabling links: A/B/A vs A/B.
            for (auto* p : { &x, &y, &z }) { add (*p, 1); add (*p, 2); }
            add (x, 1); add (y, 1); add (outside, 1); add (wrong, 2);
            for (auto* p : { &x, &y, &z }) registry.setGroup (p->getChannelId(), 1);
            registry.setGroup (outside.getChannelId(), 2); registry.setGroup (wrong.getChannelId(), 1);
            registry.setGroupLinks (x.getChannelId(), ConsoleMath::plugins);
            // Host session restoration can set group metadata on a worker.
            std::atomic<bool> configuring { true };
            std::thread configuration ([&] { for (int i = 0; i < 100; ++i) registry.setGroupLinks (x.getChannelId(), i % 2 ? ConsoleMath::plugins : 0); configuring.store (false); });
            while (configuring.load()) pump (2); configuration.join(); pump (50);
            View x0 (x, 0), y0 (y, 0), z0 (z, 0), x2 (x, 2), y2 (y, 2), z1 (z, 1), out (outside, 0), wrong0 (wrong, 0);
            x0.set (.2f); wait ([&] { return std::abs (y0.value() - .2f) < 1e-5f && std::abs (z0.value() - .2f) < 1e-5f; }, "Matching slots did not follow"); near (out.value(), .5f, "Different group followed"); near (wrong0.value(), .5f, "Different plugin in the same slot followed");
            auto remoteValues = y.getPluginHost().createParameterSnapshot();
            auto values = *remoteValues.getChild (0).getProperty ("values").getArray(); values.set (0, .29f);
            remoteValues.getChild (0).setProperty ("values", juce::var (values), nullptr);
            y.getPluginHost().applyParameterSnapshot (remoteValues, true);
            wait ([&] { return std::abs (x0.value() - .29f) < 1e-5f && std::abs (z0.value() - .29f) < 1e-5f; }, "Recorded remote control edit did not follow");
            x0.effect().extra->setValueNotifyingHost (.61f);
            wait ([&] { return std::abs (y0.effect().extra->get() - .61f) < 1e-5f; }, "Writable nonautomatable control did not sync");
            x0.effect().meter->setValueNotifyingHost (.9f); pump (100);
            near (y0.effect().meter->get(), 0, "Read-only meter was linked as a control");
            y2.set (.8f); wait ([&] { return std::abs (x2.value() - .8f) < 1e-5f; }, "Matching saturation slot did not follow"); near (z0.value(), .29f, "Same type in another slot followed"); near (z1.value(), .5f, "Missing slot changed another effect");
            // Exact plugin identity beats the identical display name.
            y0.set (.3f); z1.set (.6f); pump (160); near (y0.value(), .3f, "Wrong-slot type affected a matching name");
            registry.setGroupLinks (x.getChannelId(), 0); x0.set (.71f); pump (120); near (y0.value(), .3f, "Disabled link still propagated");
            registry.setGroupLinks (x.getChannelId(), ConsoleMath::plugins);
            x.getPluginHost().renamePlugin (x.getPluginHost().getPluginId (0), "Renamed"); x0.set (.42f); wait ([&] { return std::abs (y0.value() - .42f) < 1e-5f; }, "Alias broke exact identity matching");
            // An exception in one native target must not abort updates to others.
            z0.effect().brokenIdentity = true; x0.set (.55f); wait ([&] { return std::abs (y0.value() - .55f) < 1e-5f; }, "One bad target aborted group update"); z0.effect().brokenIdentity = false;
            // Rapid native updates coalesce; there is no feedback drift or added processors/editors.
            const auto alive = Effect::alive, editors = Effect::editors;
            for (int i = 0; i < 10000; ++i) x0.set (static_cast<float> (i % 1000) / 1000.0f);
            wait ([&] { return std::abs (y0.value() - .999f) < 1e-5f && std::abs (z0.value() - .999f) < 1e-5f; }, "Rapid updates did not converge"); pump (500); near (x0.value(), .999f, "Feedback changed the source");
            check (alive == Effect::alive && editors == Effect::editors, "Control linking created processors or editors");
            // A queued edit must not move onto another occurrence after reorder.
            x0.set (.45f); x.getPluginHost().movePluginToIndexById (x.getPluginHost().getPluginId (0), 2); pump (120);
            near (y2.value(), .8f, "A pending edit crossed a slot reorder");
            x0.set (.46f); wait ([&] { return std::abs (y0.value() - .46f) < 1e-5f; }, "Moved instance did not follow its new exact slot"); pump (400);
            y2.set (.67f); wait ([&] { return std::abs (x2.value() - .67f) < 1e-5f; }, "Repeated plugin slot did not follow"); pump (400);
            bool undone = false; y.getPluginHost().undoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); undone = true; });
            wait ([&] { return undone && ! y.getPluginHost().isBusy(); }, "Grouped target undo failed");
            near (x2.value(), .67f, "Local parameter undo changed another channel");
            y0.set (.34f); wait ([&] { return std::abs (x0.value() - .34f) < 1e-5f; }, "A moved instance lost its exact parameter slot after a local undo");
        }
        pump (250);
        {
            DCCIAudioProcessor x, y, z, otherSession; for (auto* p : { &x, &y, &z, &otherSession }) setup (*p);
            add (x, 1); add (y, 1); // z shorter: its new append will be in slot 0.
            for (auto* p : { &x, &y, &z, &otherSession }) registry.setGroup (p->getChannelId(), 3);
            registry.setBank (otherSession.getChannelId(), "Different session");
            registry.setGroupLinks (x.getChannelId(), ConsoleMath::plugins);
            const auto editors = Effect::editors;
            add (y, 2);
            wait ([&] { return x.getPluginHost().getNumPlugins() == 2 && z.getPluginHost().getNumPlugins() == 1 && ! x.getPluginHost().isBusy() && ! z.getPluginHost().isBusy(); }, "Group addition failed on divergent chains");
            check (otherSession.getPluginHost().getNumPlugins() == 0, "Addition crossed a session scope"); check (Effect::editors == editors, "Group add opened hidden editors");
            View xs (x, 1), ys (y, 1), zs (z, 0); ys.set (.87f); wait ([&] { return std::abs (xs.value() - .87f) < 1e-5f; }, "New matching slots did not sync"); near (zs.value(), .5f, "Appended effect in another slot followed");
            pump (500); const auto before = x.getPluginHost().getStateRevision();
            // DAW automation propagates without creating recipient edit/dirty loops.
            std::thread automated ([&] { ys.set (.64f); }); automated.join();
            wait ([&] { return std::abs (xs.value() - .64f) < 1e-5f; }, "Background automation did not follow"); pump (450); check (x.getPluginHost().getStateRevision() == before, "Automated group playback dirtied the recipient project");
            juce::MemoryBlock state; x.getStateInformation (state); DCCIAudioProcessor reopened; setup (reopened); reopened.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
            wait ([&] { return ! reopened.getPluginHost().isBusy() && reopened.getPluginHost().getNumPlugins() == 2; }, "Grouped project failed to reopen");
            check ((registry.find (reopened.getChannelId())->linkMask & ConsoleMath::plugins) != 0, "Plugin group option was not saved");
            // Pending append is cancelled by ungrouping; no copies resurrect afterward.
            add (y, 1); registry.setGroup (z.getChannelId(), 0); pump (250); check (z.getPluginHost().getNumPlugins() == 1, "Ungrouped track received a pending addition");
        }
        pump (600);
        {
            DCCIAudioProcessor a, b, missing, wrong, elsewhere, outside;
            for (auto* p : { &a, &b, &missing, &wrong, &elsewhere, &outside }) setup (*p);
            for (auto* p : { &a, &b, &outside }) { add (*p, 1); add (*p, 2); }
            add (missing, 1); add (wrong, 1); add (wrong, 3); add (elsewhere, 2); add (elsewhere, 1);
            for (auto* p : { &a, &b, &missing, &wrong, &elsewhere, &outside }) registry.setGroup (p->getChannelId(), 2);
            registry.setBank (outside.getChannelId(), "Other bypass session"); registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
            b.getPluginHost().renamePlugin (b.getPluginHost().getPluginId (1), "Alias");
            const auto bypassed = [] (DCCIAudioProcessor& p, int slot) { return p.getPluginHost().isPluginBypassedById (p.getPluginHost().getPluginId (slot)); };
            const auto audio = [] (DCCIAudioProcessor& p)
            { juce::AudioBuffer<float> buffer (2, 64); juce::MidiBuffer midi; for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (buffer.getWritePointer (c), 1.0f, 64); p.processBlock (buffer, midi); return buffer.getSample (0, 63); };
            a.getPluginHost().setPluginBypassedById (a.getPluginHost().getPluginId (1), true);
            wait ([&] { return bypassed (b, 1); }, "Matching bypass state did not follow");
            check (! bypassed (b, 0) && ! bypassed (wrong, 1) && ! bypassed (elsewhere, 0)
                && ! bypassed (elsewhere, 1) && ! bypassed (outside, 1) && missing.getPluginHost().getNumPlugins() == 1, "Bypass crossed plugin identity, slot or session");
            near (audio (a), .5f, "Source bypass audio is wrong"); near (audio (b), .5f, "Peer bypass audio is wrong");
            b.getPluginHost().setPluginBypassedById (b.getPluginHost().getPluginId (1), false);
            wait ([&] { return ! bypassed (a, 1); }, "Enabling from a peer did not follow");
            near (audio (a), .25f, "Source enable audio is wrong"); near (audio (b), .25f, "Peer enable audio is wrong");
            a.getPluginHost().setPluginBypassedById (a.getPluginHost().getPluginId (1), true); wait ([&] { return bypassed (b, 1); }, "Second bypass did not follow");
            bool undone = false; a.getPluginHost().undoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); undone = true; });
            wait ([&] { return undone && ! a.getPluginHost().isBusy(); }, "Bypass Undo failed");
            pump (150); check (! bypassed (a, 1) && bypassed (b, 1), "Bypass Undo propagated to another track");
            registry.setGroupLinks (a.getChannelId(), 0); b.getPluginHost().setPluginBypassedById (b.getPluginHost().getPluginId (1), false); pump (100);
            a.getPluginHost().setPluginBypassedById (a.getPluginHost().getPluginId (1), true); pump (100); check (! bypassed (b, 1), "Disabled bypass link still propagated");
        }
        pump (250);
        {
            DCCIAudioProcessor a, b; setup (a); setup (b);
            for (auto* p : { &a, &b }) { add (*p, 1); add (*p, 1); }
            registry.setGroup (a.getChannelId(), 6); registry.setGroup (b.getChannelId(), 6); registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
            a.getPluginHost().setPluginBypassedById (a.getPluginHost().getPluginId (0), true);
            b.getPluginHost().movePluginToIndexById (b.getPluginHost().getPluginId (0), 1);
            pump (160); check (! b.getPluginHost().isPluginBypassedById (b.getPluginHost().getPluginId (0)) && ! b.getPluginHost().isPluginBypassedById (b.getPluginHost().getPluginId (1)), "Queued bypass changed a reordered duplicate");
            a.getPluginHost().setPluginBypassedById (a.getPluginHost().getPluginId (0), false); pump (100);
            a.getPluginHost().setPluginBypassedById (a.getPluginHost().getPluginId (0), true);
            a.getPluginHost().movePluginToIndexById (a.getPluginHost().getPluginId (0), 1);
            pump (160); check (! b.getPluginHost().isPluginBypassedById (b.getPluginHost().getPluginId (0)), "Queued bypass followed a moved source");
            a.getPluginHost().setPluginBypassedById (a.getPluginHost().getPluginId (0), true); registry.setGroup (b.getChannelId(), 0);
            pump (160); check (! b.getPluginHost().isPluginBypassedById (b.getPluginHost().getPluginId (0)), "Queued bypass reached an ungrouped track");
        }
        pump (250);
        {
            DCCIAudioProcessor a, b; setup (a); auto* delayed = setup (b); add (a, 1); add (b, 1);
            registry.setGroup (a.getChannelId(), 5); registry.setGroup (b.getChannelId(), 5); registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
            delayed->holdNext.store (true); add (a, 2); wait ([&] { return delayed->hasHeld(); }, "Bypass test copy did not enter the held loader");
            const auto revision = b.getPluginHost().getStateRevision();
            for (int i = 0; i < 128; ++i) a.getPluginHost().setPluginBypassedById (a.getPluginHost().getPluginId (0), i % 2 == 0);
            a.getPluginHost().setPluginBypassedById (a.getPluginHost().getPluginId (0), true);
            a.getPluginHost().setPluginBypassedById (a.getPluginHost().getPluginId (1), true);
            delayed->finishHeld();
            wait ([&] { return ! b.getPluginHost().isBusy() && b.getPluginHost().isPluginBypassedById (b.getPluginHost().getPluginId (0)) && b.getPluginHost().isPluginBypassedById (b.getPluginHost().getPluginId (1)); }, "Busy peer or late copy missed the final bypass value");
            check (b.getPluginHost().getStateRevision() - revision <= 6, "Rapid bypasses were not coalesced at the peer");
        }
        pump (250);
        {
            DCCIAudioProcessor a, b, missing, wrong, elsewhere, outside;
            for (auto* p : { &a, &b, &missing, &wrong, &elsewhere, &outside }) setup (*p);
            for (auto* p : { &a, &b, &outside }) { add (*p, 1); add (*p, 2); add (*p, 3); }
            add (missing, 1); add (wrong, 1); add (wrong, 4); add (wrong, 3);
            add (elsewhere, 2); add (elsewhere, 1); add (elsewhere, 3);
            for (auto* p : { &a, &b, &missing, &wrong, &elsewhere, &outside }) registry.setGroup (p->getChannelId(), 7);
            registry.setBank (outside.getChannelId(), "Other removal session");
            registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
            const auto first = b.getPluginHost().getPluginId (0), last = b.getPluginHost().getPluginId (2);
            b.getPluginHost().renamePlugin (b.getPluginHost().getPluginId (1), "Alias");
            const auto editors = Effect::editors;
            a.getPluginHost().removePlugin (1);
            wait ([&] { return b.getPluginHost().getNumPlugins() == 2; }, "Exact same-slot plugin removal did not follow");
            check (b.getPluginHost().getPluginId (0) == first && b.getPluginHost().getPluginId (1) == last, "Removal changed another instance");
            pump (160);
            check (missing.getPluginHost().getNumPlugins() == 1, "Removal changed a missing slot");
            check (wrong.getPluginHost().getNumPlugins() == 3, "Different plugin with the same display name was removed");
            check (elsewhere.getPluginHost().getNumPlugins() == 3, "Same plugin in a different slot was removed");
            check (outside.getPluginHost().getNumPlugins() == 3 && Effect::editors == editors, "Removal crossed a session or opened an editor");
            bool undone = false; a.getPluginHost().undoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); undone = true; });
            wait ([&] { return undone && ! a.getPluginHost().isBusy(); }, "Removal Undo failed");
            pump (150); check (a.getPluginHost().getNumPlugins() == 3 && b.getPluginHost().getNumPlugins() == 2, "Removal Undo affected a different track");
        }
        pump (250);
        {
            DCCIAudioProcessor a, b; setup (a); setup (b);
            for (auto* p : { &a, &b }) for (int type : { 1, 2, 1, 3 }) add (*p, type);
            registry.setGroup (a.getChannelId(), 8); registry.setGroup (b.getChannelId(), 8); registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
            const auto second = b.getPluginHost().getPluginId (1), fourth = b.getPluginHost().getPluginId (3);
            a.getPluginHost().removePlugin (0); a.getPluginHost().removePlugin (1);
            wait ([&] { return b.getPluginHost().getNumPlugins() == 2; }, "Rapid removals did not preserve slot shifts");
            check (b.getPluginHost().getPluginId (0) == second && b.getPluginHost().getPluginId (1) == fourth, "Rapid removals deleted the wrong repeated instance");
            registry.setGroupLinks (a.getChannelId(), 0); a.getPluginHost().removePlugin (0); pump (120);
            check (b.getPluginHost().getNumPlugins() == 2, "Disabled removal link still propagated");
        }
        pump (250);
        {
            DCCIAudioProcessor a, b; setup (a); setup (b);
            for (auto* p : { &a, &b }) { add (*p, 1); add (*p, 1); }
            registry.setGroup (a.getChannelId(), 9); registry.setGroup (b.getChannelId(), 9); registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
            a.getPluginHost().removePlugin (0);
            b.getPluginHost().movePluginToIndexById (b.getPluginHost().getPluginId (0), 1);
            pump (180); check (b.getPluginHost().getNumPlugins() == 2, "Queued removal deleted a reordered duplicate");
            a.getPluginHost().removePlugin (0); registry.setGroup (b.getChannelId(), 0);
            pump (180); check (b.getPluginHost().getNumPlugins() == 2, "Ungrouped track received a queued removal");
        }
        pump (250);
        {
            DCCIAudioProcessor a, b; setup (a); auto* delayed = setup (b); add (a, 1); add (b, 1);
            registry.setGroup (a.getChannelId(), 10); registry.setGroup (b.getChannelId(), 10); registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
            delayed->holdNext.store (true); add (a, 2);
            wait ([&] { return delayed->hasHeld(); }, "Group copy did not enter the held native loader");
            a.getPluginHost().removePlugin (0); a.getPluginHost().removePlugin (0);
            DCCIAudioProcessor c, d; setup (c); setup (d);
            registry.setGroup (c.getChannelId(), 11); registry.setGroup (d.getChannelId(), 11); registry.setGroupLinks (c.getChannelId(), ConsoleMath::plugins);
            add (c, 3);
            wait ([&] { return ! d.getPluginHost().isBusy() && d.getPluginHost().getNumPlugins() == 1; }, "Busy removal blocked another group's insertion");
            delayed->finishHeld();
            wait ([&] { return ! b.getPluginHost().isBusy() && b.getPluginHost().getNumPlugins() == 0; }, "Removal during a pending copy left a late plugin behind");
        }
        pump (250);
        {
            DCCIAudioProcessor a, b; setup (a); auto* delayed = setup (b); add (a, 1); add (b, 1);
            registry.setGroup (a.getChannelId(), 12); registry.setGroup (b.getChannelId(), 12); registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
            delayed->holdNext.store (true); add (a, 2);
            wait ([&] { return delayed->hasHeld(); }, "Group copy did not enter the loader before queued addition test");
            add (a, 3); a.getPluginHost().removePlugin (2);
            bool undone = false; a.getPluginHost().undoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); undone = true; });
            wait ([&] { return undone && ! a.getPluginHost().isBusy() && a.getPluginHost().getNumPlugins() == 3; }, "Queued removal Undo failed");
            delayed->finishHeld();
            wait ([&] { return ! b.getPluginHost().isBusy() && b.getPluginHost().getNumPlugins() == 2; }, "First pending copy did not finish");
            pump (250); check (b.getPluginHost().getNumPlugins() == 2, "Undo resurrected a cancelled queued group addition");
        }
        pump (600);
        {
            DCCIAudioProcessor a, b, shorter; for (auto* p : { &a, &b, &shorter }) setup (*p);
            for (auto* p : { &a, &b }) for (int type : { 1, 2, 3, 1 }) add (*p, type);
            add (shorter, 1); add (shorter, 2);
            for (auto* p : { &a, &b, &shorter }) registry.setGroup (p->getChannelId(), 8);
            registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
            std::array<std::uint64_t, 4> ids {};
            for (int i = 0; i < 4; ++i) ids[static_cast<std::size_t> (i)] = b.getPluginHost().getPluginId (i);
            const auto shortFirst = shorter.getPluginHost().getPluginId (0), shortSecond = shorter.getPluginHost().getPluginId (1);
            a.getPluginHost().movePluginToIndexById (a.getPluginHost().getPluginId (0), 2);
            a.getPluginHost().movePluginToIndexById (a.getPluginHost().getPluginId (3), 1);
            wait ([&] { return b.getPluginHost().getPluginId (0) == ids[1] && b.getPluginHost().getPluginId (1) == ids[3]
                && b.getPluginHost().getPluginId (2) == ids[2] && b.getPluginHost().getPluginId (3) == ids[0]; },
                "Rapid exact-slot reorders confused repeated instances or slot projections");
            check (shorter.getPluginHost().getPluginId (0) == shortFirst && shorter.getPluginHost().getPluginId (1) == shortSecond
                && shorter.getPluginHost().getNumPlugins() == 2, "A reorder with no matching destination changed a shorter chain");
            bool undone = false; a.getPluginHost().undoAsync ([&] (bool ok, const juce::String& e) { check (ok, e.toRawUTF8()); undone = true; });
            wait ([&] { return undone && ! a.getPluginHost().isBusy(); }, "Grouped reorder Undo failed");
            pump (250); check (b.getPluginHost().getPluginId (0) == ids[1] && b.getPluginHost().getPluginId (1) == ids[3]
                && b.getPluginHost().getPluginId (2) == ids[2] && b.getPluginHost().getPluginId (3) == ids[0], "Local reorder Undo propagated to another channel");
        }
        pump (250);
        {
            DCCIAudioProcessor a, b; setup (a); setup (b);
            for (auto* p : { &a, &b }) for (int type : { 1, 2, 1 }) add (*p, type);
            const auto ai = a.getChannelId(), bi = b.getChannelId();
            registry.setGroup (ai, 5); registry.setGroup (bi, 5); registry.setGroupLinks (ai, ConsoleMath::plugins | ConsoleMath::output);
            const auto links = registry.find (ai)->linkMask;
            const auto aRevision = a.getPluginHost().getStateRevision(), bRevision = b.getPluginHost().getStateRevision();
            registry.setGroupLinkBypassed (bi, true); pump (100);
            check (registry.find (bi)->groupLinkBypassed && registry.find (bi)->linkMask == links
                && a.getPluginHost().getStateRevision() == aRevision && b.getPluginHost().getStateRevision() == bRevision,
                "Temporary group bypass dirtied a project or changed its saved link options");
            registry.setGroupLinkBypassed (bi, false); registry.setGroupLinkBypassed (bi, true); pump (100);
            check (a.getPluginHost().getStateRevision() == aRevision && b.getPluginHost().getStateRevision() == bRevision,
                "Toggling temporary group bypass changed persistent host state");
            View a0 (a, 0), b0 (b, 0), b2 (b, 2);
            std::array<std::uint64_t, 3> ids {};
            for (int i = 0; i < 3; ++i) ids[static_cast<std::size_t> (i)] = b.getPluginHost().getPluginId (i);
            a0.set (.74f); registry.setControl (ai, ConsoleMath::output, -9);
            a.getPluginHost().movePluginToIndexById (a.getPluginHost().getPluginId (0), 2);
            b2.set (.43f); registry.setControl (bi, ConsoleMath::output, 0); pump (300);
            near (b0.value(), .5f, "A bypassed target received a grouped parameter write");
            near (b2.value(), .43f, "A bypassed target replayed an old source parameter after a reorder");
            near (a0.value(), .74f, "A bypassed source propagated a parameter edit");
            near (b.getConsoleState()->outputDb.load(), 0, "A bypassed target received an ordinary group output write");
            near (a.getConsoleState()->outputDb.load(), -9, "A bypassed source propagated an ordinary group output write");
            check (b.getPluginHost().getPluginId (0) == ids[0] && b.getPluginHost().getPluginId (1) == ids[1]
                && b.getPluginHost().getPluginId (2) == ids[2], "A temporarily bypassed target followed a plugin reorder");
            registry.setGroupLinkBypassed (bi, false); pump (150);
            near (b2.value(), .43f, "Restoring group links replayed a parameter edited during suspension");
            a0.set (.69f); wait ([&] { return std::abs (b2.value() - .69f) < 1e-5f; }, "A new parameter edit did not follow after group restoration");
            registry.setControl (ai, ConsoleMath::output, -6);
            near (b.getConsoleState()->outputDb.load(), 3, "A new relative output edit did not follow after group restoration");
            check (registry.find (bi)->linkMask == links && ! registry.find (bi)->groupLinkBypassed,
                "Group restoration did not preserve the current saved options");
        }
        pump (250);
        {
            DCCIAudioProcessor a, b; setup (a); setup (b); add (a, 1); add (b, 1);
            registry.setGroup (a.getChannelId(), 6); registry.setGroup (b.getChannelId(), 6); registry.setGroupLinks (a.getChannelId(), ConsoleMath::plugins);
            View view (a, 0); std::atomic<bool> running { true }; std::atomic<int> dry { 0 }, blocks { 0 };
            std::thread audio ([&]
            {
                juce::AudioBuffer<float> buffer (2, 64); juce::MidiBuffer midi;
                while (running.load()) for (auto* p : { &a, &b })
                {
                    for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (buffer.getWritePointer (c), 1.0f, 64);
                    p->processBlock (buffer, midi); if (buffer.getSample (0, 63) > .9f) ++dry; ++blocks;
                }
            });
            for (int i = 0; i < 120; ++i) { view.set (.2f + static_cast<float> (i % 6) * .1f); pump (2); }
            pump (120); running.store (false); audio.join();
            std::cout << "Grouped controls during " << blocks.load() << " audio blocks; dry blocks " << dry.load() << '\n';
            check (dry.load() == 0, "Group parameter edits interrupted audio processing");
        }
        pump (600);
        check (Effect::alive == 0, "Group linking retained unloaded processors");
        juce::ChildProcess client;
        check (client.start (juce::StringArray { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(), "--remote-client" }), "Companion subprocess launch failed");
        const auto clientEnd = juce::Time::getMillisecondCounterHiRes() + 30000;
        while (client.isRunning() && juce::Time::getMillisecondCounterHiRes() < clientEnd) pump();
        if (client.isRunning()) { client.kill(); check (false, "Companion subprocess timeout"); }
        const auto report = client.readAllProcessOutput();
        if (client.getExitCode() != 0) { std::cerr << report; check (false, "Companion subprocess failed"); }
        {
            juce::SharedResourcePointer<DCCIUiPreferences> preferences; preferences->setLanguage (4);
            DCCIAudioProcessor locale; auto settings = locale.getPluginHost().getPreSpaceSettings(); settings.open = true; locale.getPluginHost().setPreSpaceSettings (settings, false);
            DCCILookAndFeel look; HostedEditorContainer panel (locale.getPluginHost(), locale.getChannelId()); panel.setLookAndFeel (&look); panel.setSize (1100, 550);
            juce::TextButton* button = nullptr;
            for (auto* child : panel.getChildren()) if (child->getComponentID() == "preSpaceToggle") button = dynamic_cast<juce::TextButton*> (child);
            check (button != nullptr, "Pre-Space toggle missing");
            for (int language = 0; language < DCCILocalisation::languageCount; ++language)
            {
                preferences->setLanguage (language); pump (40);
                for (const auto* key : { "Pre-Space FX", "Set Pre-Space FX", "Change Pre-Space FX", "Preprocessing before reverb, delay and other spatial effects.", "Plugin insertion, reordering, removal, bypass and parameters", "Temporarily Bypass Group Link", "Suspend this channel's group links without changing their settings.", "Plugin group queue is full; an edit was skipped.", "A linked channel stayed busy; its plugin removal was skipped.", "A linked channel stayed busy; its plugin bypass change was skipped.", "A linked channel stayed busy; its plugin reorder was skipped." })
                    check (language == 0 || (DCCILocalisation::text (key).isNotEmpty() && DCCILocalisation::text (key) != key), "Missing group/Pre-Space localization");
                check (button->getButtonText() == DCCILocalisation::text ("Pre-Space FX"), "Pre-Space button stuck in its initial language");
                check (button->getTooltip() == DCCILocalisation::text ("Preprocessing before reverb, delay and other spatial effects."), "Pre-Space tooltip stuck in its initial language");
                if (auto* folder = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
                {
                    const auto path = juce::File (folder).getChildFile ("DCC-I-2.0.2-prespace-" + juce::String (DCCILocalisation::codes[language]) + ".png");
                    juce::FileOutputStream stream (path); juce::PNGImageFormat().writeImageToStream (panel.createComponentSnapshot (panel.getLocalBounds()), stream);
                }
            }
            preferences->setLanguage (0); panel.setLookAndFeel (nullptr);
        }
        pump (600); DCCIFiles::testRoot() = juce::File(); localRoot.deleteRecursively();
        std::cout << "Group exact-slot insertion/removal, repeated instances, in-flight copies, companion Undo/Redo, parameters, translations, scope, persistence and unload passed\n";
    }
    catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
