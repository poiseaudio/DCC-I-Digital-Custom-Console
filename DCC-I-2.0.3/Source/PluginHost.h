#pragma once

#include <JuceHeader.h>
#include "PluginCpuMeter.h"
#include <set>
#include <atomic>
#include <array>
#include <bit>
#include <cstdint>
#include <functional>
#include <memory>
#include <map>
#include <vector>
#include "AtomicSharedPtr.h"
#include "UndoHistory.h"
#include "ChannelFormats.h"
#include "LatencyDelay.h"
#include "ControlLinks.h"
#include "PreSpaceFX.h"
#include "HostedAutomation.h"

class PluginScanner;

class PluginHost final : public juce::ChangeBroadcaster,
                         public std::enable_shared_from_this<PluginHost>,
                         private juce::AsyncUpdater,
                         private juce::Timer
{
public:
    using LoadCallback = std::function<void (bool, const juce::String&)>;

    struct EditorLifecycleListener
    {
        virtual ~EditorLifecycleListener() = default;
        // id == 0 means the entire chain is being cleared.
        virtual void hostedPluginWillChange (std::uint64_t id) = 0;
        virtual void hostedEditorsTakenByAnotherWindow() = 0;
    };

    PluginHost();
    ~PluginHost() override;
    // Do not make a DAW unload worker wait for message-thread destructors.
    static std::shared_ptr<PluginHost> createShared();
    void shutdown();
    bool isShuttingDown() const noexcept { return shuttingDown.load(); }

    void prepareToPlay (double sampleRate, int maximumBlockSize,
                        const juce::AudioChannelSet& = juce::AudioChannelSet::stereo(), bool useDouble = false);
    int getChannelFormat() const noexcept { return currentFormat.load(); }
    // Atomic, published by the UI dispatcher. Parallel speaker copies count
    // once; serial effects add. No native getters are used by the DAW callback.
    int getLatencySamples() const noexcept { return chainLatency.load (std::memory_order_acquire); }
    void setMirrorChannelFormat (int);
    // UI only: native editors may read their last playhead between blocks.
    // Retain small preview playheads until this host finishes native cleanup.
    void retainPreviewPlayHead (std::shared_ptr<juce::AudioPlayHead> p) { previewPlayHeads.push_back (std::move (p)); }

    void releaseResources();

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&, juce::AudioPlayHead*);
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&, juce::AudioPlayHead*);
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&);

    void addPluginAsync (const juce::PluginDescription&, LoadCallback = {});
    // Group edits are dispatched only on the message thread; listeners only
    // mark atomic dirty flags. Exact identity and slot are checked on receipt.
    void setGroupPluginTracking (bool);
    void addGroupedPluginAsync (const juce::ValueTree&, LoadCallback = {});
    juce::ValueTree groupParameterValues (int slot) const;
    void applyGroupedParameters (const juce::ValueTree&);
    struct GroupPluginSlot { std::uint64_t id; juce::String description; };
    std::vector<GroupPluginSlot> groupPluginSlots() const;
    void removeGroupedPlugin (int slot, std::uint64_t expected, const juce::String& description);
    void applyGroupedReorder (int slot, int destination, std::uint64_t expected, const juce::String& description);
    juce::ValueTree groupBypassValue (int slot) const;
    void applyGroupedBypass (int slot, std::uint64_t expected, const juce::String& description, bool bypass);
    bool recordRemoteGroupEdit (const juce::ValueTree&);
    juce::ValueTree takeRemoteGroupEdits();
    void publishRemoteGroupEdits (const juce::ValueTree& previous, const juce::ValueTree& edits);
    void dispatchPendingGroupControls() { drainGroupedParameters(); }
    std::uint64_t getChainGeneration() const noexcept { return chainGeneration; }
    void removePlugin (int index);
    void removePluginById (std::uint64_t id);
    void movePluginById (std::uint64_t id, int direction);
    void movePluginToIndexById (std::uint64_t id, int destination);
    void clearPlugins();
    bool isEditingChain() const noexcept { return editingChainDepth.load() != 0; }
    std::uint64_t getRegistryRevision() const noexcept { return registryRevision; }
    std::uint64_t getStateRevision() const noexcept { return stateRevision; }
    // Chain queries and editing are message-thread operations. Audio callbacks
    // use processBlock and never inspect the editor's chain metadata.
    int getNumPlugins() const;
    juce::String getPluginName (int index) const;
    juce::String getPluginPlaybackWarning (int index) const;
    juce::String getPluginProcessingDescription (int index) const;
    std::uint64_t getPluginId (int index) const;
    bool isPluginBypassedById (std::uint64_t id) const;
    void setPluginBypassedById (std::uint64_t id, bool bypass);
    // Per-channel switch; individual effect bypass settings remain intact.
    bool isMasterBypassed() const noexcept { return masterBypassed.load(); }
    void setMasterBypassed (bool bypass);
    std::unique_ptr<juce::AudioProcessorEditor> createHostedEditor (int index);
    void retireHostedEditor (std::uint64_t id, std::unique_ptr<juce::AudioProcessorEditor>);
    void addEditorLifecycleListener (EditorLifecycleListener* listener) { editorListeners.add (listener); }
    void removeEditorLifecycleListener (EditorLifecycleListener* listener) { editorListeners.remove (listener); }
    void claimEditorView (EditorLifecycleListener*);
    void releaseEditorView (EditorLifecycleListener*);
    bool hasEditorView() const noexcept { return activeEditorView != nullptr; }
    bool containsPlugin (std::uint64_t id) const { return activeEffect (id) != nullptr; }
    // Controller-app mirrors only: retire unviewed native banks without
    // retaining Undo instances or touching an editor owned by another window.
    bool unloadUnviewedMirror();

    juce::AudioPluginFormatManager& getFormatManager() noexcept { return formatManager; }
    juce::KnownPluginList& getKnownPluginList() noexcept { return knownPlugins; }
    const juce::KnownPluginList& getKnownPluginList() const noexcept { return knownPlugins; }

    void startScan (bool retryFailed = false);
    void stopScan();
    bool clearPluginCache (juce::String& error);
    void reloadKnownPlugins();
    bool isScanning() const;
    float getScanProgress() const;
    juce::String getScanStatus() const;

    // UI callers capture current native state without taking the audio lock.
    // DAW save workers read the last UI snapshot plus live parameter mirrors;
    // they never wait for a native plugin's MessageManagerLock.
    juce::ValueTree createState() const;
    // Host save callbacks may hold DAW locks even on the UI thread. Use only
    // the published native snapshot and live controls in every DAW callback.
    juce::ValueTree createStateForHost() const { return copyStateSnapshot(); }
    juce::ValueTree createParameterSnapshot() const;
    void applyParameterSnapshot (const juce::ValueTree&, bool recordEdit = false);
    void synchroniseRemoteState (const juce::ValueTree&, LoadCallback = {});
    void restoreStateAsync (const juce::ValueTree&);
    void pasteEffectsAsync (const juce::ValueTree&, LoadCallback);
    // Explicit UI copy captures only this effect. Paste stages a replacement
    // privately, preserving the rest of the chain and the target bypass.
    juce::ValueTree copyPluginSettings (std::uint64_t id, juce::String& error);
    bool canPastePluginSettings (std::uint64_t id, const juce::ValueTree&) const;
    void pastePluginSettingsAsync (std::uint64_t id, const juce::ValueTree&, LoadCallback = {});
    bool isPastingEffects() const noexcept { return pasteOperation != nullptr; }
    bool isBusy() const;
    bool canUndo() const;
    bool canRedo() const;
    juce::String getUndoDescription() const;
    juce::String getRedoDescription() const;
    void undoAsync (LoadCallback = {});
    void redoAsync (LoadCallback = {});
    // Console gestures join the same chronological history as hosted edits.
    using ConsoleReplay = std::function<bool (bool undo, juce::String& error)>;
    bool beginConsoleGesture();
    void finishConsoleGesture (ConsoleReplay = {}, const juce::String& actionName = "Change output trim");

    // Per-chain presentation follows the global preference until overridden.
    int getChainLayout() const noexcept { return chainLayout.load(); } // -1 global, 0 vertical, 1 horizontal
    void setChainLayout (int);
    PreSpaceFX::Settings getPreSpaceSettings() const noexcept { return preSpace.settings(); }
    void setPreSpaceSettings (PreSpaceFX::Settings, bool record = true);
    float getDeesserReduction() const noexcept
    {
        const auto settings = preSpace.settings();
        if (! settings.open || ! settings.deesser || masterBypassed.load()) return 0;
        const auto remote = mirrorDeesserReduction.load (std::memory_order_relaxed);
        return remote >= 0 ? remote : preSpace.gainReduction();
    }
    bool isPluginFolded (std::uint64_t id) const;
    void setPluginFolded (std::uint64_t id, bool folded);
    void setAllPluginsFolded (bool folded);
    void addCpuMeterReader (bool add) noexcept { cpuMeterReaders.fetch_add (add ? 1 : -1); }
    bool isCpuMeterRequested() const noexcept { return cpuMeterReaders.load() > 0; }
    void setRemoteCpuRequested (bool requested) noexcept { remoteCpuRequested.store (requested); }
    DCCICpu::Snapshot getPluginCpu (std::uint64_t id) const;
    juce::ValueTree createCpuTelemetry() const;
    void setMirrorCpuTelemetry (const juce::ValueTree&);
    // Incoming meter telemetry is separate from parameters and saved history.
    // The app can display source GR while native analyzer DSP stays disabled.
    void setMirrorDeesserReduction (float value) noexcept
    { mirrorDeesserReduction.store (std::isfinite (value) ? juce::jmax (0.0f, value) : 0.0f, std::memory_order_relaxed); }
    struct AutomationAssignment { juce::String instance, parameter, label; };
    std::shared_ptr<HostedAutomationBank> getAutomationBank() const { return automationBank; }
    AutomationAssignment getAutomationAssignment (int slot) const;
    bool assignAutomation (int slot, std::uint64_t effect, const juce::String& parameter, juce::String& error);
    void clearAutomation (int slot);
    int firstFreeAutomationSlot() const;
    bool renamePlugin (std::uint64_t, const juce::String&);
    juce::String getPluginAlias (std::uint64_t) const;
    struct PluginControl { juce::String id, name; bool automatable = true; };
    std::vector<PluginControl> getPluginControls (std::uint64_t) const;
    ControlLinks::Assignment getControlLink (std::uint64_t, int) const;
    bool setControlLink (std::uint64_t, int, const ControlLinks::Assignment&, juce::String& error);
    bool toggleControlLink (std::uint64_t, int, juce::String& error);

private:
    template <typename SampleType>
    void processImpl (juce::AudioBuffer<SampleType>&, juce::MidiBuffer&, juce::AudioPlayHead*, bool dryOnly = false);

    void addPluginAsyncImpl (const juce::PluginDescription&, LoadCallback, juce::ValueTree initial, bool announce);
    void drainGroupedParameters();
    void resetGroupedParameters();
    std::atomic<bool> groupPluginTracking { false };
    inline static thread_local bool applyingGroupPlugin = false;
    inline static thread_local bool recordingRemoteGroupEdit = false;
    juce::ValueTree remoteGroupEdits; // explicit companion actions, never saved/replayed by Undo
    void registerFormats();
    void createPluginInstanceAsync (const juce::PluginDescription&, double, int,
                                   juce::AudioPluginFormat::PluginCreationCallback);
    void handleAsyncUpdate() override;
    void restoreNextPlugin();
    void finishRestoringEffect (std::uint64_t id, std::uint64_t generation, const juce::ValueTree&);
    bool finishShutdown();
    bool disposeNextClosingEffect();
    void finishShutdownWhenIdle();
    static void destroyWhenIdle (PluginHost*, std::shared_ptr<juce::ScopedJuceInitialiser_GUI>);
    bool releaseResourcesNow (std::uint64_t generation = 0);
    void flushRetiredEditors();
    void endChainEdit();
    void markLatencyDirty() noexcept;
    void refreshLatency();
    struct ParameterMirror
    {
        explicit ParameterMirror (int requested = 64)
            : capacity (juce::jmax (64, requested)), values (std::make_unique<std::atomic<std::uint64_t>[]> (static_cast<std::size_t> (capacity))) {}
        // The upper word tags each write. A UI capture cannot overwrite an
        // automation notification that raced its parameter getter (even ABA).
        static std::uint64_t next (std::uint64_t previous, float value) noexcept
        { return ((previous + (std::uint64_t { 1 } << 32)) & 0xffffffff00000000ULL) | std::bit_cast<std::uint32_t> (value); }
        static float value (std::uint64_t entry) noexcept
        { return std::bit_cast<float> (static_cast<std::uint32_t> (entry)); }
        void store (int index, float v) noexcept
        {
            auto& entry = values[static_cast<std::size_t> (index)];
            auto previous = entry.load (std::memory_order_relaxed);
            while (! entry.compare_exchange_weak (previous, next (previous, v), std::memory_order_relaxed)) {}
            revision.fetch_add (1, std::memory_order_release);
        }
        std::atomic<std::uint64_t> revision { 0 };
        const int capacity;
        std::unique_ptr<std::atomic<std::uint64_t>[]> values;
        std::atomic<bool> settlingStateCapture { false };
        std::uint64_t stateCaptureEpoch = 0; // UI thread only
    };
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    struct BypassState
    {
        BypassState (bool on = false) noexcept : value (on) {}
        BypassState (const BypassState& other) noexcept : value (other.value.load()) {}
        BypassState& operator= (const BypassState& other) noexcept { return *this = other.value.load(); }
        BypassState& operator= (bool on) noexcept { value.store (on); return *this; }
        operator bool() const noexcept { return value.load(); }
        std::atomic<bool> value;
    };
    struct EffectStateSnapshot
    {
        juce::ValueTree nativeState;
        juce::StringArray parameterIds;
        std::shared_ptr<ParameterMirror> parameters;
        bool bypassed = false;
        std::uint64_t automationId = 0;
    };
    struct ChainStateSnapshot
    {
        std::vector<EffectStateSnapshot> effects;
        juce::ValueTree pendingRestore;
        juce::ValueTree options;
    };
    struct ChainEditScope
    {
        explicit ChainEditScope (PluginHost& h) : host (h) { ++host.editingChainDepth; }
        ~ChainEditScope() { host.endChainEdit(); }
        PluginHost& host;
    };

    struct EffectChangeListener final : juce::AudioProcessorListener
    {
        EffectChangeListener (PluginHost&, juce::AudioPluginInstance&, std::uint64_t,
                              std::shared_ptr<ParameterMirror>, std::shared_ptr<std::atomic<int>>,
                              std::shared_ptr<ControlLinks>);
        ~EffectChangeListener() override;
        std::atomic<bool> groupDirty { false }, groupManual { false };
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override;
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override;
        void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override;
        void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override;
        PluginHost& owner;
        juce::AudioPluginInstance& processor;
        const std::uint64_t id;
        const std::shared_ptr<ParameterMirror> parameterMirror;
        const std::shared_ptr<std::atomic<int>> latency;
        const std::shared_ptr<ControlLinks> controlLinks;
        std::atomic<int> gestures { 0 };
        void refreshGroupWritable(); // message thread only
        std::atomic<bool> groupLayoutDirty { false };
        static constexpr int trackedParameters = 8192;
        std::array<std::atomic<std::uint64_t>, trackedParameters / 64> groupWritable {};
        std::array<std::atomic<std::uint64_t>, trackedParameters / 64> changedControls {};
        std::atomic<bool> changedAllControls { false }, nativeStateChanged { false };
    };

    struct LaneLatencyListener final : juce::AudioProcessorListener
    {
        LaneLatencyListener (PluginHost&, juce::AudioPluginInstance&, std::shared_ptr<std::atomic<int>>);
        ~LaneLatencyListener() override;
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override;
        PluginHost& owner;
        juce::AudioPluginInstance& processor;
        const std::shared_ptr<std::atomic<int>> latency;
    };

    std::set<juce::String> foldedPluginUids; // UI only, per track; never changes audio.
    bool currentDoublePrecision = false;
    std::atomic<bool> mirrorCpuAvailable { false }, remoteCpuRequested { false };
    std::atomic<int> cpuMeterReaders { 0 };
    std::map<juce::String, DCCICpu::Snapshot> mirrorCpu;
    struct ProcessingLane
    {
        // The first lane uses the visible instance; remaining lanes own hidden
        // processors only. Editors are never created for the copies.
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        std::shared_ptr<std::atomic<int>> latency = std::make_shared<std::atomic<int>> (0);
        std::unique_ptr<LaneLatencyListener> latencyListener;
        std::unique_ptr<LatencyDelay> alignment;
        juce::AudioBuffer<float> buffer, view;
        juce::AudioBuffer<double> doubleBuffer, doubleView;
        juce::MidiBuffer midi;
        std::array<int, 2> channels { -1, -1 };
        bool prepared = false;
        ~ProcessingLane();
    };
    struct Effect
    {
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        BypassState bypassed;
        std::uint64_t id = 0;
        bool isPrepared = false;
        // Destroyed before plugin, including when an Effect is moved/erased.
        std::unique_ptr<EffectChangeListener> listener;
        std::vector<float> groupValues;
        std::shared_ptr<std::atomic<int>> latency = std::make_shared<std::atomic<int>> (0);
        // Owned storage and a reusable view for formats that require aux buses.
        // Allocated during preparation, never in the audio callback.
        juce::AudioBuffer<float> auxiliaryBuffer {};
        juce::AudioBuffer<float> processingView {};
        // A DAW may close its window before unloading the processor. Keep its
        // detached native editor with that exact processor until UI dispatch.
        std::unique_ptr<juce::AudioProcessorEditor> retiredEditor {};
        juce::String diagnosticName {};
        juce::String alias, automationUid { juce::Uuid().toString() };
        std::shared_ptr<std::atomic<bool>> playbackUnavailable = std::make_shared<std::atomic<bool>> (false);
        std::vector<std::unique_ptr<ProcessingLane>> lanes;
        std::shared_ptr<std::atomic<bool>> replicasSynchronized = std::make_shared<std::atomic<bool>> (true);
        juce::AudioChannelSet playbackLayout, laneLayout;
        juce::MemoryBlock replicatedState;
        std::uint64_t replicatedParameterRevision = 0;
        std::vector<float> capturedParameters;
        EffectStateSnapshot savedState { {}, {}, std::make_shared<ParameterMirror>(), false };
        std::shared_ptr<ControlLinks> controlLinks = std::make_shared<ControlLinks>();
        std::shared_ptr<DCCICpu::Meter> cpu = std::make_shared<DCCICpu::Meter>();
        juce::AudioBuffer<float> singleConversion, singleView;
        juce::AudioBuffer<double> doubleAuxiliary, doubleView;

    };

    Effect* activeEffect (std::uint64_t);
    const Effect* activeEffect (std::uint64_t) const;
    void drainControlLinks();
    void refreshAutomationBindings();
    inline static thread_local bool applyingAutomation = false;
    void drainAutomationValues(); // audio owns pluginLock; UI owns a ChainEditScope
    juce::String serialiseAutomation() const;
    void restoreAutomation (const juce::String&);
    std::shared_ptr<HostedAutomationBank> automationBank = std::make_shared<HostedAutomationBank>();
    std::array<AutomationAssignment, HostedAutomationBank::capacity> automationAssignments;

    void bindControlLinks (Effect&);
    static juce::String serialiseControlLinks (const ControlLinks&);
    void restoreControlLinks (Effect&, const juce::ValueTree&);
    juce::ValueTree auxiliaryState() const;
    void restoreAuxiliaryState (const juce::ValueTree&);
    static void retireNativeEffect (Effect&&);
    void archiveInactiveEffect (Effect&);
    void reloadHistoryEffectsAsync (const juce::ValueTree&, int, LoadCallback);

    bool refreshEffectState (Effect&, juce::String* error = nullptr, bool forceNativeState = false);
    void refreshStateSnapshot();
    void publishStateSnapshot();
    juce::ValueTree copyStateSnapshot() const;
    static void restoreParameterSnapshot (juce::AudioPluginInstance&, const juce::ValueTree&);
    static int configureBuses (juce::AudioPluginInstance&, const juce::AudioChannelSet&);
    void configurePluginForPlayback (Effect&, double sampleRate, int blockSize, const juce::AudioChannelSet&);
    void synchronizeReplicas (Effect&, bool nativeStateChanged);
    std::vector<std::unique_ptr<ProcessingLane>> makeProcessingLanes (
        Effect&, const juce::AudioChannelSet&, double, int, const juce::MemoryBlock&);
    static void releaseEffectPlayback (Effect&);
    void setPlaybackUnavailable (Effect&, bool) noexcept;

    struct PendingPaste
    {
        ~PendingPaste()
        {
            for (auto& effect : staged)
                disposeEffect (effect);
        }

        juce::ValueTree state;
        std::vector<Effect> staged;
        LoadCallback callback;
        std::uint64_t generation = 0;
        int nextIndex = 0;
        bool allowUnavailable = false; // Remote UI mirrors retain incompatible native editors.
        std::uint64_t settingsTarget = 0; // 0 replaces the complete chain.
    };

    void stageNextPasteEffect (const std::shared_ptr<PendingPaste>&);
    void commitPaste (const std::shared_ptr<PendingPaste>&);
    void finishPasteWithError (const std::shared_ptr<PendingPaste>&, const juce::String&);
    void cancelPaste (const juce::String&);
    void replaceEffectsAsync (const juce::ValueTree&, LoadCallback, bool allowUnavailable = false);
    void attachEffectListeners();
    bool noteHostedChange (std::uint64_t, int, bool hasGesture);
    void timerCallback() override;
    juce::ValueTree createHistoryState() const;
    void resetHistory();
    void captureHistory (const juce::String& name);
    void flushPendingSettings();
    juce::String pendingSettingsName() const;
    void replayHistoryAsync (bool undo, LoadCallback);
    bool restoreHistoryState (const juce::ValueTree&, const juce::ValueTree& action, bool restoreParameters, juce::String& error);
    void trimInactiveEffects();
    void destroyInactiveEffects();
    static void disposeEffect (Effect&);
    static void disposeEditor (std::unique_ptr<juce::AudioProcessorEditor>, const juce::String&);
    static std::size_t stateSize (const juce::ValueTree&);

    std::shared_ptr<juce::ScopedJuceInitialiser_GUI> dispatcherLifetime;
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    std::unique_ptr<PluginScanner> scanner;
    juce::String loadedRegistryStamp;
    double lastRegistryCheck = 0.0;

    mutable juce::SpinLock pluginLock;
    std::vector<Effect> chain;
    // Removed/replaced entries retain descriptions and saved settings only.
    // Native instances are retired immediately, then reloaded only for Undo.
    std::vector<Effect> inactiveEffects; // message thread only
    std::uint64_t nextEffectId = 0;
    std::uint64_t chainGeneration = 0;
    std::atomic<int> editingChainDepth { 0 }; // guards reentrant change broadcasts
    std::uint64_t registryRevision = 0; // message thread only
    std::uint64_t stateRevision = 0; // committed persistent edits, message thread only
    juce::ListenerList<EditorLifecycleListener> editorListeners;
    EditorLifecycleListener* activeEditorView = nullptr; // message thread only

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;
    std::atomic<int> currentFormat { ChannelFormats::stereo };
    std::atomic<bool> prepared { false };
    std::atomic<bool> masterBypassed { false };
    std::atomic<int> chainLatency { 0 };
    std::atomic<bool> latencyDirty { true };
    std::unique_ptr<LatencyDelay> bypassDelay; // accessed under pluginLock
    std::atomic<std::uint64_t> playbackGeneration { 0 }, pendingReleaseGeneration { 0 };
    std::uint64_t handledReleaseGeneration = 0; // UI thread only
    bool releaseRetryPending = false, shutdownRetryPending = false; // UI thread only
    bool pendingEditorRelease = false; // UI thread only
    mutable juce::CriticalSection pendingStateLock;
    juce::ValueTree pendingRestoreState;
    juce::ValueTree restoringState;
    int restoringIndex = 0;
    std::shared_ptr<PendingPaste> pasteOperation; // message thread only
    int pendingPluginLoads = 0; // message thread only
    bool replayingHistory = false;
    std::atomic<bool> shuttingDown { false };
    // Only save workers use atomic shared ownership; the audio callback never
    // allocates, locks or destroys a snapshot. Published trees are immutable.
    // Select the atomic shared-pointer API supported by the standard library.
    AtomicSharedPtr<const ChainStateSnapshot> stateSnapshot;
    std::atomic<bool> persistentStateDirty { false };
    std::atomic<bool> confirmedOpaqueChange { false };
    bool capturingState = false; // message thread only, guards nested native callbacks
    bool shutdownFinished = false; // message thread only
    UndoHistory<juce::ValueTree> history;
    std::map<std::uint64_t, ConsoleReplay> consoleHistory;
    std::uint64_t nextConsoleAction = 0;
    bool consoleGestureActive = false; // Message thread only
    void trimConsoleHistory();
    std::atomic<bool> ignoreHostedChanges { false }, gestureEnded { false }, pendingOpaqueChange { false };
    std::atomic<int> activeGestures { 0 }, changedParameter { -1 };
    std::atomic<std::uint64_t> settingsRevision { 0 }, changedEffect { 0 };
    std::uint64_t observedSettingsRevision = 0;
    double lastSettingsChange = 0.0;
    bool pendingSettings = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginHost)
    std::vector<std::shared_ptr<juce::AudioPlayHead>> previewPlayHeads;
    // UI-owned retirement storage. No foreign destructor runs in the DAW's
    // close stack, and each queue turn enters at most one native lifecycle call.
    std::vector<Effect> closingActive, closingInactive, closingStaged;
    enum class ClosePhase { editor, releaseCopies, releasePrimary, destroyCopies, destroyPrimary };
    ClosePhase closePhase = ClosePhase::editor;
    std::size_t closingLane = 0;
    bool shutdownStarted = false, editorReleaseQueued = false;
    std::atomic<int> chainLayout { -1 };
    PreSpaceFX preSpace;
    std::atomic<float> mirrorDeesserReduction { -1 };
    JUCE_DECLARE_WEAK_REFERENCEABLE (PluginHost)
};
