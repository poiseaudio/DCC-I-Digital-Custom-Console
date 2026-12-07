#include "../Source/PluginProcessor.h"
#include "../Source/ConsoleWidgets.h"
#include "../Source/PluginRegistry.h"
#include "ReaperRuntimeFixture.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

namespace
{
void check (bool ok, const char* message)
{
    if (! ok) { std::cerr << "FAIL: " << message << '\n'; std::exit (1); }
}
void near (float value, float expected, const char* message) { check (std::abs (value - expected) < .0005f, message); }
void pump (int ms = 20) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template <typename Predicate> void waitFor (Predicate predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (3);
    while (! predicate() && std::chrono::steady_clock::now() < deadline) pump (5);
    check (predicate(), "UI operation did not complete");
}
template <typename Predicate> void waitWithoutUI (Predicate predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (2);
    while (! predicate() && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    check (predicate(), "DAW save/unload worker waited for UI dispatch");
}

struct StateEffect final : juce::AudioPluginInstance
{
    explicit StateEffect (bool dense = false) : AudioPluginInstance (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Out", juce::AudioChannelSet::stereo(), true)), denseMode (dense)
    {
        auto parameter = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "gain", 1 }, "Gain", 0, 1, .5f);
        gain = parameter.get(); addHostedParameter (std::move (parameter));
        parameter = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "tone", 1 }, "Tone", 0, 1, .25f);
        tone = parameter.get(); addHostedParameter (std::move (parameter));
        if (dense) addExtras (8193);
        last = this;
    }
    ~StateEffect() override
    {
        check (juce::MessageManager::existsAndIsCurrentThread(), "Native destructor ran on the DAW unload worker");
        if (onDestroy) onDestroy();
        ++destroyed;
    }
    static inline StateEffect* last = nullptr;
    static inline std::atomic<int> stateCalls { 0 }, destroyed { 0 }, releases { 0 };
    juce::AudioParameterFloat *gain = nullptr, *tone = nullptr;
    const bool denseMode;
    std::vector<juce::AudioParameterFloat*> extras;
    void addExtras (int count)
    {
        while (static_cast<int> (extras.size()) < count)
        {
            const auto i = static_cast<int> (extras.size());
            auto parameter = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "extra_" + juce::String (i), 1 }, "Extra " + juce::String (i), 0, 1, 0);
            extras.push_back (parameter.get()); addHostedParameter (std::move (parameter));
        }
    }
    float hidden = .125f;
    std::function<void()> onSave, onProcess, onRelease, onDestroy;
    const juce::String getName() const override { return "Realtime state fixture"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    { d.name = getName(); d.pluginFormatName = "StateTest"; d.fileOrIdentifier = "StateTest"; d.uniqueId = 520; d.numInputChannels = d.numOutputChannels = 2; d.category = denseMode ? "Dense" : ""; }
    bool isBusesLayoutSupported (const BusesLayout& buses) const override
    { return buses.getMainInputChannelSet() == buses.getMainOutputChannelSet() && ChannelFormats::identify (buses.getMainInputChannelSet()) >= 0; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override
    { check (juce::MessageManager::existsAndIsCurrentThread(), "Native release ran on the DAW unload worker");
      if (onRelease) onRelease(); ++releases; }
    using AudioPluginInstance::processBlock;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    { if (onProcess) onProcess(); buffer.applyGain (gain->get()); }
    void getStateInformation (juce::MemoryBlock& block) override
    {
        // Models the real JUCE VST3 getter's MessageManagerLock dependency.
        check (juce::MessageManager::existsAndIsCurrentThread(), "Native state queried from a DAW save worker");
        ++stateCalls;
        if (onSave) onSave();
        juce::MemoryOutputStream stream (block, false);
        stream.writeFloat (gain->get()); stream.writeFloat (tone->get()); stream.writeFloat (hidden);
        stream.writeInt (static_cast<int> (extras.size()));
    }
    void setStateInformation (const void* data, int size) override
    {
        check (juce::MessageManager::existsAndIsCurrentThread(), "Native state restored off the UI thread");
        if (size >= 12)
        {
            juce::MemoryInputStream stream (data, static_cast<std::size_t> (size), false);
            *gain = stream.readFloat(); *tone = stream.readFloat(); hidden = stream.readFloat();
            if (size >= 16) addExtras (stream.readInt());
        }
    }
    bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {} const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return false; } juce::AudioProcessorEditor* createEditor() override { return nullptr; }
};
struct StateFormat final : juce::AudioPluginFormat
{
    juce::String getName() const override { return "StateTest"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& value) override { return value; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; } bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
    void createPluginInstance (const juce::PluginDescription& d, double, int, PluginCreationCallback callback) override
    { callback (std::make_unique<StateEffect> (d.category == "Dense"), {}); }
};
StateEffect& add (PluginHost& host, bool dense = false)
{
    auto& formats = host.getFormatManager();
    bool registered = false;
    for (int i = 0; i < formats.getNumFormats(); ++i)
        registered = registered || formats.getFormat (i)->getName() == "StateTest";
    if (! registered) formats.addFormat (std::make_unique<StateFormat>());
    juce::PluginDescription d;
    d.name = d.fileOrIdentifier = "StateTest"; d.pluginFormatName = "StateTest"; d.uniqueId = 520;
    d.category = dense ? "Dense" : "";
    bool done = false;
    host.addPluginAsync (d, [&] (bool ok, const juce::String&) { check (ok, "State fixture failed to load"); done = true; });
    waitFor ([&] { return done; });
    return *StateEffect::last;
}
void setOutput (DCCIAudioProcessor& p, float db)
{
    for (auto* parameter : p.getParameters()) if (parameter->getName (128) == "DCC-I Output Trim")
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);
        parameter->setValueNotifyingHost (ranged->convertTo0to1 (db)); return;
    }
    check (false, "Output parameter not found");
}
void metersAndResume()
{
    DCCIAudioProcessor p;
    auto buses = p.getBusesLayout(); buses.inputBuses.set (0, ChannelFormats::layout (11)); buses.outputBuses.set (0, buses.inputBuses[0]);
    check (p.setBusesLayout (buses), "9.1.6 rejected");
    setOutput (p, -6); p.prepareToPlay (48000, 64);
    juce::AudioBuffer<float> buffer (16, 64); juce::MidiBuffer midi;
    const auto fill = [&] { for (int c = 0; c < 16; ++c) for (int s = 0; s < 64; ++s) buffer.setSample (c, s, 1.1f); };
    fill(); p.processBlock (buffer, midi);
    auto state = p.getConsoleState(); state->tickMeters();
    for (int c = 0; c < 16; ++c)
    {
        near (buffer.getSample (c, 0), 1.1f * ConsoleMath::gain (-6), "Playback resumed with a unity-gain burst");
        near (state->inputLevel[static_cast<std::size_t> (c)].load(), 1.1f, "Header lost its pre-fader input level");
        near (state->outputLevel[static_cast<std::size_t> (c)].load(), 1.1f * ConsoleMath::gain (-6), "Post-fader meter omitted a speaker");
    }
    check (state->isClipping (false) && ! state->isClipping (true), "Output clip latch reads the input signal");
    juce::Image image (juce::Image::ARGB, 110, 16, true); juce::Graphics g (image);
    ConsoleTheme::tinyMeter (g, { 0, 0, 100, 15 }, *state);
    check (image.getPixelAt (95, 3) == ConsoleTheme::meterWell(), "Track thumbnail renders the pre-fader bar");
    check (image.getPixelAt (104, 3).getAlpha() == 0, "Track thumbnail renders an input clip latch");
    p.releaseResources(); p.prepareToPlay (48000, 64);
    fill(); p.processBlock (buffer, midi);
    near (buffer.getSample (15, 0), 1.1f * ConsoleMath::gain (-6), "Device restart ignored the saved fader gain");
    setOutput (p, -60); p.releaseResources(); p.prepareToPlay (48000, 64);
    fill(); p.processBlock (buffer, midi); near (buffer.getMagnitude (15, 0, 64), 0, "Silent fader produced a burst on restart");
    // A normal live gesture still uses the existing 15 ms ramp.
    setOutput (p, 0); fill(); p.processBlock (buffer, midi);
    check (buffer.getSample (15, 0) > 0 && buffer.getSample (15, 0) < .01f
        && buffer.getSample (15, 63) > buffer.getSample (15, 0), "Live output adjustment lost its gain smoothing");
}
void savingDuringAudio()
{
    auto host = PluginHost::createShared(); host->prepareToPlay (48000, 64); auto& effect = add (*host);
    std::atomic<bool> running { true }; std::atomic<int> blocks { 0 }, dry { 0 };
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> buffer (2, 64); juce::MidiBuffer midi;
        while (running.load())
        {
            for (int c = 0; c < 2; ++c) for (int s = 0; s < 64; ++s) buffer.setSample (c, s, 1);
            host->processBlock (buffer, midi, nullptr);
            if (buffer.getSample (0, 0) > .8f || buffer.getSample (1, 63) > .8f) ++dry;
            ++blocks;
            std::this_thread::yield();
        }
    });
    waitFor ([&] { return blocks.load() > 100; });
    std::atomic<bool> automating { true };
    std::thread automation ([&]
    {
        int step = 0;
        while (automating.load())
        { effect.gain->setValueNotifyingHost (.25f * static_cast<float> (1 + step++ % 3)); std::this_thread::yield(); }
    });
    effect.onSave = []
    {
        // Long enough to expose skipped processing in the old locked getter.
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds (5);
        while (std::chrono::steady_clock::now() < end) std::this_thread::yield();
    };
    for (int i = 0; i < 20; ++i) check (host->createState().getNumChildren() == 1, "UI save lost the chain");
    std::atomic<bool> finished { false };
    const auto calls = StateEffect::stateCalls.load();
    std::thread save ([&]
    {
        for (int i = 0; i < 50; ++i) check (host->createState().getNumChildren() == 1, "Worker save lost the chain");
        finished.store (true);
    });
    waitWithoutUI ([&] { return finished.load(); }); save.join();
    check (StateEffect::stateCalls.load() == calls, "Worker save entered a native plugin");
    automating.store (false); automation.join();
    running.store (false); audio.join(); effect.onSave = {};
    check (blocks.load() > 100 && dry.load() == 0, "Saving randomly skipped effect processing");
    std::cout << "20 slow UI saves + 50 worker saves during " << blocks.load() << " audio blocks: zero dry blocks.\n";
    effect.onSave = [&]
    {
        check (host->createState().getNumChildren() == 1, "Reentrant native save lost its cached chain");
        host->shutdown(); pump (10);
        check (host->getNumPlugins() == 1, "Shutdown destroyed a processor while its native state getter was active");
    };
    host->createState();
    waitFor ([&] { return host->getNumPlugins() == 0; });
}
void workerStateRoundtrip()
{
    DCCIAudioProcessor p; p.prepareToPlay (48000, 64); auto& effect = add (p.getPluginHost());
    juce::MemoryBlock saved; std::atomic<bool> done { false };
    const auto calls = StateEffect::stateCalls.load();
    std::thread save ([&]
    {
        // No message dispatch occurs between the last automation edit and save.
        effect.gain->setValueNotifyingHost (.37f); effect.tone->setValueNotifyingHost (.19f);
        setOutput (p, -6);
        p.getStateInformation (saved); done.store (true);
    });
    waitWithoutUI ([&] { return done.load(); }); save.join();
    check (StateEffect::stateCalls.load() == calls, "DAW processor save queried native state on its worker");
    auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
    check (xml != nullptr, "Worker state XML missing");
    const auto tree = juce::ValueTree::fromXml (*xml);
    check (juce::JSON::parse (tree.getChild (0).getProperty ("snapshotParameters").toString()).isArray(), "Live controls did not survive the outer XML state");
    DCCIAudioProcessor restored; restored.prepareToPlay (48000, 64);
    restored.getPluginHost().getFormatManager().addFormat (std::make_unique<StateFormat>());
    restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    done.store (false); juce::MemoryBlock pending;
    std::thread pendingSave ([&] { restored.getStateInformation (pending); done.store (true); });
    waitWithoutUI ([&] { return done.load(); }); pendingSave.join();
    auto pendingXml = juce::AudioProcessor::getXmlFromBinary (pending.getData(), static_cast<int> (pending.getSize()));
    check (pendingXml != nullptr && juce::ValueTree::fromXml (*pendingXml).getNumChildren() == 1,
           "Save during asynchronous project loading lost its pending chain");
    waitFor ([&] { return ! restored.getPluginHost().isBusy(); });
    auto* loaded = StateEffect::last;
    near (loaded->gain->get(), .37f, "Immediate worker save lost the last gain edit");
    near (loaded->tone->get(), .19f, "Immediate worker save lost unrelated automation");
    near (loaded->hidden, .125f, "Parameter overlay lost private native settings");
    pump (110); near (p.getConsoleState()->outputDb.load(), -6, "Background console automation did not reach the UI timer");
    effect.hidden = .83f;
    effect.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withNonParameterStateChanged (true)); pump (70);
    done.store (false);
    std::thread privateSave ([&] { p.getStateInformation (saved); done.store (true); });
    waitWithoutUI ([&] { return done.load(); }); privateSave.join();
    xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
    juce::MemoryBlock native;
    native.fromBase64Encoding (juce::ValueTree::fromXml (*xml).getChild (0).getProperty ("pluginState").toString());
    juce::MemoryInputStream stream (native, false); stream.readFloat(); stream.readFloat();
    near (stream.readFloat(), .83f, "Opaque/preset changes did not refresh the UI save snapshot");
    std::thread backgroundPreset ([&]
    {
        effect.hidden = .91f;
        effect.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withNonParameterStateChanged (true));
    });
    backgroundPreset.join();
    // A background notification reaches the cache through the maintenance
    // timer. Wait for the published value within the existing three-second
    // deadline instead of assuming a fixed 70 ms dispatch window.
    waitFor ([&]
    {
        const auto state = p.getPluginHost().createStateForHost();
        juce::MemoryBlock block;
        if (! block.fromBase64Encoding (state.getChild (0).getProperty ("pluginState").toString()) || block.getSize() < 12) return false;
        juce::MemoryInputStream data (block, false); data.readFloat(); data.readFloat();
        return std::abs (data.readFloat() - .91f) < .0005f;
    });
    done.store (false);
    std::thread backgroundSave ([&] { p.getStateInformation (saved); done.store (true); });
    waitWithoutUI ([&] { return done.load(); }); backgroundSave.join();
    xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
    native.fromBase64Encoding (juce::ValueTree::fromXml (*xml).getChild (0).getProperty ("pluginState").toString());
    juce::MemoryInputStream backgroundStream (native, false); backgroundStream.readFloat(); backgroundStream.readFloat();
    near (backgroundStream.readFloat(), .91f, "Background private-state notification was ignored by the save cache");
}
void uiHostStateRoundtrip()
{
    DCCIAudioProcessor processor; processor.prepareToPlay (48000, 64);
    auto& effect = add (processor.getPluginHost());
    effect.hidden = .73f;
    effect.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withNonParameterStateChanged (true));
    pump (70); // Capture the private preset change outside the DAW save callback.
    effect.gain->setValueNotifyingHost (.43f); setOutput (processor, -9);
    const auto calls = StateEffect::stateCalls.load();
    bool insideDawSave = true;
    effect.onSave = [&]
    {
        // REAPER's UI save callback may hold DAW locks. An inner plugin state
        // getter can wait on a worker which needs those locks or UI dispatch.
        check (! insideDawSave, "UI-thread DAW save entered a native state getter in the close stack");
    };
    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    insideDawSave = false;
    check (StateEffect::stateCalls.load() == calls, "UI DAW state callback refreshed native state");
    check (saved.getSize() > 0, "UI DAW save lost its cached chain");
    DCCIAudioProcessor restored; restored.prepareToPlay (48000, 64);
    restored.getPluginHost().getFormatManager().addFormat (std::make_unique<StateFormat>());
    restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    waitFor ([&] { return ! restored.getPluginHost().isBusy(); });
    near (StateEffect::last->gain->get(), .43f, "Cached UI save lost the latest parameter edit");
    near (StateEffect::last->hidden, .73f, "Cached UI save lost a notified private preset change");
    near (restored.getConsoleState()->outputDb.load(), -9, "Cached UI save lost the output fader");
    processor.getPluginHost().createState();
    check (StateEffect::stateCalls.load() > calls, "Explicit Copy stopped capturing fresh native state");
    effect.onSave = {};
    std::cout << "UI-thread DAW save returns without native state calls; live controls and private preset state restore.\n";
}
struct DirtyCounter final : juce::AudioProcessorListener
{
    explicit DirtyCounter (juce::AudioProcessor& p) : processor (p) { p.addListener (this); }
    ~DirtyCounter() override { processor.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++parameters; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
    { if (details.nonParameterStateChanged) ++persistent; }
    juce::AudioProcessor& processor;
    int persistent = 0, parameters = 0;
};
void idleSessionStaysClean()
{
    {
        DCCIAudioProcessor empty; pump (400); DirtyCounter dirty (empty);
        juce::MemoryBlock saved; empty.getStateInformation (saved); pump (650);
        check (dirty.persistent == 0 && dirty.parameters == 0, "An empty idle DCC-I dirtied the saved project");
    }
    pump (40);
    DCCIAudioProcessor processor; auto& effect = add (processor.getPluginHost()); pump (400);
    DirtyCounter dirty (processor);
    // No prepare/process call and no audio clips: model the user's idle test.
    effect.onSave = [&effect]
    {
        juce::MessageManager::callAsync ([&effect]
        { effect.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withNonParameterStateChanged (true)); });
    };
    const auto nativeCalls = StateEffect::stateCalls.load();
    processor.getPluginHost().createState(); pump (450);
    check (StateEffect::stateCalls.load() == nativeCalls + 1, "A native getter's queued notification started an idle save loop");
    juce::MemoryBlock saved; processor.getStateInformation (saved); pump (450);
    check (dirty.persistent == 0 && dirty.parameters == 0, "The modified marker returned after an idle save with a hosted effect");
    for (int i = 0; i < 12; ++i)
    {
        effect.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withNonParameterStateChanged (true));
        pump (55);
    }
    pump (400);
    check (dirty.persistent == 0 && dirty.parameters == 0, "Unchanged hosted notifications dirtied the saved project");
    const auto settled = StateEffect::stateCalls.load(); pump (400);
    check (StateEffect::stateCalls.load() == settled, "Unchanged state-getter echoes kept capturing state while idle");
    ReaperRuntime::Status status; status.track = status.project = 1;
    for (int i = 0; i < 12; ++i)
    {
        status.db = -.5 * i; status.pan = .02 * i; status.heartbeat = ReaperRuntime::now();
        ReaperTestFixture::publish (processor, status); pump (55);
    }
    // The bridge is polled at 10 Hz. The last 55 ms step need not include a
    // poll; wait for that final status without assuming the timer's phase.
    waitFor ([&] { return std::abs (processor.getConsoleState()->dawDb.load() + 5.5f) < .0005f; });
    check (dirty.persistent == 0 && dirty.parameters == 0, "Runtime bridge telemetry edited a saved FX state");
    near (processor.getConsoleState()->dawDb.load(), -5.5f, "Runtime feedback stopped updating the displayed DAW fader");
    // Navigation uses runtime commands and must not edit the project either.
    processor.getConsoleState()->focusTrack(); pump (30);
    check ((ReaperTestFixture::request (processor).mask & 16) != 0 && dirty.persistent == 0 && dirty.parameters == 0,
           "Track navigation dirtied the project");
    effect.hidden = .63f;
    effect.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withNonParameterStateChanged (true)); pump (450);
    if (dirty.persistent != 1) std::cerr << "Private preset dirty count=" << dirty.persistent << " revision=" << processor.getPluginHost().getStateRevision() << "\n";
    check (dirty.persistent == 1, "A genuine private preset change stopped notifying the DAW");
    effect.tone->beginChangeGesture(); effect.tone->setValueNotifyingHost (.66f); effect.tone->endChangeGesture(); pump (450);
    check (dirty.persistent == 2, "A genuine parameter edit stopped notifying the DAW");
    effect.onSave = {};
    std::cout << "No-audio idle sessions stay clean with/without hosted effects; getter echoes stop; unchanged notifications, telemetry and navigation do not dirty state; real preset/control edits do.\n";
}
void sessionCloseWithSave()
{
    std::vector<std::unique_ptr<DCCIAudioProcessor>> processors;
    for (int i = 0; i < 8; ++i)
    {
        auto p = std::make_unique<DCCIAudioProcessor>(); p->prepareToPlay (48000, 64); add (p->getPluginHost());
        processors.push_back (std::move (p));
    }
    const auto destroyed = StateEffect::destroyed.load(), calls = StateEffect::stateCalls.load();
    std::atomic<bool> done { false };
    std::thread close ([owners = std::move (processors), &done]() mutable
    {
        for (auto& processor : owners)
        {
            juce::MemoryBlock data; processor->getStateInformation (data);
            check (data.getSize() > 0, "Session-close save missing"); processor->releaseResources();
        }
        owners.clear(); done.store (true);
    });
    // Models a DAW joining its save/unload worker while its UI is blocked.
    waitWithoutUI ([&] { return done.load(); }); close.join();
    check (StateEffect::stateCalls.load() == calls && StateEffect::destroyed.load() == destroyed,
           "Session close ran native save/destruction before UI dispatch resumed");
    waitFor ([&] { return StateEffect::destroyed.load() == destroyed + 8; });
    std::cout << "Eight-channel save/release/unload returns without UI dispatch; native cleanup drains afterward.\n";
}
void populatedSessionCloseAndRestore()
{
    constexpr int tracks = 24, effects = 8;
    std::vector<std::unique_ptr<DCCIAudioProcessor>> session;
    std::vector<juce::MemoryBlock> saved;
    std::vector<std::vector<StateEffect*>> native;
    for (int track = 0; track < tracks; ++track)
    {
        auto p = std::make_unique<DCCIAudioProcessor>(); p->prepareToPlay (48000, 64);
        native.emplace_back();
        for (int slot = 0; slot < effects; ++slot)
        {
            auto& effect = add (p->getPluginHost()); native.back().push_back (&effect);
            *effect.gain = .7f + .01f * track;
            *effect.tone = .1f + .02f * slot;
            effect.hidden = .1f + .01f * track + .001f * slot;
        }
        setOutput (*p, -6);
        p->getPluginHost().createState(); // Settle full private chunks before closing.
        saved.emplace_back(); p->getStateInformation (saved.back());
        session.push_back (std::move (p));
    }
    bool needsUiTurn = false;
    int depth = 0, calls = 0;
    const auto lifecycle = [&]
    {
        check (depth == 0, "Nested UI dispatch re-entered another native teardown");
        check (! needsUiTurn, "Loaded effects were torn down in one uninterrupted UI burst");
        ++depth; ++calls; needsUiTurn = true;
        juce::MessageManager::callAsync ([&] { needsUiTurn = false; });
        pump (2); // A real editor/destructor may run a nested event loop.
        --depth;
    };
    for (auto& channel : native)
        for (auto* effect : channel)
        {
            effect->onRelease = lifecycle; effect->onDestroy = lifecycle;
            effect->onSave = [] { check (false, "Session teardown attempted to recapture a native state chunk"); };
        }
    const auto destroyed = StateEffect::destroyed.load();
    for (auto& p : session) p->releaseResources();
    session.clear();
    check (StateEffect::destroyed.load() == destroyed && calls == 0,
           "Populated UI-thread session close entered native teardown synchronously");
    // Reopen while old instances are still queued, rather than waiting for all
    // native deinitialization. Old callbacks must never act on the new session.
    std::vector<std::unique_ptr<DCCIAudioProcessor>> reopened;
    for (int track = 0; track < tracks; ++track)
    {
        auto p = std::make_unique<DCCIAudioProcessor>(); p->prepareToPlay (48000, 64);
        p->getPluginHost().getFormatManager().addFormat (std::make_unique<StateFormat>());
        p->setStateInformation (saved[track].getData(), static_cast<int> (saved[track].getSize()));
        reopened.push_back (std::move (p));
    }
    waitFor ([&]
    {
        return StateEffect::destroyed.load() == destroyed + tracks * effects
            && std::all_of (reopened.begin(), reopened.end(), [] (const auto& p) { return ! p->getPluginHost().isBusy(); });
    });
    check (calls == 2 * tracks * effects, "Every native effect must release and destroy exactly once");
    for (int track = 0; track < tracks; ++track)
    {
        auto& p = *reopened[track]; auto state = p.getPluginHost().createState();
        check (state.getNumChildren() == effects, "Reopened populated strip lost effects");
        for (int slot = 0; slot < effects; ++slot)
        {
            juce::MemoryBlock chunk;
            check (chunk.fromBase64Encoding (state.getChild (slot).getProperty ("pluginState").toString()), "Restored plugin chunk is invalid");
            juce::MemoryInputStream stream (chunk, false);
            const auto gain = stream.readFloat();
            if (std::abs (gain - (.7f + .01f * track)) >= .0005f)
                std::cerr << "Restored track " << track << " effect " << slot << " gain=" << gain << " expected=" << (.7f + .01f * track) << '\n';
            near (gain, .7f + .01f * track, "Recovered exposed gain is wrong");
            near (stream.readFloat(), .1f + .02f * slot, "Recovered exposed tone is wrong");
            near (stream.readFloat(), .1f + .01f * track + .001f * slot, "Recovered private state is wrong");
        }
        juce::AudioBuffer<float> audio (2, 64); juce::MidiBuffer midi;
        for (int block = 0; block < 32; ++block)
        {
            for (int c = 0; c < 2; ++c) for (int s = 0; s < 64; ++s) audio.setSample (c, s, 1);
            p.processBlock (audio, midi);
        }
        near (audio.getSample (0, 0), std::pow (.7f + .01f * track, effects) * juce::Decibels::decibelsToGain (-6.0f),
              "Reopened chain processing/output fader changed");
    }
    const auto reopenedDestroyed = StateEffect::destroyed.load();
    reopened.clear();
    waitFor ([&] { return StateEffect::destroyed.load() == reopenedDestroyed + tracks * effects; });
    pump (10);
    std::cout << "24 loaded tracks / 192 effects: close yields between native lifecycle calls, resists nested cleanup, and restores full chains/private state/output gain while old cleanup drains.\n";
}

void largeParameterSnapshot()
{
    DCCIAudioProcessor p; p.prepareToPlay (48000, 64); auto& effect = add (p.getPluginHost(), true);
    juce::MemoryBlock saved; std::atomic<bool> done { false };
    std::thread worker ([&]
    { effect.extras.back()->setValueNotifyingHost (.69f); p.getStateInformation (saved); done.store (true); });
    waitWithoutUI ([&] { return done.load(); }); worker.join();
    DCCIAudioProcessor restored; restored.prepareToPlay (48000, 64);
    restored.getPluginHost().getFormatManager().addFormat (std::make_unique<StateFormat>());
    restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    waitFor ([&] { return ! restored.getPluginHost().isBusy(); });
    check (StateEffect::last->extras.size() == 8193, "Large parameter fixture lost its description");
    near (StateEffect::last->extras.back()->get(), .69f, "Worker save imposed the Undo tracking limit on live controls");
}
void changedParameterList()
{
    DCCIAudioProcessor p; p.prepareToPlay (48000, 64); auto& effect = add (p.getPluginHost());
    effect.addExtras (100);
    effect.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withParameterInfoChanged (true)); pump (70);
    juce::MemoryBlock saved; std::atomic<bool> done { false };
    std::thread worker ([&]
    { effect.extras.back()->setValueNotifyingHost (.51f); p.getStateInformation (saved); done.store (true); });
    waitWithoutUI ([&] { return done.load(); }); worker.join();
    DCCIAudioProcessor restored; restored.prepareToPlay (48000, 64);
    restored.getPluginHost().getFormatManager().addFormat (std::make_unique<StateFormat>());
    restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    waitFor ([&] { return ! restored.getPluginHost().isBusy(); });
    check (StateEffect::last->extras.size() == 100, "Parameter-list notification failed to refresh private state");
    near (StateEffect::last->extras.back()->get(), .51f, "New controls were not mirrored after a parameter-list rebuild");
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("DCCIRealtimeState-" + juce::Uuid().toString());
    DCCIFiles::testRoot() = root;
    root.createDirectory();
    if (std::getenv ("DCCI_TEST_BULK_CLOSE_ONLY") != nullptr)
    {
        populatedSessionCloseAndRestore(); pump (40); root.deleteRecursively(); return 0;
    }
    metersAndResume(); pump (40);
    savingDuringAudio(); pump (40);
    workerStateRoundtrip(); pump (40);
    uiHostStateRoundtrip(); pump (40);
    idleSessionStaysClean(); pump (40);
    largeParameterSnapshot(); pump (40);
    changedParameterList(); pump (40);
    sessionCloseWithSave(); pump (40);
    populatedSessionCloseAndRestore(); pump (40);
    root.deleteRecursively();
    std::cout << "Post-fader meters, restart gain, save continuity, worker state persistence and session-close regressions passed.\n";
}
