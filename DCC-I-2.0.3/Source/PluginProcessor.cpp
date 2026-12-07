#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ShutdownTrace.h"
#include "ConsoleLinkService.h"
#include "LogicBridge/NativeBridgeClient.h"
#include <cmath>

namespace
{
const juce::PluginHostType& detectedHost()
{
    // Host executable detection is module-wide, not a filesystem/path query
    // for every instance on every timer tick. Late AU wrapper IDs are checked
    // separately below.
    static const juce::PluginHostType host;
    return host;
}
}

// Broadcaster lists are UI-owned. A DAW may destroy processors on a worker
// while joining it from the UI, so neither take MessageManagerLock nor leave
// a raw processor pointer registered until a later dispatch turn.
class DCCIAudioProcessor::StateChangeListener final : public juce::ChangeListener,
                                                     public std::enable_shared_from_this<StateChangeListener>
{
public:
    StateChangeListener (std::shared_ptr<PluginHost> h, std::function<void(juce::ChangeBroadcaster*)> callback)
        : host (std::move (h)), notify (std::move (callback)) {}
    void attach()
    {
        if (onUiThread()) attachOnUi();
        else post ([self = shared_from_this()] { self->attachOnUi(); });
    }
    void detach()
    {
        enabled.store (false); // Future notifications cannot refer to a deleted processor.
        if (onUiThread()) detachOnUi();
        else post ([self = shared_from_this()] { self->detachOnUi(); });
    }
private:
    static bool onUiThread()
    {
        if (auto* manager = juce::MessageManager::getInstanceWithoutCreating())
            return manager->isThisTheMessageThread();
        return false;
    }
    void post (std::function<void()> callback)
    {
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr
            && juce::MessageManager::callAsync (std::move (callback))) return;
        // Host shutdown retains the module. If dispatch has stopped, preserve
        // the disabled subscription rather than leave dangling list pointers.
        new std::shared_ptr<StateChangeListener> (shared_from_this());
    }
    void attachOnUi()
    {
        if (! enabled.load() || attached) return;
        ChannelRegistry::get().addChangeListener (this); host->addChangeListener (this); attached = true;
    }
    void detachOnUi()
    {
        if (! attached) return;
        host->removeChangeListener (this); ChannelRegistry::get().removeChangeListener (this); attached = false;
    }
    void changeListenerCallback (juce::ChangeBroadcaster* source) override
    {
        auto keepAlive = shared_from_this(); // A host notification can re-enter owner destruction.
        if (enabled.load()) notify (source);
    }
    std::shared_ptr<PluginHost> host;
    const std::function<void(juce::ChangeBroadcaster*)> notify;
    std::atomic<bool> enabled { true };
    bool attached = false; // UI thread only
};

DCCIAudioProcessor::DCCIAudioProcessor()
    : juce::AudioProcessor (BusesProperties()
                            .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                            .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      pluginHost (PluginHost::createShared())
{
    outputParameter = new juce::AudioParameterFloat (juce::ParameterID { "output", 1 }, "DCC-I Output Trim", -60.0f, 12.0f, 0.0f);
    panParameter = new juce::AudioParameterFloat (juce::ParameterID { "pan", 1 }, "DCC-I Pan", -1.0f, 1.0f, 0.0f);
    soloParameter = new juce::AudioParameterBool (juce::ParameterID { "solo", 1 }, "DCC-I Solo", false);
    muteParameter = new juce::AudioParameterBool (juce::ParameterID { "mute", 1 }, "DCC-I Mute", false);
    linkParameter = new juce::AudioParameterBool (juce::ParameterID { "dawLink", 1 }, "DCC-I Fader Link", false, juce::AudioParameterBoolAttributes().withAutomatable (false));
    for (auto* parameter : std::initializer_list<juce::AudioProcessorParameter*> { outputParameter, panParameter, soloParameter, muteParameter, linkParameter })
    { addParameter (parameter); parameter->addListener (this); listenedParameters.push_back (parameter); }
    const auto bridgeParameter = [this] (const char* id, const char* name, float min, float max)
    {
        auto* parameter = new juce::AudioParameterFloat (juce::ParameterID { id, 1 }, name,
            juce::NormalisableRange<float> (min, max), 0.0f,
            juce::AudioParameterFloatAttributes().withAutomatable (false));
        addParameter (parameter); parameter->addListener (this); listenedParameters.push_back (parameter);
        return parameter;
    };
    reaperTrackIndex = bridgeParameter ("trackIndex", "DCC-I Track Index", 0, 16384);
    bridgeProject = bridgeParameter ("projectIndex", "DCC-I Project Index", 0, 128);
    dawVolume = bridgeParameter ("dawVolume", "DCC-I DAW Volume", -100, 12);
    dawPan = bridgeParameter ("dawPan", "DCC-I DAW Pan", -1, 1);
    dawSolo = bridgeParameter ("dawSolo", "DCC-I DAW Solo", 0, 1);
    dawMute = bridgeParameter ("dawMute", "DCC-I DAW Mute", 0, 1);
    bridgeHeartbeat = bridgeParameter ("bridgeHeartbeat", "DCC-I Bridge Heartbeat", 0, 1000000);
    bridgeRequestMask = bridgeParameter ("requestMask", "DCC-I Request Mask", 0, 31);
    bridgeRequestSequence = bridgeParameter ("requestSequence", "DCC-I Request Sequence", 0, 1000000);
    // Existing parameter IDs stay in place for old sessions. Runtime status
    // and commands no longer travel through those persistent FX parameters.
    addParameter (new juce::AudioParameterFloat (juce::ParameterID { "bridgeRuntime", 1 },
        juce::String (ReaperRuntime::parameterPrefix) + runtimeToken, juce::NormalisableRange<float> { 0, 1 }, 0,
        juce::AudioParameterFloatAttributes().withAutomatable (false)));
    for (int slot = 0; slot < HostedAutomationBank::capacity; ++slot)
        addParameter (new HostedAutomationParameter (pluginHost->getAutomationBank(), slot));
    runtimeDirectory = ReaperRuntime::pathFromUtf8 (DCCIFiles::supportDirectory().getChildFile ("ReaperBridge").getFullPathName().toStdString());
    bridgeRequest.created = ReaperRuntime::now();
    ReaperRuntime::write (ReaperRuntime::file (runtimeDirectory, runtimeToken.toStdString(), false), bridgeRequest);
    console->change = [this] (unsigned c, float v) { changeConsoleControl (c, v); };
    console->changeLink = [this] (bool on) { changeConsoleLink (on); };
    console->focusTrack = [this]
    {
        if (nativeBridge) nativeBridge->focus();
        else if (console->bridgeAvailable.load()) { pendingBridgeMask.fetch_or (16); triggerAsyncUpdate(); }
    };
    console->gesture = [this] (unsigned control, bool beginning) { if (nativeBridge) nativeBridge->gesture (control, beginning); };
    channelId = ChannelRegistry::get().add (pluginHost, console);
    linkService = ConsoleLinkService::acquire (juce::JUCEApplicationBase::isStandaloneApp());
    startTimerHz (10);
    if (const auto channel = ChannelRegistry::get().find (channelId))
    {
        savedName = channel->manualName;
        savedBank = channel->bank;
        savedOrder = channel->order;
        savedManualOrder = channel->manualOrder;
    }
    stateChangeListener = std::make_shared<StateChangeListener> (pluginHost,
        [this] (juce::ChangeBroadcaster* source) { changeListenerCallback (source); });
    stateChangeListener->attach();
}

DCCIAudioProcessor::~DCCIAudioProcessor()
{
    DCCITrace::Scope closeTrace (this, "DAW processor detach");
    stopTimer();
    console->change = {}; console->changeLink = {}; console->focusTrack = {}; console->gesture = {};
    for (auto* parameter : listenedParameters) parameter->removeListener (this);
    cancelPendingUpdate();
    stateChangeListener->detach();
    stateChangeListener.reset();
    // Other channel windows may still hold this host. Stop it when its owning
    // DAW processor unloads, rather than waiting for those UI references.
    for (auto& slot : pluginHost->getAutomationBank()->slots) slot.outer.store (nullptr);
    pluginHost->shutdown();
    ChannelRegistry::get().remove (channelId);
    nativeBridge.reset();
    linkService.reset();
    ReaperRuntime::remove (runtimeDirectory, runtimeToken.toStdString());
}

void DCCIAudioProcessor::parameterValueChanged (int, float)
{
    // AsyncUpdater posts to the OS message queue and may block. A DAW can
    // automate these controls on its audio thread, so only mark an atomic
    // flag there. The existing UI timer drains it without audio-thread posts.
    pendingParameterSync.store (true, std::memory_order_release);
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating())
        if (manager->isThisTheMessageThread()) triggerAsyncUpdate();
}

void DCCIAudioProcessor::syncConsoleParameters()
{
    console->outputDb.store (outputParameter->get());
    console->pan.store (panParameter->get());
    console->mute.store (muteParameter->get());
    console->solo.store (soloParameter->get());
    console->linked.store (false);
}

void DCCIAudioProcessor::handleAsyncUpdate()
{
    syncConsoleParameters();
    const auto mask = pendingBridgeMask.exchange (0);
    if (mask != 0 && console->bridgeAvailable.load())
        sendBridgeRequest (mask);
    ChannelRegistry::get().refreshSolo();
}

void DCCIAudioProcessor::timerCallback()
{
    pluginHost->getAutomationBank()->flushNotifications();
    const auto names = pluginHost->getAutomationBank()->namesRevision.load();
    if (names != observedAutomationNames)
    { observedAutomationNames = names; updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withParameterInfoChanged (true)); }
    setLatencySamples (pluginHost->getLatencySamples());
    if (pendingParameterSync.exchange (false, std::memory_order_acquire)) handleAsyncUpdate();
    pollBridge();
    if (observedConsoleRevision != console->revision.load())
    {
        observedConsoleRevision = console->revision.load();
        updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withNonParameterStateChanged (true));
    }
}

void DCCIAudioProcessor::sendBridgeRequest (unsigned mask)
{
    if (nativeBridge) { nativeBridge->setLinked(); return; }
    bridgeRequest.mask |= mask;
    bridgeRequest.linked = console->linked.load() ? 1u : 0u;
    bridgeRequest.db = outputParameter->get(); bridgeRequest.pan = panParameter->get();
    bridgeRequest.solo = soloParameter->get() ? 1u : 0u; bridgeRequest.mute = muteParameter->get() ? 1u : 0u;
    ++bridgeRequest.sequence; bridgeRequest.created = ReaperRuntime::now();
    bridgeRequestPending = ! ReaperRuntime::write (ReaperRuntime::file (runtimeDirectory, runtimeToken.toStdString(), false), bridgeRequest);
    lastBridgeLease = bridgeRequest.created;
}

void DCCIAudioProcessor::pollBridge()
{
   #if JUCE_MAC
    // AU host identification may arrive after construction (including the
    // separate AUHostingService process), so check again at the next UI tick.
    if (! nativeBridge && isLogicHost()) selectNativeBridge (DCCIBridgeHost::logic);
   #endif
    if (! nativeBridge && isLiveHost()) selectNativeBridge (DCCIBridgeHost::live);
    if (nativeBridge) { nativeBridge->poll(); return; }
    const auto now = ReaperRuntime::now();
    ReaperRuntime::Status status;
    const bool available = ReaperRuntime::read (ReaperRuntime::file (runtimeDirectory, runtimeToken.toStdString(), true), status)
        && ReaperRuntime::live (status.heartbeat, now);
    console->bridgeAvailable.store (available);
    if (available)
    {
        console->dawDb.store (static_cast<float> (status.db)); console->dawPan.store (static_cast<float> (status.pan));
        console->dawSolo.store (status.solo != 0); console->dawMute.store (status.mute != 0);
        ChannelRegistry::get().setHostPosition (channelId, status.track, status.project);
        if (status.acknowledged >= bridgeRequest.sequence) bridgeRequest.mask = 0;
    }
    if (bridgeRequestPending || now - lastBridgeLease >= 500)
    {
        bridgeRequest.created = now;
        bridgeRequest.linked = console->linked.load() ? 1u : 0u;
        bridgeRequestPending = ! ReaperRuntime::write (ReaperRuntime::file (runtimeDirectory, runtimeToken.toStdString(), false), bridgeRequest);
        lastBridgeLease = now;
    }
}

void DCCIAudioProcessor::changeConsoleControl (unsigned control, float value)
{
    if (nativeBridge && console->linked.load()) { nativeBridge->change (control, value); return; }
    juce::RangedAudioParameter* parameter = nullptr;
    switch (control)
    {
        case ConsoleMath::output: parameter = outputParameter; break;
        case ConsoleMath::pan: parameter = panParameter; break;
        case ConsoleMath::solo: parameter = soloParameter; break;
        case ConsoleMath::mute: parameter = muteParameter; break;
        default: return;
    }
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    parameter->endChangeGesture();
    console->setLocal (control, value);
    if (console->linked.load()) { pendingBridgeMask.fetch_or (control); triggerAsyncUpdate(); }
}

void DCCIAudioProcessor::changeConsoleLink (bool on)
{
    juce::ignoreUnused (on);
    // Retain the legacy parameter ID for old projects, but never reconnect
    // the independent trim to a native DAW mixer control.
    console->linked.store (false); bridgeRequest.mask &= 16u;
    if (linkParameter->get()) linkParameter->setValueNotifyingHost (0);

}

void DCCIAudioProcessor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == pluginHost.get())
    {
        // PDC changes have their own JUCE notification. Meter/latency updates
        // must not mark a saved DAW session as edited.
        setLatencySamples (pluginHost->getLatencySamples());
        const auto revision = pluginHost->getStateRevision();
        if (revision == observedHostStateRevision)
            return;
        observedHostStateRevision = revision;
        updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}
                               .withNonParameterStateChanged (true));
        return;
    }

    const auto channel = ChannelRegistry::get().find (channelId);
    if (! channel)
        return;
    if (savedName == channel->manualName && savedBank == channel->bank
        && savedOrder == channel->order && savedManualOrder == channel->manualOrder
        && savedGroup == channel->group && savedLinks == channel->linkMask)
        return;

    savedName = channel->manualName;
    savedBank = channel->bank;
    savedOrder = channel->order;
    savedManualOrder = channel->manualOrder;
    savedGroup = channel->group; savedLinks = channel->linkMask;
    updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}
                           .withNonParameterStateChanged (true));
}

void DCCIAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const auto layout = getChannelLayoutOfBus (false, 0);
    console->sourceSampleRate.store (sampleRate);
    console->setFormat (ChannelFormats::identify (layout));
    balanceSides.fill (0);
    for (int i = 0; i < layout.size(); ++i)
        balanceSides[static_cast<std::size_t> (i)] = ChannelFormats::balanceSide (layout.getTypeOfChannel (i));
    const bool linked = false;
    const bool silenced = ! linked && (muteParameter->get() || console->soloBlocked.load());
    const float level = linked ? 1.0f : silenced ? 0.0f : ConsoleMath::gain (outputParameter->get());
    const auto balance = ConsoleMath::stereoBalance (linked ? 0.0f : panParameter->get());
    for (std::size_t i = 0; i < outputSmoothers.size(); ++i)
    {
        auto& smoother = outputSmoothers[i];
        const auto side = balanceSides[i];
        smoother.reset (sampleRate, .015);
        // Resume at the saved gain. Starting at unity produces a burst and a
        // misleading output peak before the first 15 ms ramp has settled.
        smoother.setCurrentAndTargetValue (level * (side == 0 ? 1.0f : balance[side < 0 ? 0u : 1u]));
    }
    console->loudness.prepare (sampleRate, layout.size());
    pluginHost->prepareToPlay (sampleRate, samplesPerBlock, layout, isUsingDoublePrecision());
    setLatencySamples (pluginHost->getLatencySamples());
}

void DCCIAudioProcessor::releaseResources()
{
    pluginHost->releaseResources();
}

void DCCIAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    pluginHost->processBlockBypassed (buffer, midi);
}

void DCCIAudioProcessor::processBlockBypassed (juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi)
{
    pluginHost->processBlockBypassed (buffer, midi);
}

bool DCCIAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.inputBuses.size() != 1 || layouts.outputBuses.size() != 1) return false;
    if (layouts.getMainInputChannelSet() != layouts.getMainOutputChannelSet())
        return false;

    const auto format = ChannelFormats::identify (layouts.getMainOutputChannelSet());
    const auto selected = standaloneFormat.load();
    return format >= 0 && (selected < 0 || selected == format);
}

bool DCCIAudioProcessor::setStandaloneChannelFormat (int format)
{
    if (wrapperType != wrapperType_Standalone || ! ChannelFormats::valid (format)) return false;
    const auto previous = standaloneFormat.exchange (format);
    auto buses = getBusesLayout();
    buses.inputBuses.set (0, ChannelFormats::layout (format));
    buses.outputBuses.set (0, ChannelFormats::layout (format));
    if (! setBusesLayout (buses)) { standaloneFormat.store (previous); return false; }
    console->setFormat (format);
    return true;
}

template <typename Sample>
void DCCIAudioProcessor::processAudio (juce::AudioBuffer<Sample>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    console->measure (buffer, true);
    console->previewAudio.capture (buffer, midi, console->sourceSampleRate.load(), console->channelFormat.load(), getPlayHead());
    pluginHost->processBlock (buffer, midi, getPlayHead());
    pluginHost->getAutomationBank()->flushNotifications();
    const bool linked = false;
    const bool silenced = ! linked && (muteParameter->get() || console->soloBlocked.load());
    const float level = linked ? 1.0f : silenced ? 0.0f : ConsoleMath::gain (outputParameter->get());
    const auto balance = ConsoleMath::stereoBalance (linked ? 0.0f : panParameter->get());
    for (int channel = 0; channel < juce::jmin (getMainBusNumOutputChannels(), buffer.getNumChannels()); ++channel)
    {
        auto& smoother = outputSmoothers[static_cast<std::size_t> (channel)];
        const auto side = balanceSides[static_cast<std::size_t> (channel)];
        smoother.setTargetValue (level * (side == 0 ? 1.0f : balance[side < 0 ? 0u : 1u]));
        if (smoother.isSmoothing())
        {
            auto* samples = buffer.getWritePointer (channel);
            for (int sample = 0; sample < buffer.getNumSamples(); ++sample) samples[sample] *= smoother.getNextValue();
        }
        else if (const auto gain = smoother.getCurrentValue(); gain != 1.0f)
        {
            // Keep the 15 ms click-free ramps, but skip unity multiplication
            // and use JUCE's vector operations for settled output gain/mute.
            buffer.applyGain (channel, 0, buffer.getNumSamples(), gain);
        }
    }
    console->measure (buffer, false);
    if (console->loudness.isOnline())
    {
        const auto position = getPlayHead() ? getPlayHead()->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>();
        console->loudness.process (buffer.getArrayOfReadPointers(), buffer.getNumChannels(), buffer.getNumSamples(),
            console->sourceSampleRate.load(), position ? position->getIsPlaying() : true,
            position.hasValue(), position ? position->getTimeInSeconds().orFallback (0.0) : 0.0);
    }
}

void DCCIAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) { processAudio (buffer, midi); }
void DCCIAudioProcessor::processBlock (juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi) { processAudio (buffer, midi); }

juce::AudioProcessorEditor* DCCIAudioProcessor::createEditor()
{
    return new DCCIAudioProcessorEditor (*this);
}

juce::Point<int> DCCIAudioProcessor::getLastEditorSize() const noexcept
{
    const auto packed = editorSize.load();
    return { static_cast<int> (packed >> 32), static_cast<int> (packed & 0xffffffffu) };
}
void DCCIAudioProcessor::rememberEditorSize (int width, int height) noexcept
{
    const auto w = static_cast<std::uint64_t> (juce::jlimit (1120, 4096, width));
    const auto h = static_cast<std::uint64_t> (juce::jlimit (720, 2160, height));
    editorSize.store ((w << 32) | h);
}
void DCCIAudioProcessor::notifyEditorSizeChanged()
{
    // An explicit DAW save may have already captured a just-finished resize.
    // Do not put its modified indicator back after exporting that same size.
    if (editorSize.load() == exportedEditorSize.load()) return;
    updateHostDisplay (juce::AudioProcessorListener::ChangeDetails {}.withNonParameterStateChanged (true));
}

void DCCIAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    DCCITrace::Scope saveTrace (this, "DAW save snapshot v2");
    auto state = pluginHost->createStateForHost();
    if (const auto channel = ChannelRegistry::get().find (channelId))
    {
        state.setProperty ("channelName", channel->manualName, nullptr);
        state.setProperty ("channelBank", channel->bank, nullptr);
        state.setProperty ("channelOrder", channel->order, nullptr);
        state.setProperty ("manualOrder", channel->manualOrder, nullptr);
        state.setProperty ("consoleGroup", channel->group, nullptr);
        state.setProperty ("consoleGroupLinks", static_cast<int> (channel->linkMask), nullptr);
    }
    state.setProperty ("channelFormat", console->channelFormat.load(), nullptr);
    const auto size = getLastEditorSize();
    exportedEditorSize.store ((static_cast<std::uint64_t> (size.x) << 32) | static_cast<std::uint64_t> (size.y));
    state.setProperty ("editorWidth", size.x, nullptr); state.setProperty ("editorHeight", size.y, nullptr);
    state.setProperty ("consoleOutput", outputParameter->get(), nullptr);
    state.setProperty ("consolePan", panParameter->get(), nullptr);
    state.setProperty ("consoleSolo", soloParameter->get(), nullptr);
    state.setProperty ("consoleMute", muteParameter->get(), nullptr);
    state.setProperty ("consoleLinked", false, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void DCCIAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;

    auto state = juce::ValueTree::fromXml (*xml);
    if (! state.isValid())
        return;

    rememberEditorSize (static_cast<int> (state.getProperty ("editorWidth", 1440)),
                        static_cast<int> (state.getProperty ("editorHeight", 820)));
    exportedEditorSize.store (editorSize.load());

    ChannelRegistry::get().restore (channelId,
                                    state.getProperty ("channelName").toString(),
                                    state.getProperty ("channelBank", "Main").toString(),
                                    static_cast<double> (state.getProperty ("channelOrder", 0.0)),
                                    static_cast<bool> (state.getProperty ("manualOrder", false)));
    ChannelRegistry::get().setGroup (channelId, static_cast<int> (state.getProperty ("consoleGroup", 0)));
    ChannelRegistry::get().setGroupLinks (channelId, static_cast<unsigned> (static_cast<int> (state.getProperty ("consoleGroupLinks", 0))));
    *outputParameter = static_cast<float> (state.getProperty ("consoleOutput", 0.0f));
    *panParameter = static_cast<float> (state.getProperty ("consolePan", 0.0f));
    *soloParameter = static_cast<bool> (state.getProperty ("consoleSolo", false));
    *muteParameter = static_cast<bool> (state.getProperty ("consoleMute", false));
    *linkParameter = false;
    syncConsoleParameters();
    ChannelRegistry::get().refreshSolo();
    pluginHost->restoreStateAsync (state);
}

void DCCIAudioProcessor::updateTrackProperties (const TrackProperties& properties)
{
    // Some hosts send an empty name alongside a colour-only update. Keep the
    // last useful track name rather than briefly replacing it with Channel N.
    if (properties.name && properties.name->isNotEmpty())
    {
        ChannelRegistry::get().setHostName (channelId, *properties.name);
        if (nativeBridge) nativeBridge->setName (*properties.name);
    }

   #if DCCI_JUCE_TRACK_INDEX
    ChannelRegistry::get().setHostPosition (channelId, properties.channelIndex,
                                           properties.channelIndexNamespaceOrder);
   #endif
}

bool DCCIAudioProcessor::isLogicHost() const
{
    return (nativeBridge && nativeBridge->host() == DCCIBridgeHost::logic) || detectedHost().isLogic()
        || juce::PluginHostType::hostIdReportedByWrapper == "com.apple.logic.pro"
        || juce::PluginHostType::hostIdReportedByWrapper == "com.apple.mobilelogic";
}
bool DCCIAudioProcessor::isLiveHost() const
{
    return (nativeBridge && nativeBridge->host() == DCCIBridgeHost::live) || detectedHost().isAbletonLive();
}
void DCCIAudioProcessor::selectNativeBridge (DCCIBridgeHost host)
{
    if (nativeBridge) return;
    ReaperRuntime::remove (runtimeDirectory, runtimeToken.toStdString());
    pendingBridgeMask.store (0); bridgeRequestPending = false;
    nativeBridge = std::make_unique<DCCINativeBridgeClient> (host, runtimeToken, channelId, console);
}
#if DCCI_TEST_FILES
void DCCIAudioProcessor::useLogicBridgeForTesting() { selectNativeBridge (DCCIBridgeHost::logic); }
void DCCIAudioProcessor::useLiveBridgeForTesting() { selectNativeBridge (DCCIBridgeHost::live); }
#endif

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DCCIAudioProcessor();
}
