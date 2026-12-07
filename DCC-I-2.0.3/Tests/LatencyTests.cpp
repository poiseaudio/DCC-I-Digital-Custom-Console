#include "../Source/PluginProcessor.h"
#include "../Source/PluginRegistry.h"
#include <iostream>
#include <stdexcept>
#include <thread>
#include <type_traits>

namespace
{
void check (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); }
void pump (int ms = 130) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
struct DelayEffect final : juce::AudioPluginInstance, juce::AudioProcessorParameter::Listener
{
    DelayEffect (int delay, bool surround)
        : AudioPluginInstance (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true)
            .withOutput ("Out", juce::AudioChannelSet::stereo(), true)), initial (delay), nativeSurround (surround), ring (16, 4097)
    {
        auto p = std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "delay", 1 }, "Latency mode", 0, 4096, delay);
        mode = p.get(); addHostedParameter (std::move (p)); mode->addListener (this); changeLatency (delay);
    }
    ~DelayEffect() override { mode->removeListener (this); }
    const int initial; const bool nativeSurround;
    juce::AudioParameterInt* mode = nullptr;
    std::atomic<int> actualDelay { 0 };
    juce::AudioBuffer<float> ring;
    int cursor = 0;
    inline static std::atomic<int> stateCalls { 0 }, processCalls { 0 };
    void changeLatency (int n) { actualDelay.store (n); setLatencySamples (n); }
    void parameterValueChanged (int, float) override { changeLatency (mode->get()); }
    void parameterGestureChanged (int, bool) override {}
    void fillInPluginDescription (juce::PluginDescription& d) const override
    { d.name = "Delay fixture"; d.pluginFormatName = "LatencyTest"; d.fileOrIdentifier = juce::String (initial);
      d.uniqueId = initial + 1; d.category = nativeSurround ? "Native" : "Stereo"; }
    bool isBusesLayoutSupported (const BusesLayout& b) const override
    { return b.getMainInputChannelSet() == b.getMainOutputChannelSet()
        && (nativeSurround ? ChannelFormats::identify (b.getMainInputChannelSet()) >= 0 : b.getMainInputChannelSet() == juce::AudioChannelSet::stereo()); }
    void prepareToPlay (double, int) override { ring.clear(); cursor = 0; changeLatency (mode->get()); }
    void releaseResources() override {}
    using AudioPluginInstance::processBlock;
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        ++processCalls; const int delay = actualDelay.load();
        for (int s = 0; s < b.getNumSamples(); ++s)
        {
            const int read = (cursor + 4097 - delay) % 4097;
            for (int c = 0; c < b.getNumChannels(); ++c)
            { ring.setSample (c, cursor, b.getSample (c, s)); b.setSample (c, s, ring.getSample (c, read)); }
            if (++cursor == 4097) cursor = 0;
        }
    }
    const juce::String getName() const override { return "Delay fixture"; }
    bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {} const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& b) override { ++stateCalls; juce::MemoryOutputStream s (b, false); s.writeInt (mode->get()); }
    void setStateInformation (const void* data, int size) override
    { ++stateCalls; if (size >= 4) { juce::MemoryInputStream s (data, static_cast<std::size_t> (size), false); *mode = s.readInt(); changeLatency (mode->get()); } }
    bool hasEditor() const override { return false; } juce::AudioProcessorEditor* createEditor() override { return nullptr; }
};
struct Format final : juce::AudioPluginFormat
{
    std::vector<DelayEffect*> effects;
    juce::String getName() const override { return "LatencyTest"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& x) override { return x; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; } bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
    void createPluginInstance (const juce::PluginDescription& d, double, int, PluginCreationCallback done) override
    { auto p = std::make_unique<DelayEffect> (d.fileOrIdentifier.getIntValue(), d.category == "Native"); effects.push_back (p.get()); done (std::move (p), {}); }
};
Format& addFormat (PluginHost& host)
{ auto p = std::make_unique<Format>(); auto& result = *p; host.getFormatManager().addFormat (std::move (p)); return result; }
void load (PluginHost& host, int samples, bool surround = true)
{
    DelayEffect temp (samples, surround); bool done = false, ok = false;
    host.addPluginAsync (temp.getPluginDescription(), [&] (bool value, const juce::String&) { done = true; ok = value; });
    for (int n = 0; n < 100 && ! done; ++n) pump (5);
    check (done && ok, "Delay fixture did not load"); pump();
}
struct Notices final : juce::AudioProcessorListener
{
    int latency = 0, state = 0;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
    { latency += details.latencyChanged; state += details.nonParameterStateChanged; }
};
float timelineSample (std::int64_t sample, int channel)
{
    if (sample < 0) return 0;
    auto bits = static_cast<std::uint32_t> (sample) + 0x9e3779b9u * static_cast<std::uint32_t> (channel + 1);
    bits ^= bits >> 16; bits *= 0x7feb352du; bits ^= bits >> 15;
    return static_cast<float> (static_cast<int> (bits & 0xffffu) - 32768) / 65536.0f;
}
template <typename Sample> void longTimeline (bool insertDelay, bool bypass)
{
    DCCIAudioProcessor processor; auto& host = processor.getPluginHost(); addFormat (host);
    processor.setProcessingPrecision (std::is_same_v<Sample, double> ? juce::AudioProcessor::doublePrecision : juce::AudioProcessor::singlePrecision);
    processor.prepareToPlay (96000, 1024);
    if (insertDelay) { load (host, 64); load (host, 31); load (host, 997); }
    const int latency = insertDelay ? 1092 : 0;
    check (processor.getLatencySamples() == latency, "Long-run fixture reports its exact serial latency");
    Notices notices; processor.addListener (&notices);
    const int stateCalls = DelayEffect::stateCalls.load();
    const auto revision = host.getStateRevision();
    juce::AudioBuffer<Sample> audio (2, 1024); juce::MidiBuffer midi;
    constexpr int blocks[] { 1, 7, 37, 64, 127, 256, 511, 1024, 53, 512 };
    constexpr std::int64_t total = 96000LL * 600; // Ten minutes, simulated without wall-clock waits.
    std::int64_t offset = 0; int block = 0;
    while (offset < total)
    {
        const int size = static_cast<int> (juce::jmin<std::int64_t> (blocks[block++ % 10], total - offset));
        audio.setSize (2, size, false, false, true);
        for (int c = 0; c < 2; ++c)
        {
            auto* data = audio.getWritePointer (c);
            for (int s = 0; s < size; ++s) data[s] = static_cast<Sample> (timelineSample (offset + s, c));
        }
        if (bypass) processor.processBlockBypassed (audio, midi); else processor.processBlock (audio, midi);
        for (int c = 0; c < 2; ++c)
        {
            const auto* data = audio.getReadPointer (c);
            for (int s = 0; s < size; ++s)
                if (data[s] != static_cast<Sample> (timelineSample (offset + s - latency, c)))
                {
                    processor.removeListener (&notices);
                    std::cerr << "Timeline mismatch: precision=" << sizeof (Sample) * 8 << " delay=" << latency
                        << " bypass=" << bypass << " channel=" << c << " sample=" << offset + s << '\n';
                    throw std::runtime_error ("Long-running audio gained an offset, altered samples or lost phase alignment");
                }
        }
        check (processor.getLatencySamples() == latency, "Steady processing changed reported latency");
        offset += size;
    }
    processor.removeListener (&notices);
    check (DelayEffect::stateCalls.load() == stateCalls && host.getStateRevision() == revision,
           "Continuous processing called native state code or changed session state");
    check (notices.latency == 0, "Steady audio repeatedly requested DAW latency compensation updates");
    std::cout << "Ten-minute timeline passed: " << sizeof (Sample) * 8 << "-bit, delay=" << latency
        << ", bypass=" << bypass << ", frames=" << total << ", exact samples throughout\n";
}
void longRunningAlignment()
{
    longTimeline<float> (false, false); longTimeline<double> (false, false);
    // Float-only inserts deliberately exercise the wrapper's local conversion
    // path when the outer processor is running with 64-bit audio.
    longTimeline<float> (true, false); longTimeline<double> (true, false);
    longTimeline<float> (true, true); longTimeline<double> (true, true);
}
void impulse (DCCIAudioProcessor& p, int expected, bool bypass = false)
{
    const int channels = p.getMainBusNumOutputChannels();
    juce::AudioBuffer<float> b (channels, 37); juce::MidiBuffer midi;
    // Drain any old state before testing a fresh impulse.
    for (int i = 0; i < 130; ++i) { b.clear(); p.processBlock (b, midi); }
    const int calls = DelayEffect::stateCalls.load();
    for (int offset = 0; offset < expected + 80; offset += 37)
    {
        b.clear(); if (offset == 0) for (int c = 0; c < channels; ++c) b.setSample (c, 0, 1);
        if (bypass) p.processBlockBypassed (b, midi); else p.processBlock (b, midi);
        for (int c = 0; c < channels; ++c) for (int s = 0; s < 37; ++s)
            check (std::abs (b.getSample (c, s) - (offset + s == expected ? 1.0f : 0.0f)) < .00001f,
                   "Rendered audio disagrees with reported latency/channel alignment");
    }
    check (DelayEffect::stateCalls.load() == calls, "Latency DSP entered a native state getter/setter");
}
void serialAndChanges()
{
    DCCIAudioProcessor p; auto& host = p.getPluginHost(); auto& f = addFormat (host); p.prepareToPlay (48000, 64);
    check (p.getLatencySamples() == 0, "Empty wrapper adds latency"); impulse (p, 0);
    load (host, 64); load (host, 31); check (p.getLatencySamples() == 95, "Serial effect latency was not added"); impulse (p, 95);
    Notices notices; p.addListener (&notices); const auto revision = host.getStateRevision();
    std::thread worker ([&] { auto* mode = f.effects[0]->mode; mode->setValueNotifyingHost (mode->convertTo0to1 (1024)); }); worker.join(); pump();
    check (p.getLatencySamples() == 1055 && notices.latency > 0, "Background/spectral-style latency change did not reach DAW");
    check (host.getStateRevision() == revision && notices.state == 0, "Latency telemetry dirtied the saved session");
    impulse (p, 1055); notices.latency = 0; pump (250); check (notices.latency == 0, "Unchanged latency repeatedly restarts DAW PDC");
    const int processing = DelayEffect::processCalls.load(); impulse (p, 1055, true);
    check (DelayEffect::processCalls.load() == processing + 260, "Outer bypass invoked native DSP"); // only drain calls (130 blocks x 2 effects)
    const auto id = host.getPluginId (1); host.setPluginBypassedById (id, true); pump(); check (p.getLatencySamples() == 1024, "Effect bypass latency incorrect"); impulse (p, 1024);
    host.undoAsync(); pump(); check (p.getLatencySamples() == 1055, "Bypass Undo lost PDC");
    host.setMasterBypassed (true); pump(); check (p.getLatencySamples() == 0, "Master bypass retained wet latency"); impulse (p, 0);
    host.undoAsync(); pump(); check (p.getLatencySamples() == 1055, "Master bypass Undo lost PDC");
    // A real parameter edit updates the DSP delay and chronological history.
    auto* mode = f.effects[0]->mode;
    std::thread reset ([&] { mode->setValueNotifyingHost (mode->convertTo0to1 (64)); }); reset.join(); pump();
    mode->beginChangeGesture(); mode->setValueNotifyingHost (mode->convertTo0to1 (256)); mode->endChangeGesture(); pump();
    check (p.getLatencySamples() == 287, "Latency-changing parameter not forwarded"); impulse (p, 287);
    host.undoAsync(); pump(); check (p.getLatencySamples() == 95, "Mode Undo did not update PDC");
    host.redoAsync(); pump(); check (p.getLatencySamples() == 287, "Mode Redo did not update PDC");
    juce::MemoryBlock state; p.getStateInformation (state);
    DCCIAudioProcessor restored; auto& restoredFormat = addFormat (restored.getPluginHost()); restored.prepareToPlay (96000, 64);
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize())); pump (400);
    check (restored.getLatencySamples() == 287, "Project restore did not publish latency"); impulse (restored, 287);
    juce::String error; auto settings = host.copyPluginSettings (host.getPluginId (0), error);
    *restoredFormat.effects[0]->mode = 64; pump();
    bool done = false, ok = false;
    restored.getPluginHost().pastePluginSettingsAsync (restored.getPluginHost().getPluginId (0), settings,
        [&] (bool value, const juce::String& text) { done = true; ok = value; if (! value) std::cerr << "Paste: " << text << '\n'; }); pump (300);
    if (! done || ! ok || restored.getLatencySamples() != 287)
        std::cerr << "Paste result done=" << done << " ok=" << ok << " latency=" << restored.getLatencySamples() << " host=" << restored.getPluginHost().getLatencySamples() << '\n';
    check (done && ok && restored.getLatencySamples() == 287, "Paste settings did not update latency"); impulse (restored, 287);
    host.removePluginById (host.getPluginId (0)); pump(); check (p.getLatencySamples() == 31, "Removed effect retained latency");
    host.clearPlugins(); pump(); check (p.getLatencySamples() == 0, "Cleared chain retained latency");
    p.removeListener (&notices);
}
void remoteBypassLatency()
{
    DCCIAudioProcessor p; auto& host = p.getPluginHost(); addFormat (host); p.prepareToPlay (48000, 64);
    load (host, 64); load (host, 31);
    auto snapshot = host.createParameterSnapshot(); snapshot.getChild (1).setProperty ("bypassed", true, nullptr);
    host.applyParameterSnapshot (snapshot, true); pump();
    check (p.getLatencySamples() == 64, "Companion bypass retained the removed effect's latency"); impulse (p, 64);
    snapshot.getChild (1).setProperty ("bypassed", false, nullptr); host.applyParameterSnapshot (snapshot, true); pump();
    check (p.getLatencySamples() == 95, "Companion enable did not restore hosted latency"); impulse (p, 95);
    snapshot.getChild (0).setProperty ("bypassed", true, nullptr); host.applyParameterSnapshot (snapshot, false); pump();
    check (p.getLatencySamples() == 31, "Passive mirror bypass did not refresh latency"); impulse (p, 31);
}

void builtinRatioLatency()
{
    DCCIAudioProcessor processor; juce::MidiBuffer midi;
    for (float ratio : { 2.0f, 3.0f, 4.0f, 8.0f, 10.0f, 0.0f, 5.37f })
    {
        auto settings = processor.getPluginHost().getPreSpaceSettings();
        settings.open = settings.deesser = true; settings.ratio = ratio; settings.knee = PreSpaceFX::defaultKnee (ratio);
        processor.getPluginHost().setPreSpaceSettings (settings); processor.prepareToPlay (96000, 37); pump();
        check (processor.getLatencySamples() == 0, "Selectable built-in ratios add reported latency");
        juce::AudioBuffer<float> audio (2, 37); audio.clear(); audio.setSample (0, 0, .5f); audio.setSample (1, 0, .5f);
        processor.processBlock (audio, midi);
        check (std::abs (audio.getSample (0, 0)) > .00001f && audio.getSample (0, 0) == audio.getSample (1, 0),
            "Built-in ratio processing buffers or shifts the first input sample");
    }
}
void parallel()
{
    DCCIAudioProcessor p; auto& host = p.getPluginHost(); auto& f = addFormat (host);
    auto buses = p.getBusesLayout(); buses.inputBuses.set (0, ChannelFormats::layout (11)); buses.outputBuses.set (0, buses.inputBuses[0]);
    check (p.setBusesLayout (buses), "9.1.6 layout failed"); p.prepareToPlay (48000, 64); load (host, 72, false);
    check (f.effects.size() == 9 && p.getLatencySamples() == 72, "Parallel stereo latency was multiplied by copy count"); impulse (p, 72);
    f.effects.back()->changeLatency (255); pump(); check (p.getLatencySamples() == 255, "Longest parallel lane not reported"); impulse (p, 255);
    f.effects.back()->changeLatency (72); pump(); impulse (p, 72);
    auto* mode = f.effects.front()->mode; mode->beginChangeGesture(); mode->setValueNotifyingHost (mode->convertTo0to1 (512)); mode->endChangeGesture(); pump (300);
    check (p.getLatencySamples() == 512, "Linked mode change lost multichannel PDC"); impulse (p, 512);
}
void graphAlignment()
{
    juce::AudioProcessorGraph graph; graph.setPlayConfigDetails (2, 2, 48000, 64);
    auto wet = std::make_unique<DCCIAudioProcessor>(); auto& f = addFormat (wet->getPluginHost());
    wet->prepareToPlay (48000, 64); load (wet->getPluginHost(), 173);
    auto* effect = f.effects.front(); auto* wetRaw = wet.get();
    auto input = graph.addNode (std::make_unique<juce::AudioProcessorGraph::AudioGraphIOProcessor> (juce::AudioProcessorGraph::AudioGraphIOProcessor::audioInputNode));
    auto a = graph.addNode (std::move (wet)), b = graph.addNode (std::make_unique<DCCIAudioProcessor>());
    auto output = graph.addNode (std::make_unique<juce::AudioProcessorGraph::AudioGraphIOProcessor> (juce::AudioProcessorGraph::AudioGraphIOProcessor::audioOutputNode));
    for (const auto connection : { juce::AudioProcessorGraph::Connection {{ input->nodeID, 0 }, { a->nodeID, 0 }},
        {{ input->nodeID, 0 }, { b->nodeID, 0 }}, {{ a->nodeID, 0 }, { output->nodeID, 0 }}, {{ b->nodeID, 0 }, { output->nodeID, 1 }} })
        check (graph.addConnection (connection), "PDC graph connection failed");
    graph.prepareToPlay (48000, 64); pump();
    for (int latency : { 173, 1024 })
    {
        effect->changeLatency (latency); pump (250); check (wetRaw->getLatencySamples() == latency, "Graph wrapper latency incorrect");
        graph.prepareToPlay (48000, 64); effect->changeLatency (latency); pump (250);
        // AudioProcessorGraph requires its owner to respond to the latency
        // notification by rebuilding PDC, just as an actual DAW does.
        graph.rebuild();
        juce::AudioBuffer<float> audio (2, 64); juce::MidiBuffer midi;
        for (int i = 0; i < 100; ++i) { audio.clear(); graph.processBlock (audio, midi); }
        for (int offset = 0; offset < latency + 128; offset += 64)
        {
            audio.clear(); if (offset == 0) audio.setSample (0, 0, 1);
            graph.processBlock (audio, midi);
            for (int s = 0; s < 64; ++s)
            {
                if (std::abs (audio.getSample (0, s) - audio.getSample (1, s)) >= .00001f)
                    std::cerr << "Graph mismatch at " << offset + s << " wet=" << audio.getSample (0, s)
                        << " dry=" << audio.getSample (1, s) << " expected=" << latency << " declared=" << wetRaw->getLatencySamples()
                        << " graph=" << graph.getLatencySamples() << " native=" << effect->actualDelay.load() << '\n';
                check (std::abs (audio.getSample (0, s) - audio.getSample (1, s)) < .00001f,
                    "DAW-style compensated graph left wet/empty DCC-I tracks misaligned");
                check (std::abs (audio.getSample (0, s) - (offset + s == latency ? 1.0f : 0.0f)) < .00001f,
                    "Compensated graph produced the wrong impulse timing/value");
            }
        }
        // Follow the impulse with a continuous ten-minute signal, checking the
        // actual compensated wet and empty branches on every sample.
        constexpr std::int64_t total = 48000LL * 600;
        for (std::int64_t offset = 0; offset < total; offset += 64)
        {
            audio.clear();
            for (int s = 0; s < 64; ++s) audio.setSample (0, s, timelineSample (offset + s, 0));
            graph.processBlock (audio, midi);
            for (int s = 0; s < 64; ++s)
                check (audio.getSample (0, s) == audio.getSample (1, s)
                    && audio.getSample (0, s) == timelineSample (offset + s - latency, 0),
                    "Long-running compensated wet and empty tracks no longer null exactly");
        }
        std::cout << "Ten-minute compensated graph passed: latency=" << latency << ", exact wet/dry null throughout\n";
    }
    graph.releaseResources();
}

void unavailableLayout()
{
    DCCIAudioProcessor p; auto& host = p.getPluginHost(); auto& f = addFormat (host); p.prepareToPlay (48000, 64); load (host, 73);
    auto& effect = *f.effects[0]; auto layout = effect.getBusesLayout();
    layout.inputBuses.set (0, juce::AudioChannelSet::mono()); layout.outputBuses.set (0, layout.inputBuses[0]);
    check (effect.setBusesLayout (layout), "Unavailable-layout fixture failed");
    juce::AudioBuffer<float> audio (2, 32); audio.clear(); juce::MidiBuffer midi; p.processBlock (audio, midi); pump();
    check (p.getLatencySamples() == 0 && host.getPluginPlaybackWarning (0).isNotEmpty(), "Unavailable/dry effect retained wet PDC"); impulse (p, 0);
    layout.inputBuses.set (0, juce::AudioChannelSet::stereo()); layout.outputBuses.set (0, layout.inputBuses[0]);
    check (effect.setBusesLayout (layout), "Recovery-layout fixture failed"); audio.clear(); p.processBlock (audio, midi); pump();
    check (p.getLatencySamples() == 73 && host.getPluginPlaybackWarning (0).isEmpty(), "Recovered effect did not restore PDC"); impulse (p, 73);
}
}
int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-latency-tests", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
    try { builtinRatioLatency(); serialAndChanges(); remoteBypassLatency(); parallel(); graphAlignment(); unavailableLayout(); longRunningAlignment(); pump(); root.deleteRecursively();
        std::cout << "Latency passed: zero empty latency, serial sum, dynamic/background modes, no session dirtiness, bypass, undo/redo, save/restore, paste/removal, 9.1.6 parallel alignment, compensated graph and eight ten-minute exact sample timelines.\n"; return 0; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; pump (250); root.deleteRecursively(); return 1; }
}
