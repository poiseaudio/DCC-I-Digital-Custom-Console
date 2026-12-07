#include "PluginHost.h"
#include "PluginScanner.h"
#include "PluginRegistry.h"
#include "ChannelRegistry.h"
#include "PluginCacheLock.h"
#include "WaveShellLoadRecovery.h"
#include "ShutdownTrace.h"
#include <exception>
#include <stdexcept>
#include <utility>
#include <algorithm>
#include <limits>
#include <cmath>
#include <set>
#include <deque>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <dlfcn.h>
 #if JUCE_LINUX || JUCE_BSD
  #include <link.h>
 #endif
#endif

namespace
{
juce::String parameterKey (juce::AudioProcessorParameter&, int);
juce::AudioProcessorParameter* findParameter (juce::AudioPluginInstance&, const juce::String&);

bool isMessageThread()
{
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating())
        return manager->isThisTheMessageThread();
    return false;
}

// A single fair queue for this loaded DCC-I binary. Hundreds of per-instance
// callbacks must not turn one UI dispatch into a whole session's native unload.
// Post one lifecycle step at a time and let other UI work run between steps.
// Never re-enter native disposal if an effect pumps a nested message loop.
class DeferredNativeCleanup final : public std::enable_shared_from_this<DeferredNativeCleanup>
{
public:
    using Job = std::function<bool()>;
    static void enqueue (Job job)
    {
        jassert (isMessageThread());
        static std::weak_ptr<DeferredNativeCleanup> current;
        auto queue = current.lock();
        if (! queue)
        {
            queue = std::make_shared<DeferredNativeCleanup>();
            current = queue;
        }
        queue->jobs.push_back (std::move (job));
        queue->schedule();
    }
private:
    // Declared first, released last: code, native jobs and the queue itself
    // finish before this extra GUI owner can drop the last dispatcher reference.
    juce::ScopedJuceInitialiser_GUI dispatcher;
    std::deque<Job> jobs;
    bool scheduled = false, draining = false;
    void schedule()
    {
        if (scheduled || draining || jobs.empty()) return;
        scheduled = true;
        auto self = shared_from_this();
        // An idle/blocked job must not spin the message queue. The timer only
        // posts work; its callback is gone before the last GUI owner can drop.
        juce::Timer::callAfterDelay (1, [self]
        {
            if (! juce::MessageManager::callAsync ([self] { self->drain(); }))
                new std::shared_ptr<DeferredNativeCleanup> (self);
        });
    }
    void drain()
    {
        scheduled = false;
        if (draining || jobs.empty()) return;
        draining = true;
        auto job = std::move (jobs.front()); jobs.pop_front();
        if (! job()) jobs.push_back (std::move (job));
        draining = false;
        schedule();
    }
};

// Periodic disk polls and unchanged XML are shared by all process instances.
// Constructors may run on different DAW workers; this lock is never used by
// an audio callback or held across any native plugin call.
struct RegistryCache
{
    juce::CriticalSection lock;
    juce::String directory, stamp;
    double checkedAt = -1000;
    int hosts = 0;
    std::shared_ptr<const juce::XmlElement> xml;
    void release()
    {
        const juce::ScopedLock guard (lock);
        if (--hosts == 0)
        {
            // Drop JUCE objects before the last host/GUI dispatcher is gone.
            // Keep no registry DOM allocated after all instances close.
            xml.reset(); directory.clear(); stamp.clear(); checkedAt = -1000;
        }
    }
    void check (bool force)
    {
        const auto path = DCCIFiles::supportDirectory().getFullPathName();
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (! force && path == directory && now - checkedAt < 1000) return;
        checkedAt = now;
        const auto latest = DCCIFiles::registryStamp();
        if (path == directory && latest == stamp) return;
        directory = path; stamp = latest;
        auto parsed = juce::parseXML (DCCIFiles::pluginRegistry());
        if (! parsed) parsed = juce::parseXML (DCCIFiles::legacySupportDirectory().getChildFile ("known-plugins.xml"));
        xml = std::shared_ptr<const juce::XmlElement> (std::move (parsed));
    }
};
RegistryCache& registryCache() { static RegistryCache cache; return cache; }

bool retainModuleForDeferredCleanup()
{
    // A DAW may unload our binary as soon as its processor destructor returns.
    // Deferred code must remain mapped. Hold one loader reference per binary,
    // until process exit, when native loading or cleanup is queued.
    static const bool retained = []
    {
        static int moduleAnchor;
       #if JUCE_WINDOWS
        HMODULE module = nullptr;
        return GetModuleHandleExA (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                  reinterpret_cast<LPCSTR> (&moduleAnchor), &module) != 0;
       #else
        Dl_info info {};
        if (dladdr (&moduleAnchor, &info) == 0 || info.dli_fname == nullptr)
            return false;
       #if JUCE_LINUX || JUCE_BSD
        struct Image { const void* anchor; bool executable = false; } image { &moduleAnchor };
        dl_iterate_phdr ([] (dl_phdr_info* loaded, size_t, void* context)
        {
            auto& target = *static_cast<Image*> (context);
            if (loaded->dlpi_name != nullptr && loaded->dlpi_name[0] != '\0') return 0;
            const auto address = reinterpret_cast<std::uintptr_t> (target.anchor);
            for (int i = 0; i < loaded->dlpi_phnum; ++i)
            {
                const auto& segment = loaded->dlpi_phdr[i];
                const auto start = loaded->dlpi_addr + segment.p_vaddr;
                if (segment.p_type == PT_LOAD && address >= start && address - start < segment.p_memsz)
                { target.executable = true; return 1; }
            }
            return 0;
        }, &image);
        if (image.executable) return true;
       #else
        const juce::File module (juce::String::fromUTF8 (info.dli_fname));
        if (module.getLinkedTarget() == juce::File::getSpecialLocation (juce::File::hostApplicationPath).getLinkedTarget())
            return true;
       #endif
        // Intentionally keep this native loader reference until process exit.
        // No hosted processor, DSP buffer or editor is retained by it.
        return dlopen (info.dli_fname, RTLD_LOCAL | RTLD_NOW) != nullptr;
       #endif
    }();
    return retained;
}
}

std::shared_ptr<PluginHost> PluginHost::createShared()
{
    // The outer JUCE wrapper can release its last GUI initializer as soon as
    // the DAW processor disappears. Keep dispatch infrastructure alive until
    // deferred native deletion and every PluginHost base destructor finish.
    auto dispatcher = std::make_shared<juce::ScopedJuceInitialiser_GUI>();
    auto* instance = new PluginHost();
    instance->dispatcherLifetime = dispatcher;
    return { instance, [dispatcher = std::move (dispatcher)] (PluginHost* host) mutable
    {
        auto lifetime = std::move (dispatcher);
        host->shuttingDown.store (true);
        host->ignoreHostedChanges.store (true);
        host->stopTimer();
        host->cancelPendingUpdate();
        if (isMessageThread() && host->shutdownFinished)
        {
            delete host;
            return;
        }
        if (retainModuleForDeferredCleanup()
            && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            if (juce::MessageManager::callAsync ([host, lifetime] { destroyWhenIdle (host, lifetime); }))
                return;
        // The DAW has already stopped dispatching, or cannot retain our code.
        // Never wait on that stopped thread or execute unloaded callback code.
        // The process reclaims this last-close allocation when it exits.
        // Keep its GUI owner too; a failed post must not shut down the remaining
        // dispatcher on this unload worker while native objects still exist.
        new std::shared_ptr<juce::ScopedJuceInitialiser_GUI> (std::move (lifetime));
    } };
}

PluginHost::PluginHost()
{
    auto& cache = registryCache();
    { const juce::ScopedLock guard (cache.lock); ++cache.hosts; }
    try
    {
        registerFormats();
        reloadKnownPlugins();
        resetHistory();
        startTimerHz (10);

        // Only the separate helper executes third-party discovery, in either UI.
        scanner = std::make_unique<PluginScanner> (formatManager);
        juce::WeakReference<PluginHost> weakThis (this);
        scanner->onFinished = [weakThis]
        {
            if (auto* owner = weakThis.get()) owner->reloadKnownPlugins();
        };
    }
    catch (...) { cache.release(); throw; }
}

PluginHost::~PluginHost()
{
    shuttingDown.store (true);
    const auto finished = finishShutdown();
    jassert (finished); // createShared deletes only after the audio/native calls drain.
    juce::ignoreUnused (finished);
    registryCache().release();
}

void PluginHost::destroyWhenIdle (PluginHost* host, std::shared_ptr<juce::ScopedJuceInitialiser_GUI> lifetime)
{
    DeferredNativeCleanup::enqueue ([host, lifetime = std::move (lifetime)]
    {
        if (! host->finishShutdown()) return false;
        delete host; return true;
    });
}

void PluginHost::finishShutdownWhenIdle()
{
    auto keepAlive = weak_from_this().lock();
    if (shutdownFinished || shutdownRetryPending || keepAlive == nullptr)
        return;
    shutdownRetryPending = true;
    DeferredNativeCleanup::enqueue ([keepAlive]
    {
        if (! keepAlive->finishShutdown()) return false;
        keepAlive->shutdownRetryPending = false;
        return true;
    });
}

void PluginHost::shutdown()
{
    if (shuttingDown.exchange (true))
        return;
    DCCITrace::write (this, "shutdown requested");
    ignoreHostedChanges.store (true);
    prepared.store (false);
    pendingReleaseGeneration.store (0);
    ++playbackGeneration;
    stopTimer();
    cancelPendingUpdate();
    // Native deletion must also leave a UI-thread DAW close callback first.
    // Such a callback may hold DAW locks required by native cleanup workers.
    auto owner = weak_from_this().lock();
    if (owner != nullptr)
    {
        if (retainModuleForDeferredCleanup()
            && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            juce::MessageManager::callAsync ([owner]
            { owner->finishShutdownWhenIdle(); });
        return;
    }
    if (isMessageThread())
    {
        if (! replayingHistory && ! isEditingChain())
            finishShutdown();
        else
        {
            retainModuleForDeferredCleanup();
            triggerAsyncUpdate();
        }
        return;
    }
}

bool PluginHost::finishShutdown()
{
    if (shutdownFinished)
        return true;
    if (replayingHistory || isEditingChain() || capturingState)
        return false;
    if (shutdownStarted)
    {
        ChainEditScope edit (*this);
        shutdownFinished = disposeNextClosingEffect();
        return shutdownFinished;
    }
    if (scanner != nullptr && scanner->isRunning())
    {
        scanner->requestStop();
        return false; // Keep dispatching; do not join a worker in the DAW close stack.
    }

    {
        const juce::SpinLock::ScopedTryLockType lock (pluginLock);
        // An audio plugin may itself be waiting for a UI callback. Keep UI
        // dispatch running until that block drains; do not spin on its lock.
        if (! lock.isLocked())
            return false;
        prepared = false;
        pendingReleaseGeneration = 0;
    }
    ChainEditScope edit (*this);
    DCCITrace::Scope shutdownTrace (this, "shutdown cleanup");
    shutdownStarted = true;
    ignoreHostedChanges.store (true);
    stopTimer();
    masterReference.clear();
    cancelPendingUpdate();
    ++chainGeneration;

    // Clear every native editor while its processor still exists. No chain or
    // registry lock is held across native callbacks, deactivation or deletion.
    const auto detachPlayHeads = [] (std::vector<Effect>& effects)
    {
        for (auto& effect : effects)
        {
            if (effect.plugin) effect.plugin->setPlayHead (nullptr);
            for (auto& lane : effect.lanes) if (lane->plugin) lane->plugin->setPlayHead (nullptr);
        }
    };
    detachPlayHeads (chain); detachPlayHeads (inactiveEffects);
    // Retire views while IDs still resolve into the live vectors. Swapping
    // first would make a viewed channel dispose its editors synchronously.
    editorListeners.call (&EditorLifecycleListener::hostedPluginWillChange, std::uint64_t { 0 });
    closingActive.swap (chain);
    closingInactive.swap (inactiveEffects);
    activeEditorView = nullptr;
    pendingEditorRelease = false;

    // Do not flush controls, capture history, notify the DAW or invoke pending
    // user callbacks while that DAW is destroying processors and windows.
    if (pasteOperation != nullptr)
    {
        pasteOperation->callback = {};
        closingStaged.swap (pasteOperation->staged);
        detachPlayHeads (closingStaged);
        pasteOperation.reset();
    }
    pendingPluginLoads = 0;
    restoringState = {};
    {
        const juce::ScopedLock lock (pendingStateLock);
        pendingRestoreState = {};
    }
    pendingSettings = false;
    history.reset (juce::ValueTree ("DCCI_HOST"), 0);
    consoleHistory.clear();
    consoleGestureActive = false;

    if (scanner != nullptr)
    {
        scanner->stop();
        scanner->onFinished = {};
    }

    if (dispatcherLifetime == nullptr)
    {
        // Stack-owned test/tool hosts have no asynchronous lifetime owner.
        while (! disposeNextClosingEffect()) {}
        shutdownFinished = true;
    }
    else
        shutdownFinished = closingStaged.empty() && closingActive.empty() && closingInactive.empty();
    return shutdownFinished;
}

bool PluginHost::disposeNextClosingEffect()
{
    auto* effects = ! closingStaged.empty() ? &closingStaged
                  : ! closingActive.empty() ? &closingActive : &closingInactive;
    if (effects->empty()) return true;
    auto& effect = effects->back();
    for (;;)
    {
        switch (closePhase)
        {
            case ClosePhase::editor:
                closePhase = ClosePhase::releaseCopies;
                closingLane = 0;
                if (effect.retiredEditor)
                {
                    disposeEditor (std::move (effect.retiredEditor), effect.diagnosticName);
                    return false;
                }
                break;
            case ClosePhase::releaseCopies:
                effect.listener.reset();
                while (closingLane < effect.lanes.size())
                {
                    auto& lane = effect.lanes[closingLane++];
                    lane->latencyListener.reset();
                    if (lane->plugin && lane->prepared)
                    {
                        lane->prepared = false;
                        DCCITrace::Scope trace (lane->plugin.get(), "deactivate copy", effect.diagnosticName);
                        try { lane->plugin->releaseResources(); } catch (...) {}
                        return false;
                    }
                }
                closePhase = ClosePhase::releasePrimary;
                break;
            case ClosePhase::releasePrimary:
                closePhase = ClosePhase::destroyCopies;
                if (effect.plugin && effect.isPrepared)
                {
                    effect.isPrepared = false;
                    DCCITrace::Scope trace (effect.plugin.get(), "deactivate", effect.diagnosticName);
                    try { effect.plugin->releaseResources(); } catch (...) {}
                    return false;
                }
                break;
            case ClosePhase::destroyCopies:
                while (! effect.lanes.empty())
                {
                    auto lane = std::move (effect.lanes.back()); effect.lanes.pop_back();
                    if (lane->plugin)
                    {
                        DCCITrace::Scope trace (lane->plugin.get(), "destroy copy", effect.diagnosticName);
                        lane.reset(); return false;
                    }
                }
                closePhase = ClosePhase::destroyPrimary;
                break;
            case ClosePhase::destroyPrimary:
                if (effect.plugin)
                {
                    DCCITrace::Scope trace (effect.plugin.get(), "destroy processor", effect.diagnosticName);
                    effect.plugin.reset();
                }
                effects->pop_back();
                closePhase = ClosePhase::editor;
                return closingStaged.empty() && closingActive.empty() && closingInactive.empty();
        }
    }
}

void PluginHost::endChainEdit()
{
    if (editingChainDepth.fetch_sub (1) == 1 && ! shuttingDown.load())
    {
        latencyDirty.store (true, std::memory_order_release);
        if (isMessageThread())
        {
            refreshLatency();
            startTimerHz (chain.empty() ? 10 : 30);
        }
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) triggerAsyncUpdate();
    }
}

void PluginHost::markLatencyDirty() noexcept
{
    latencyDirty.store (true, std::memory_order_release);
    // Hosted processors may announce latency from their audio callback. OS
    // queue posting is deferred to the existing timer in that case.
    if (isMessageThread()) triggerAsyncUpdate();
}

void PluginHost::setPlaybackUnavailable (Effect& effect, bool unavailable) noexcept
{
    auto& flag = *effect.playbackUnavailable;
    // Most blocks keep their previous status. Avoid a redundant atomic write
    // there; only a real dry/wet transition needs a new DAW PDC calculation.
    if (flag.load (std::memory_order_relaxed) != unavailable
        && flag.exchange (unavailable, std::memory_order_relaxed) != unavailable)
        latencyDirty.store (true, std::memory_order_release);
}

void PluginHost::refreshLatency()
{
    if (! latencyDirty.exchange (false, std::memory_order_acq_rel)) return;
    std::int64_t total = 0;
    std::vector<std::pair<ProcessingLane*, std::unique_ptr<LatencyDelay>>> alignment;
    if (! masterBypassed.load())
        for (const auto& effect : chain)
            if (! effect.bypassed && ! effect.playbackUnavailable->load())
            {
                int longest = juce::jmax (0, effect.latency->load (std::memory_order_acquire));
                for (const auto& lane : effect.lanes)
                    if (lane->plugin) longest = juce::jmax (longest, lane->latency->load (std::memory_order_acquire));
                total += longest;
                // Normally every linked copy has identical latency. If one
                // differs, align its output rather than skewing the speakers.
                for (const auto& lane : effect.lanes)
                {
                    const int own = lane->plugin ? lane->latency->load (std::memory_order_acquire)
                                                 : effect.latency->load (std::memory_order_acquire);
                    const int extra = juce::jmax (0, longest - own);
                    if ((lane->alignment ? lane->alignment->samples() : 0) != extra)
                        alignment.emplace_back (lane.get(), extra > 0 ? std::make_unique<LatencyDelay> (lane->buffer.getNumChannels(), extra) : nullptr);
                }
            }
    const auto samples = static_cast<int> (juce::jmin (total, std::int64_t { std::numeric_limits<int>::max() }));
    const int channels = ChannelFormats::layout (currentFormat.load()).size();
    const bool replaceDry = (bypassDelay ? bypassDelay->samples() : 0) != samples
                        || (bypassDelay && bypassDelay->channels() != channels);
    auto dry = replaceDry && samples > 0 ? std::make_unique<LatencyDelay> (channels, samples) : nullptr;
    if (replaceDry || ! alignment.empty())
    {
        // Stage buffers off the audio thread, then try a short hand-off. A
        // slow native process call must not block the UI or closing a session.
        const juce::SpinLock::ScopedTryLockType guard (pluginLock);
        if (! guard.isLocked()) { latencyDirty.store (true); return; }
        if (replaceDry) bypassDelay.swap (dry);
        for (auto& entry : alignment) entry.first->alignment.swap (entry.second);
    }
    if (chainLatency.exchange (samples, std::memory_order_acq_rel) != samples) sendChangeMessage();
}

void PluginHost::registerFormats()
{
   #if JUCE_PLUGINHOST_VST3
    formatManager.addFormat (std::make_unique<juce::VST3PluginFormat>());
   #endif

   #if JUCE_MAC && JUCE_PLUGINHOST_AU
    formatManager.addFormat (std::make_unique<juce::AudioUnitPluginFormat>());
   #endif
}

void PluginHost::createPluginInstanceAsync (const juce::PluginDescription& description,
                                          double rate, int blockSize,
                                          juce::AudioPluginFormat::PluginCreationCallback callback)
{
    WaveShellLoadRecovery::Result resolved { description, {} };
    if (WaveShellLoadRecovery::applies (description))
        for (auto* format : formatManager.getFormats())
            if (format->getName() == "VST3")
            {
                const auto accepts = [format] (const juce::String& file) { return format->fileMightContainThisPluginType (file); };
                resolved = WaveShellLoadRecovery::resolve (description, knownPlugins.getTypes(), accepts);
                if (resolved.error.isNotEmpty())
                {
                    // A different DCC-I window may have completed a scan since
                    // this channel last refreshed its browser.
                    reloadKnownPlugins();
                    resolved = WaveShellLoadRecovery::resolve (description, knownPlugins.getTypes(), accepts);
                }
                break;
            }
    // JUCE permits format creation callbacks on any thread (including AUv3).
    // Their code and GUI infrastructure must outlive a closed channel, without
    // retaining that channel or forcing a native destructor onto its worker.
    retainModuleForDeferredCleanup();
    formatManager.createPluginInstanceAsync (
        resolved.description, rate, blockSize,
        [lifetime = dispatcherLifetime, callback = std::move (callback), recoveryError = resolved.error]
        (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error) mutable
        {
            const auto message = instance == nullptr && recoveryError.isNotEmpty() ? recoveryError : error;
            // A native loader may retain its callback after invoking it. Move
            // owners out so their final release cannot occur on that worker.
            auto dispatcher = std::move (lifetime);
            auto deliver = std::move (callback);
            if (isMessageThread())
            {
                deliver (std::move (instance), message);
                return;
            }

            struct Completion
            {
                // Destruction order keeps GUI support alive through native deletion.
                std::shared_ptr<juce::ScopedJuceInitialiser_GUI> lifetime;
                std::unique_ptr<juce::AudioPluginInstance> instance;
                juce::String error;
                juce::AudioPluginFormat::PluginCreationCallback callback;
            };
            auto result = std::make_shared<Completion> (
                Completion { std::move (dispatcher), std::move (instance), message, std::move (deliver) });
            if (juce::MessageManager::getInstanceWithoutCreating() != nullptr
                && juce::MessageManager::callAsync ([result]
                {
                    result->callback (std::move (result->instance), result->error);
                }))
                return;
            // A stopped DAW dispatcher must not make this loader thread wait.
            new std::shared_ptr<Completion> (std::move (result));
        });
}

void PluginHost::prepareToPlay (double sampleRate, int maximumBlockSize, const juce::AudioChannelSet& layout, bool useDouble)
{
    if (shuttingDown.load() || ChannelFormats::identify (layout) < 0)
        return;
    auto keepAlive = weak_from_this().lock();
    if (! isMessageThread())
    {
        // Host preparation may run on a worker joined by its UI. Do not make
        // that worker wait while native copy creation dispatches to the UI.
        prepared.store (false);
        retainModuleForDeferredCleanup();
        const auto generation = ++playbackGeneration;
        juce::WeakReference<PluginHost> weak (this);
        juce::MessageManager::callAsync ([weak, generation, sampleRate, maximumBlockSize, layout, useDouble]
        {
            if (auto* host = weak.get(); host != nullptr && ! host->shuttingDown.load()
                && host->playbackGeneration.load() == generation)
                host->prepareToPlay (sampleRate, maximumBlockSize, layout, useDouble);
        });
        return;
    }
    ChainEditScope edit (*this);
    std::uint64_t generation;
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        currentSampleRate = sampleRate;
        currentDoublePrecision = useDouble;
        currentBlockSize = maximumBlockSize;
        currentFormat.store (ChannelFormats::identify (layout));
        prepared = false;
        pendingReleaseGeneration = 0;
        generation = ++playbackGeneration;
        preSpace.prepare (sampleRate);
    }

    for (auto& effect : chain)
    {
        if (effect.isPrepared)
        {
            effect.isPrepared = false;
            try { releaseEffectPlayback (effect); }
            catch (...) { juce::Logger::writeToLog ("DCCI: an effect rejected resource release."); }
        }
        if (shuttingDown.load())
            break;
        setPlaybackUnavailable (effect, true);
        try { configurePluginForPlayback (effect, sampleRate, maximumBlockSize, layout); }
        catch (const std::exception& error)
        {
            juce::Logger::writeToLog ("DCCI could not prepare " + effect.plugin->getName()
                                      + ": " + juce::String (error.what()));
        }
        catch (...) { juce::Logger::writeToLog ("DCCI could not prepare an effect."); }
    }
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        prepared = ! shuttingDown.load() && generation == playbackGeneration.load();
    }
    sendChangeMessage();
}

void PluginHost::setMirrorChannelFormat (int format)
{
    if (ChannelFormats::valid (format) && currentFormat.load() != format && ! isBusy())
        prepareToPlay (currentSampleRate, currentBlockSize, ChannelFormats::layout (format), currentDoublePrecision);
}

juce::String PluginHost::getPluginPlaybackWarning (int index) const
{
    // Chain queries run on the message thread. Reading the atomic warning
    // must never contend with the audio callback's nonblocking chain lock.
    if (juce::isPositiveAndBelow (index, chain.size()) && chain[static_cast<std::size_t> (index)].playbackUnavailable->load())
        return juce::String (ChannelFormats::name (currentFormat.load())) + " processing unavailable for this effect. Audio passes through.";
    return {};
}

juce::String PluginHost::getPluginProcessingDescription (int index) const
{
    if (! juce::isPositiveAndBelow (index, chain.size())) return {};
    const auto& effect = chain[static_cast<std::size_t> (index)];
    if (effect.lanes.empty()) return {};
    return "All channels processed: " + juce::String (effect.lanes.size())
        + (effect.laneLayout.size() == 1 ? " linked mono instances" : " linked stereo instances")
        + ". One editor controls every instance.";
}

void PluginHost::releaseResources()
{
    if (shuttingDown.load())
        return;
    DCCITrace::write (this, "resource release requested");
    auto keepAlive = weak_from_this().lock();
    if (keepAlive != nullptr)
    {
        // Stop new blocks without waiting for a currently running native block.
        prepared.store (false);
        pendingReleaseGeneration.store (++playbackGeneration);
        if (retainModuleForDeferredCleanup()
            && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            triggerAsyncUpdate();
        return;
    }
    releaseResourcesNow();
}

bool PluginHost::releaseResourcesNow (std::uint64_t generation)
{
    auto keepAlive = weak_from_this().lock();
    {
        const juce::SpinLock::ScopedTryLockType lock (pluginLock);
        if (! lock.isLocked())
            return false;
        if (generation != 0 && generation != playbackGeneration.load())
            return true;
        prepared = false; // Drain the current block, then keep new blocks dry.
        if (generation == 0) ++playbackGeneration;
    }
    ChainEditScope edit (*this);
    if (generation != 0 && dispatcherLifetime != nullptr)
    {
        // Playback may stop on every loaded track before the DAW announces
        // destruction. Cooperate here too, rather than release a whole strip
        // before shutdown() gets a chance to cancel the pending operation.
        const auto releaseOne = [] (std::vector<Effect>& effects)
        {
            for (auto& effect : effects)
            {
                if (effect.plugin) effect.plugin->setPlayHead (nullptr);
                for (auto& lane : effect.lanes)
                    if (lane->plugin && lane->prepared)
                    {
                        lane->prepared = false;
                        lane->plugin->setPlayHead (nullptr);
                        DCCITrace::Scope trace (lane->plugin.get(), "deactivate copy", effect.diagnosticName);
                        try { lane->plugin->releaseResources(); } catch (...) {}
                        return true;
                    }
                if (effect.plugin && effect.isPrepared)
                {
                    effect.isPrepared = false;
                    DCCITrace::Scope trace (effect.plugin.get(), "deactivate", effect.diagnosticName);
                    try { effect.plugin->releaseResources(); } catch (...) {}
                    return true;
                }
            }
            return false;
        };
        return ! (releaseOne (chain) || releaseOne (inactiveEffects));
    }
    const auto release = [] (Effect& effect)
    {
        if (effect.plugin != nullptr)
            effect.plugin->setPlayHead (nullptr);
        if (effect.plugin != nullptr && effect.isPrepared)
        {
            effect.isPrepared = false;
            DCCITrace::Scope releaseTrace (effect.plugin.get(), "deactivate", effect.diagnosticName);
            try { releaseEffectPlayback (effect); }
            catch (...) { juce::Logger::writeToLog ("DCCI: an effect rejected resource release."); }
        }
    };
    for (auto& effect : chain) release (effect);
    for (auto& effect : inactiveEffects) release (effect);
    return true;
}

namespace
{
struct LayoutError final : std::runtime_error { using std::runtime_error::runtime_error; };
int processingChannels (const juce::AudioPluginInstance& plugin, const juce::AudioChannelSet& layout)
{
    if (plugin.getChannelLayoutOfBus (true, 0) != layout
        || plugin.getChannelLayoutOfBus (false, 0) != layout)
        throw LayoutError (("This effect does not support " + juce::String (ChannelFormats::name (ChannelFormats::identify (layout)))
                                   + " main input and output buses.").toStdString());

    const auto channels = juce::jmax (plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels());
    if (channels > 64)
        throw std::runtime_error ("This effect requires more auxiliary channels than DCCI supports.");
    return channels;
}
}

int PluginHost::configureBuses (juce::AudioPluginInstance& plugin, const juce::AudioChannelSet& layout)
{
    auto buses = plugin.getBusesLayout();
    if (buses.inputBuses.isEmpty() || buses.outputBuses.isEmpty())
        throw std::runtime_error ("This effect does not have audio input and output buses.");

    buses.inputBuses.set (0, layout);
    buses.outputBuses.set (0, layout);
    auto withoutAuxiliary = buses;
    for (int i = 1; i < withoutAuxiliary.inputBuses.size(); ++i)
        withoutAuxiliary.inputBuses.set (i, juce::AudioChannelSet::disabled());
    for (int i = 1; i < withoutAuxiliary.outputBuses.size(); ++i)
        withoutAuxiliary.outputBuses.set (i, juce::AudioChannelSet::disabled());

    // Some AU effects cannot disable their sidechain. Preserve those buses and
    // supply silence, while retaining the exact named main speaker layout.
    if (! plugin.setBusesLayout (withoutAuxiliary) && ! plugin.setBusesLayout (buses))
        throw LayoutError (("This effect does not support " + juce::String (ChannelFormats::name (ChannelFormats::identify (layout)))
                                   + " main input and output buses.").toStdString());
    return processingChannels (plugin, layout);
}

PluginHost::ProcessingLane::~ProcessingLane()
{
    if (plugin != nullptr)
    {
        plugin->setPlayHead (nullptr);
        if (prepared)
            try { plugin->releaseResources(); } catch (...) {}
    }
}

void PluginHost::releaseEffectPlayback (Effect& effect)
{
    for (auto& lane : effect.lanes)
        if (lane->plugin != nullptr && lane->prepared)
        {
            lane->prepared = false;
            lane->plugin->setPlayHead (nullptr);
            try { lane->plugin->releaseResources(); } catch (...) {}
        }
    effect.isPrepared = false;
    try { effect.plugin->releaseResources(); } catch (...) {}
}

std::vector<std::unique_ptr<PluginHost::ProcessingLane>> PluginHost::makeProcessingLanes (
    Effect& effect, const juce::AudioChannelSet& layout, double rate, int blockSize,
    const juce::MemoryBlock& state)
{
    std::vector<std::array<int, 2>> routing;
    if (effect.laneLayout == juce::AudioChannelSet::mono())
    {
        for (int c = 0; c < layout.size(); ++c) routing.push_back ({ c, -1 });
    }
    else
    {
        using Set = juce::AudioChannelSet;
        constexpr std::array pairs {
            std::pair { Set::left, Set::right }, std::pair { Set::leftSurround, Set::rightSurround },
            std::pair { Set::leftSurroundSide, Set::rightSurroundSide },
            std::pair { Set::leftSurroundRear, Set::rightSurroundRear },
            std::pair { Set::wideLeft, Set::wideRight },
            std::pair { Set::topFrontLeft, Set::topFrontRight },
            std::pair { Set::topSideLeft, Set::topSideRight },
            std::pair { Set::topRearLeft, Set::topRearRight }
        };
        std::array<bool, ChannelFormats::maximumChannels> assigned {};
        for (auto [left, right] : pairs)
        {
            const int l = layout.getChannelIndexForType (left), r = layout.getChannelIndexForType (right);
            if (l >= 0 && r >= 0)
            {
                routing.push_back ({ l, r });
                assigned[static_cast<std::size_t> (l)] = assigned[static_cast<std::size_t> (r)] = true;
            }
        }
        // Centre, LFE and unpaired speakers never share a stereo processor.
        // Feed an isolated mono speaker to both inputs and retain its left
        // output. No summing, cross-speaker leakage or LFE special filtering.
        for (int c = 0; c < layout.size(); ++c)
            if (! assigned[static_cast<std::size_t> (c)]) routing.push_back ({ c, -1 });
    }
    const auto description = effect.plugin->getPluginDescription();
    std::vector<std::unique_ptr<ProcessingLane>> result;
    for (const auto& channels : routing)
    {
        auto lane = std::make_unique<ProcessingLane>();
        lane->channels = channels;
        auto* instance = effect.plugin.get();
        if (! result.empty())
        {
            // Never wait for the message dispatcher from a DAW/audio worker.
            // AUv3 formats requiring async-only creation are rejected by JUCE,
            // rather than deadlocking a synchronous message-thread load.
            if (! isMessageThread()) throw LayoutError ("Channel adaptation must be prepared on the UI thread.");
            juce::String error;
            lane->plugin = formatManager.createPluginInstance (description, rate, blockSize, error);
            if (lane->plugin == nullptr)
                throw LayoutError (("Could not create a linked channel copy: " + error).toStdString());
            instance = lane->plugin.get();
            if (state.getSize() != 0)
                instance->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
            const auto& sourceParameters = effect.plugin->getParameters();
            const auto& parameters = instance->getParameters();
            if (parameters.size() != sourceParameters.size())
                throw LayoutError ("A linked channel copy has incompatible controls.");
            for (int i = 0; i < parameters.size(); ++i)
            {
                if (parameterKey (*parameters[i], i) != parameterKey (*sourceParameters[i], i))
                    throw LayoutError ("A linked channel copy has incompatible control identities.");
                parameters[i]->setValue (sourceParameters[i]->getValue());
            }
            configureBuses (*instance, effect.laneLayout);
            instance->setRateAndBufferSizeDetails (rate, blockSize);
            lane->prepared = true; // Release even if native preparation throws.
            instance->setProcessingPrecision (currentDoublePrecision && instance->supportsDoublePrecisionProcessing() ? juce::AudioProcessor::doublePrecision : juce::AudioProcessor::singlePrecision);
            instance->prepareToPlay (rate, blockSize);
            lane->latencyListener = std::make_unique<LaneLatencyListener> (*this, *instance, lane->latency);
        }
        const int count = processingChannels (*instance, effect.laneLayout);
        lane->buffer.setSize (count, juce::jmax (1, blockSize));
        if (currentDoublePrecision) lane->doubleBuffer.setSize (count, juce::jmax (1, blockSize));
        lane->view.setDataToReferTo (lane->buffer.getArrayOfWritePointers(), count, lane->buffer.getNumSamples());
        lane->midi.ensureSize (65536);
        result.push_back (std::move (lane));
    }
    return result;
}

void PluginHost::configurePluginForPlayback (Effect& effect, double sampleRate, int blockSize, const juce::AudioChannelSet& layout)
{
    auto& plugin = *effect.plugin;
    setPlaybackUnavailable (effect, true);
    effect.lanes.clear();
    effect.playbackLayout = layout;
    effect.laneLayout = layout;
    try { configureBuses (plugin, layout); }
    catch (const LayoutError&)
    {
        // Use native surround whenever possible. Otherwise prefer stereo
        // pairs, then independent mono lanes. Generators/asymmetric effects
        // still fail safely instead of silently dropping track channels.
        effect.laneLayout = juce::AudioChannelSet::stereo();
        try { configureBuses (plugin, effect.laneLayout); }
        catch (const LayoutError&)
        {
            effect.laneLayout = juce::AudioChannelSet::mono();
            configureBuses (plugin, effect.laneLayout);
        }
    }
    plugin.setProcessingPrecision (currentDoublePrecision && plugin.supportsDoublePrecisionProcessing() ? juce::AudioProcessor::doublePrecision : juce::AudioProcessor::singlePrecision);
    plugin.setRateAndBufferSizeDetails (sampleRate, blockSize);
    try
    {
        effect.cpu->reset();
        plugin.prepareToPlay (sampleRate, blockSize);
        effect.latency->store (juce::jmax (0, plugin.getLatencySamples()), std::memory_order_release);
        effect.isPrepared = true;
        const auto channels = processingChannels (plugin, effect.laneLayout);
        if (currentDoublePrecision && ! plugin.isUsingDoublePrecision())
            effect.singleConversion.setSize (channels, juce::jmax (1, blockSize));
        if (effect.laneLayout != layout)
        {
            juce::MemoryBlock state;
            plugin.getStateInformation (state);
            effect.lanes = makeProcessingLanes (effect, layout, sampleRate, blockSize, state);
            effect.replicatedState = state;
        }
        else if (channels > layout.size())
        {
            effect.auxiliaryBuffer.setSize (channels, juce::jmax (1, blockSize));
            if (currentDoublePrecision) effect.doubleAuxiliary.setSize (channels, juce::jmax (1, blockSize));
            effect.processingView.setDataToReferTo (effect.auxiliaryBuffer.getArrayOfWritePointers(),
                                                   channels, effect.auxiliaryBuffer.getNumSamples());
        }
        effect.replicasSynchronized->store (true);
        setPlaybackUnavailable (effect, false);
        markLatencyDirty();
    }
    catch (...)
    {
        releaseEffectPlayback (effect);
        effect.lanes.clear();
        throw;
    }
}

void PluginHost::synchronizeReplicas (Effect& effect, bool nativeStateChanged)
{
    if (effect.lanes.empty() || ! effect.isPrepared) return;
    const auto revision = effect.savedState.parameters->revision.load (std::memory_order_acquire);
    if (! nativeStateChanged && revision == effect.replicatedParameterRevision) return;
    nativeStateChanged = nativeStateChanged || ! effect.replicasSynchronized->load();
    try
    {
        if (nativeStateChanged)
        {
            // Stage complete private preset state outside the audio lock. Keep
            // the existing processors running until the replacement is ready.
            juce::MemoryBlock state;
            state.fromBase64Encoding (effect.savedState.nativeState.getProperty ("pluginState").toString());
            if (state != effect.replicatedState)
            {
                auto replacement = makeProcessingLanes (effect, effect.playbackLayout,
                    effect.plugin->getSampleRate(), effect.plugin->getBlockSize(), state);
                {
                    const juce::SpinLock::ScopedLockType lock (pluginLock);
                    effect.lanes.swap (replacement);
                }
                effect.replicatedState = std::move (state);
                markLatencyDirty();
            }
        }
        const auto& source = effect.plugin->getParameters();
        for (auto& lane : effect.lanes)
            if (lane->plugin != nullptr)
            {
                const auto& controls = lane->plugin->getParameters();
                for (int i = 0; i < juce::jmin (source.size(), controls.size(), effect.savedState.parameters->capacity); ++i)
                {
                    const auto value = ParameterMirror::value (effect.savedState.parameters->values[static_cast<std::size_t> (i)].load (std::memory_order_relaxed));
                    if (controls[i]->getValue() != value) controls[i]->setValue (value);
                }
            }
        effect.replicatedParameterRevision = revision;
        effect.replicasSynchronized->store (true);
    }
    catch (...)
    {
        effect.replicatedParameterRevision = revision;
        effect.replicasSynchronized->store (false);
        setPlaybackUnavailable (effect, true);
        throw;
    }
}

template <typename SampleType>
void PluginHost::processImpl (juce::AudioBuffer<SampleType>& buffer,
                              juce::MidiBuffer& midi,
                              juce::AudioPlayHead* playHead, bool dryOnly)
{
    if (masterBypassed.load() && ! dryOnly) return;
    const juce::SpinLock::ScopedTryLockType lock (pluginLock);
    if (! lock.isLocked() || ! prepared || shuttingDown.load()) return;
    drainAutomationValues();
    if (dryOnly) { if (bypassDelay) bypassDelay->process (buffer); return; }
    if (bypassDelay) bypassDelay->capture (buffer);
    preSpace.process (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples());
    const auto& layout = ChannelFormats::layout (currentFormat.load());
    const auto mainChannels = layout.size();
    const bool measureCpu = ! mirrorCpuAvailable.load (std::memory_order_relaxed)
        && (cpuMeterReaders.load (std::memory_order_relaxed) > 0 || remoteCpuRequested.load (std::memory_order_relaxed));
    for (auto& effect : chain)
    {
        if (! effect.isPrepared || effect.bypassed) continue;
        auto& plugin = *effect.plugin;
        const bool timed = measureCpu && effect.cpu->shouldMeasure();
        double elapsed = 0, lastTime = 0; bool processed = false;
        const auto invoke = [&] (juce::AudioPluginInstance& instance, juce::AudioBuffer<SampleType>& audio,
                                juce::MidiBuffer& events, juce::AudioBuffer<float>& fallback,
                                juce::AudioBuffer<float>& fallbackView)
        {
            instance.setPlayHead (playHead);
            if constexpr (std::is_same_v<SampleType, double>)
            {
                if (! instance.isUsingDoublePrecision())
                {
                    if (fallback.getNumChannels() < audio.getNumChannels() || fallback.getNumSamples() < audio.getNumSamples()) return false;
                    fallbackView.setDataToReferTo (fallback.getArrayOfWritePointers(), audio.getNumChannels(), audio.getNumSamples());
                    for (int c = 0; c < audio.getNumChannels(); ++c)
                        for (int i = 0; i < audio.getNumSamples(); ++i) fallbackView.setSample (c, i, static_cast<float> (audio.getSample (c, i)));
                    const double start = timed ? juce::Time::getMillisecondCounterHiRes() : 0;
                    instance.processBlock (fallbackView, events);
                    if (timed) { lastTime = juce::Time::getMillisecondCounterHiRes(); elapsed += lastTime - start; }
                    for (int c = 0; c < audio.getNumChannels(); ++c)
                        for (int i = 0; i < audio.getNumSamples(); ++i) audio.setSample (c, i, static_cast<SampleType> (fallbackView.getSample (c, i)));
                    processed = true; return true;
                }
            }
            const double start = timed ? juce::Time::getMillisecondCounterHiRes() : 0;
            instance.processBlock (audio, events);
            if (timed) { lastTime = juce::Time::getMillisecondCounterHiRes(); elapsed += lastTime - start; }
            processed = true; return true;
        };
        // One row represents all actual processors belonging to that insert,
        // including hidden mono/stereo copies needed for multichannel tracks.
        struct Publish
        {
            Effect& effect; bool timed; bool& processed; double& elapsed; double& last;
            int samples; double rate;
            ~Publish() { if (timed && processed) effect.cpu->record (elapsed, samples, rate, last); }
        } publish { effect, timed, processed, elapsed, lastTime, buffer.getNumSamples(), currentSampleRate };
        if (! effect.lanes.empty())
        {
            if (! effect.replicasSynchronized->load()) { setPlaybackUnavailable (effect, true); continue; }
            bool valid = buffer.getNumChannels() == mainChannels && midi.data.size() <= 65536;
            for (const auto& lane : effect.lanes)
            {
                auto& instance = lane->plugin ? *lane->plugin : plugin;
                valid = valid && instance.getChannelLayoutOfBus (true, 0) == effect.laneLayout
                    && instance.getChannelLayoutOfBus (false, 0) == effect.laneLayout
                    && juce::jmax (instance.getTotalNumInputChannels(), instance.getTotalNumOutputChannels()) == lane->buffer.getNumChannels()
                    && buffer.getNumSamples() <= lane->buffer.getNumSamples();
                if constexpr (std::is_same_v<SampleType, double>) valid = valid && lane->doubleBuffer.getNumSamples() >= buffer.getNumSamples();
            }
            if (! valid) { setPlaybackUnavailable (effect, true); continue; }
            for (auto& lane : effect.lanes)
            {
                auto& instance = lane->plugin ? *lane->plugin : plugin;
                auto& storage = [&]() -> juce::AudioBuffer<SampleType>& { if constexpr (std::is_same_v<SampleType, float>) return lane->buffer; else return lane->doubleBuffer; }();
                auto& view = [&]() -> juce::AudioBuffer<SampleType>& { if constexpr (std::is_same_v<SampleType, float>) return lane->view; else return lane->doubleView; }();
                view.setDataToReferTo (storage.getArrayOfWritePointers(), storage.getNumChannels(), buffer.getNumSamples());
                view.clear(); view.copyFrom (0, 0, buffer, lane->channels[0], 0, buffer.getNumSamples());
                if (effect.laneLayout.size() == 2)
                    view.copyFrom (1, 0, buffer, lane->channels[1] >= 0 ? lane->channels[1] : lane->channels[0], 0, buffer.getNumSamples());
                lane->midi.clear(); lane->midi.addEvents (midi, 0, buffer.getNumSamples(), 0);
                invoke (instance, view, lane->midi, lane->buffer, lane->view);
                if (lane->alignment) lane->alignment->process (view);
                buffer.copyFrom (lane->channels[0], 0, view, 0, 0, buffer.getNumSamples());
                if (lane->channels[1] >= 0) buffer.copyFrom (lane->channels[1], 0, view, 1, 0, buffer.getNumSamples());
            }
            midi.swapWith (effect.lanes.front()->midi); setPlaybackUnavailable (effect, false); continue;
        }
        const auto* inputBus = plugin.getBus (true, 0); const auto* outputBus = plugin.getBus (false, 0);
        if (buffer.getNumChannels() != mainChannels || ! inputBus || ! outputBus
            || inputBus->getCurrentLayout() != layout || outputBus->getCurrentLayout() != layout)
        { setPlaybackUnavailable (effect, true); continue; }
        const auto channels = juce::jmax (plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels());
        if (channels == mainChannels)
        {
            setPlaybackUnavailable (effect, ! invoke (plugin, buffer, midi, effect.singleConversion, effect.singleView)); continue;
        }
        auto& storage = [&]() -> juce::AudioBuffer<SampleType>& { if constexpr (std::is_same_v<SampleType, float>) return effect.auxiliaryBuffer; else return effect.doubleAuxiliary; }();
        auto& view = [&]() -> juce::AudioBuffer<SampleType>& { if constexpr (std::is_same_v<SampleType, float>) return effect.processingView; else return effect.doubleView; }();
        if (channels != storage.getNumChannels() || buffer.getNumSamples() > storage.getNumSamples())
        { setPlaybackUnavailable (effect, true); continue; }
        view.setDataToReferTo (storage.getArrayOfWritePointers(), channels, buffer.getNumSamples()); view.clear();
        for (int c = 0; c < mainChannels; ++c) view.copyFrom (c, 0, buffer, c, 0, buffer.getNumSamples());
        if (! invoke (plugin, view, midi, effect.singleConversion, effect.singleView)) { setPlaybackUnavailable (effect, true); continue; }
        setPlaybackUnavailable (effect, false);
        for (int c = 0; c < mainChannels; ++c) buffer.copyFrom (c, 0, view, c, 0, buffer.getNumSamples());
    }
}

void PluginHost::processBlock (juce::AudioBuffer<float>& buffer,
                               juce::MidiBuffer& midi,
                               juce::AudioPlayHead* playHead)
{
    processImpl (buffer, midi, playHead);
}

void PluginHost::processBlock (juce::AudioBuffer<double>& buffer,
                               juce::MidiBuffer& midi,
                               juce::AudioPlayHead* playHead)
{
    processImpl (buffer, midi, playHead);
}

void PluginHost::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    processImpl (buffer, midi, nullptr, true);
}

void PluginHost::processBlockBypassed (juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi)
{
    processImpl (buffer, midi, nullptr, true);
}

void PluginHost::addPluginAsync (const juce::PluginDescription& description, LoadCallback callback)
{ addPluginAsyncImpl (description, std::move (callback), {}, true); }

void PluginHost::addPluginAsyncImpl (const juce::PluginDescription& description, LoadCallback callback, juce::ValueTree initial, bool announce)
{
    if (shuttingDown.load())
    {
        if (callback) callback (false, "This channel is unloading.");
        return;
    }
    if (! restoringState.isValid() && isBusy())
    {
        if (callback)
            callback (false, "Wait for this channel's current operation to finish.");
        return;
    }
    cancelPaste ("Paste cancelled because the chain was edited.");
    double sampleRate;
    int blockSize;
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        sampleRate = currentSampleRate > 0.0 ? currentSampleRate : 44100.0;
        blockSize = currentBlockSize > 0 ? currentBlockSize : 512;
    }
    const auto generation = chainGeneration;
    juce::WeakReference<PluginHost> weakThis (this);
    ++pendingPluginLoads;
    sendChangeMessage();

    createPluginInstanceAsync (
        description,
        sampleRate,
        blockSize,
        [weakThis, generation, name = description.name, initial, announce, callback = std::move (callback)]
        (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
        {
            auto* owner = weakThis.get();
            if (owner == nullptr)
                return;
            auto keepAlive = owner->weak_from_this().lock();
            if (owner->shuttingDown.load())
                return;
            ChainEditScope edit (*owner);
            --owner->pendingPluginLoads;
            owner->sendChangeMessage();

            if (generation != owner->chainGeneration)
            {
                if (callback)
                    callback (false, "Plugin load was cancelled by a project change.");
                return;
            }
            if (instance == nullptr)
            {
                if (callback)
                    callback (false, error.isNotEmpty() ? error : "Could not create plugin instance.");
                return;
            }

            owner->flushPendingSettings();

            // Prepare the new instance while it is private to this callback. The
            // audio thread must never see it until the sample rate matches the
            // current chain configuration.
            Effect candidate { std::move (instance), false, 0, false, {} };
            candidate.diagnosticName = name;
            if (initial.isValid())
            {
                candidate.bypassed = static_cast<bool> (initial.getProperty ("bypassed", false));
                try
                {
                    juce::MemoryBlock data;
                    const auto encoded = initial.getProperty ("pluginState").toString();
                    if (encoded.isNotEmpty() && ! data.fromBase64Encoding (encoded)) throw std::runtime_error ("Invalid linked plugin settings.");
                    if (data.getSize() > 0) candidate.plugin->setStateInformation (data.getData(), static_cast<int> (data.getSize()));
                    restoreParameterSnapshot (*candidate.plugin, initial);
                }
                catch (...) { if (callback) callback (false, "The linked plugin rejected its initial settings."); return; }
            }
            for (;;)
            {
                double rate;
                int size;
                int format;
                bool shouldPrepare;
                {
                    const juce::SpinLock::ScopedLockType lock (owner->pluginLock);
                    rate = owner->currentSampleRate;
                    size = owner->currentBlockSize;
                    format = owner->currentFormat.load();
                    shouldPrepare = owner->prepared;
                }

                try
                {
                    if (shouldPrepare)
                        owner->configurePluginForPlayback (candidate, rate, size, ChannelFormats::layout (format));
                    else
                    { owner->configurePluginForPlayback (candidate, rate, size, ChannelFormats::layout (format)); releaseEffectPlayback (candidate); }
                }
                catch (const LayoutError& failure)
                {
                    // A saved project must retain its effects and native views
                    // even when the DAW reopened it on a different track layout.
                    if (! owner->restoringState.isValid())
                    { if (callback) callback (false, juce::String (failure.what())); return; }
                    owner->setPlaybackUnavailable (candidate, true);
                }
                catch (const std::exception& failure)
                {
                    if (callback) callback (false, juce::String (failure.what()));
                    return;
                }
                catch (...)
                {
                    if (callback) callback (false, "Could not prepare this effect for playback.");
                    return;
                }

                if (owner->shuttingDown.load() || generation != owner->chainGeneration)
                {
                    if (candidate.isPrepared)
                        releaseEffectPlayback (candidate);
                    if (callback && ! owner->shuttingDown.load())
                        callback (false, "Plugin load was cancelled by a project change.");
                    return;
                }

                owner->refreshEffectState (candidate);

                {
                    const juce::SpinLock::ScopedLockType lock (owner->pluginLock);
                    if (format == owner->currentFormat.load() && shouldPrepare == owner->prepared
                        && (! shouldPrepare || (rate == owner->currentSampleRate
                                                && size == owner->currentBlockSize)))
                    {
                        candidate.id = ++owner->nextEffectId;
                        owner->chain.push_back (std::move (candidate));
                        break;
                    }
                }

                if (candidate.isPrepared)
                {
                    releaseEffectPlayback (candidate);
                    candidate.isPrepared = false;
                }
            }

            owner->attachEffectListeners();
            owner->captureHistory ("Add effect");
            owner->sendChangeMessage();
            if (announce && ! owner->restoringState.isValid())
                ChannelRegistry::get().pluginAdded (owner, owner->chain.back().id);

            if (callback)
                callback (true, {});
        });
}

void PluginHost::removePlugin (int index)
{
    if (isBusy() || index < 0 || index >= getNumPlugins())
        return;
    if (! applyingGroupPlugin) drainGroupedParameters(); // deliver earlier knob edits at their original slots
    auto keepAlive = weak_from_this().lock();
    ChainEditScope lifetime (*this);

    flushPendingSettings();
    cancelPaste ("Paste cancelled because the chain was edited.");
    ++editingChainDepth;
    Effect removed;
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        removed = std::move (chain[static_cast<size_t> (index)]);
        chain.erase (chain.begin() + index);
    }

    editorListeners.call (&EditorLifecycleListener::hostedPluginWillChange, removed.id);

    removed.listener.reset();
    juce::ValueTree removal ("REMOVE");
    if (! applyingGroupPlugin)
    {
        removal.setProperty ("slot", index, nullptr);
        removal.setProperty ("instanceUid", removed.automationUid, nullptr);
        removal.setProperty ("pluginDescription", removed.savedState.nativeState.getProperty ("pluginDescription"), nullptr);
    }
    inactiveEffects.push_back (std::move (removed));

    endChainEdit(); resetGroupedParameters();
    captureHistory ("Remove effect");
    sendChangeMessage();
    if (! applyingGroupPlugin) ChannelRegistry::get().pluginRemoved (this, removal);
}

void PluginHost::removePluginById (std::uint64_t id)
{
    int index = -1;
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        for (int i = 0; i < static_cast<int> (chain.size()); ++i)
            if (chain[static_cast<size_t> (i)].id == id)
            {
                index = i;
                break;
            }
    }
    if (index >= 0)
        removePlugin (index);
}

void PluginHost::movePluginById (std::uint64_t id, int direction)
{
    if (isBusy() || (direction != -1 && direction != 1))
        return;

    flushPendingSettings();
    cancelPaste ("Paste cancelled because the chain was edited.");
    int source = -1, destination = -1;
    juce::String description;
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        for (int i = 0; i < static_cast<int> (chain.size()); ++i)
            if (chain[static_cast<size_t> (i)].id == id)
            {
                const int other = i + direction;
                if (juce::isPositiveAndBelow (other, static_cast<int> (chain.size())))
                {
                    source = i; destination = other;
                    description = chain[static_cast<size_t> (i)].savedState.nativeState.getProperty ("pluginDescription").toString();
                    std::swap (chain[static_cast<size_t> (i)], chain[static_cast<size_t> (other)]);
                }
                break;
            }
    }

    if (source >= 0)
    {
        resetGroupedParameters();
        captureHistory ("Move effect");
        sendChangeMessage();
        if (! applyingGroupPlugin)
        {
            juce::ValueTree movement ("MOVE");
            movement.setProperty ("slot", source, nullptr); movement.setProperty ("destination", destination, nullptr);
            movement.setProperty ("instanceUid", activeEffect (id)->automationUid, nullptr);
            movement.setProperty ("effectId", juce::String (static_cast<juce::int64> (id)), nullptr);
            movement.setProperty ("pluginDescription", description, nullptr);
            ChannelRegistry::get().pluginMoved (this, movement);
        }
    }
}

void PluginHost::movePluginToIndexById (std::uint64_t id, int destination)
{
    if (isBusy()) return;
    flushPendingSettings();
    int source = -1;
    juce::String description;
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        const auto found = std::find_if (chain.begin(), chain.end(), [id] (const auto& effect) { return effect.id == id; });
        if (found == chain.end() || ! juce::isPositiveAndBelow (destination, static_cast<int> (chain.size()))) return;
        source = static_cast<int> (std::distance (chain.begin(), found));
        if (source == destination) return;
        description = found->savedState.nativeState.getProperty ("pluginDescription").toString();
        if (source < destination) std::rotate (found, found + 1, chain.begin() + destination + 1);
        else std::rotate (chain.begin() + destination, found, found + 1);
    }
    if (source >= 0)
    {
        cancelPaste ("Paste cancelled because the chain was edited.");
        resetGroupedParameters();
        captureHistory ("Move effect"); sendChangeMessage();
        if (! applyingGroupPlugin)
        {
            juce::ValueTree movement ("MOVE");
            movement.setProperty ("slot", source, nullptr); movement.setProperty ("destination", destination, nullptr);
            movement.setProperty ("instanceUid", activeEffect (id)->automationUid, nullptr);
            movement.setProperty ("effectId", juce::String (static_cast<juce::int64> (id)), nullptr);
            movement.setProperty ("pluginDescription", description, nullptr);
            ChannelRegistry::get().pluginMoved (this, movement);
        }
    }
}

void PluginHost::clearPlugins()
{
    if (shuttingDown.load())
        return;
    if (! shuttingDown && ! restoringState.isValid() && isBusy())
        return;
    auto keepAlive = weak_from_this().lock();
    ChainEditScope lifetime (*this);
    flushPendingSettings();
    cancelPaste ("Paste cancelled because the chain changed.");
    ++chainGeneration;
    ++editingChainDepth;
    std::vector<Effect> removed;
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        removed.swap (chain);
    }
    editorListeners.call (&EditorLifecycleListener::hostedPluginWillChange, std::uint64_t { 0 });
    for (auto& effect : removed)
    {
        effect.listener.reset();
        if (shuttingDown || restoringState.isValid())
            disposeEffect (effect);
        else
            inactiveEffects.push_back (std::move (effect));
    }
    removed.clear();
    endChainEdit();
    captureHistory ("Clear effects");
    sendChangeMessage();
}

bool PluginHost::unloadUnviewedMirror()
{
    if (! isMessageThread() || isBusy() || hasEditorView()) return false;
    auto keepAlive = weak_from_this().lock();
    ChainEditScope edit (*this);
    std::vector<Effect> removed;
    {
        const juce::SpinLock::ScopedTryLockType lock (pluginLock);
        if (! lock.isLocked()) return false;
        removed.swap (chain);
    }
    ++chainGeneration;
    editorListeners.call (&EditorLifecycleListener::hostedPluginWillChange, std::uint64_t { 0 });
    for (auto& effect : removed) retireNativeEffect (std::move (effect));
    destroyInactiveEffects();
    resetHistory();
    markLatencyDirty(); refreshLatency(); sendChangeMessage();
    return true;
}

int PluginHost::getNumPlugins() const
{
    return static_cast<int> (chain.size());
}

juce::String PluginHost::getPluginName (int index) const
{
    return juce::isPositiveAndBelow (index, static_cast<int> (chain.size()))
               ? (chain[static_cast<size_t> (index)].alias.isNotEmpty() ? chain[static_cast<size_t> (index)].alias : chain[static_cast<size_t> (index)].plugin->getName()) : juce::String();
}

std::uint64_t PluginHost::getPluginId (int index) const
{
    return juce::isPositiveAndBelow (index, static_cast<int> (chain.size()))
               ? chain[static_cast<size_t> (index)].id : 0;
}

bool PluginHost::isPluginBypassedById (std::uint64_t id) const
{
    for (const auto& effect : chain)
        if (effect.id == id)
            return effect.bypassed;
    return false;
}

void PluginHost::setPluginBypassedById (std::uint64_t id, bool bypass)
{
    if (isBusy() || ! containsPlugin (id) || isPluginBypassedById (id) == bypass)
        return;
    auto keepAlive = weak_from_this().lock();
    ChainEditScope edit (*this);
    flushPendingSettings();
    cancelPaste ("Paste cancelled because the chain was edited.");
    bool changed = false;
    int slot = -1;
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        for (int i = 0; i < static_cast<int> (chain.size()); ++i)
        {
            auto& effect = chain[static_cast<std::size_t> (i)];
            if (effect.id == id)
            {
                changed = effect.bypassed != bypass;
                effect.bypassed = bypass;
                slot = i;
                break;
            }
        }
    }
    if (changed)
    {
        markLatencyDirty();
        refreshLatency();
        captureHistory (bypass ? "Bypass effect" : "Enable effect");
        sendChangeMessage();
        if (! applyingGroupPlugin) ChannelRegistry::get().pluginBypassChanged (this, slot);
    }
}

void PluginHost::setMasterBypassed (bool bypass)
{
    if (isBusy() || masterBypassed.load() == bypass)
        return;
    auto keepAlive = weak_from_this().lock();
    flushPendingSettings();
    masterBypassed.store (bypass);
    markLatencyDirty();
    refreshLatency();
    captureHistory (bypass ? "Master bypass on" : "Master bypass off");
    sendChangeMessage();
}

void PluginHost::claimEditorView (EditorLifecycleListener* view)
{
    if (shuttingDown.load())
        return;
    if (activeEditorView == view)
        return;
    if (activeEditorView != nullptr)
        activeEditorView->hostedEditorsTakenByAnotherWindow();
    activeEditorView = view;
}

void PluginHost::releaseEditorView (EditorLifecycleListener* view)
{
    if (activeEditorView == view)
        activeEditorView = nullptr;
}

std::unique_ptr<juce::AudioProcessorEditor> PluginHost::createHostedEditor (int index)
{
    if (shuttingDown.load())
        return {};
    auto keepAlive = weak_from_this().lock();
    ChainEditScope edit (*this);
    // A quick reopen must retire the old native view before asking JUCE for
    // another active editor belonging to this same processor.
    if (juce::isPositiveAndBelow (index, static_cast<int> (chain.size())))
    {
        auto& effect = chain[static_cast<size_t> (index)];
        disposeEditor (std::move (effect.retiredEditor), effect.diagnosticName);
    }
    if (shuttingDown.load())
        return {};
    juce::AudioPluginInstance* plugin = nullptr;
    if (juce::isPositiveAndBelow (index, static_cast<int> (chain.size())))
        plugin = chain[static_cast<size_t> (index)].plugin.get();
    if (plugin == nullptr)
        return {};

    // Editor creation runs on the message thread. That same thread owns chain
    // removal, so the instance remains alive without holding the audio lock
    // across third-party UI code.
    if (plugin->hasEditor())
        if (auto* nativeEditor = plugin->createEditorAndMakeActive())
            return std::unique_ptr<juce::AudioProcessorEditor> (nativeEditor);

    return std::make_unique<juce::GenericAudioProcessorEditor> (*plugin);
}

void PluginHost::retireHostedEditor (std::uint64_t id, std::unique_ptr<juce::AudioProcessorEditor> editor)
{
    if (editor == nullptr)
        return;
    auto keepAlive = weak_from_this().lock();
    ChainEditScope edit (*this);
    // Native hide/detach callbacks can pump nested UI loops too. Keep queued
    // release/shutdown work deferred until this detachment has returned.
    juce::String diagnosticName;
    for (const auto& effect : chain)
        if (effect.id == id) diagnosticName = effect.diagnosticName;
    for (const auto& effect : inactiveEffects)
        if (effect.id == id) diagnosticName = effect.diagnosticName;
    DCCITrace::Scope detachTrace (editor->getAudioProcessor(), "detach editor", diagnosticName);
    editor->setVisible (false);
    if (auto* parent = editor->getParentComponent())
        parent->removeChildComponent (editor.get());
    // Stack-owned hosts are used by tests; production hosts use createShared.
    if (keepAlive == nullptr)
    {
        disposeEditor (std::move (editor), {});
        return;
    }
    const auto store = [&] (std::vector<Effect>& effects)
    {
        for (auto& effect : effects)
            if (effect.id == id)
            {
                jassert (effect.retiredEditor == nullptr);
                effect.retiredEditor = std::move (editor);
                pendingEditorRelease = true;
                retainModuleForDeferredCleanup();
                triggerAsyncUpdate();
                return true;
            }
        return false;
    };
    if (! store (chain) && ! store (inactiveEffects))
        disposeEditor (std::move (editor), {});
}

void PluginHost::flushRetiredEditors()
{
    auto keepAlive = weak_from_this().lock();
    ChainEditScope edit (*this);
    pendingEditorRelease = false;
    const auto closeOne = [&] (std::vector<Effect>& effects)
    {
        for (auto& effect : effects)
            if (effect.retiredEditor)
            {
                disposeEditor (std::move (effect.retiredEditor), effect.diagnosticName);
                return true;
            }
        return false;
    };
    if (! closeOne (chain)) closeOne (inactiveEffects);
    const auto hasEditor = [] (const Effect& effect) { return effect.retiredEditor != nullptr; };
    pendingEditorRelease = std::any_of (chain.begin(), chain.end(), hasEditor)
                        || std::any_of (inactiveEffects.begin(), inactiveEffects.end(), hasEditor);
}

void PluginHost::startScan (bool retryFailed)
{
    if (shuttingDown.load())
        return;
    if (scanner != nullptr)
        scanner->start (retryFailed);
}

void PluginHost::stopScan()
{
    if (scanner != nullptr)
        scanner->requestStop();
}

bool PluginHost::clearPluginCache (juce::String& error)
{
    if (shuttingDown.load() || isScanning())
    {
        error = "Stop the scan before clearing the cache.";
        return false;
    }
    PluginCacheLock cacheLock;
    if (! cacheLock.locked())
    {
        error = "Another scan is running, or the cache is not writable.";
        return false;
    }
    bool ok = true;
    for (const auto& directory : { DCCIFiles::supportDirectory(), DCCIFiles::legacySupportDirectory() })
        for (const auto* name : { "known-plugins.xml", "scan-dead-mans-pedal.txt", "scan-report.txt" })
        {
            const auto file = directory.getChildFile (name);
            if (file.exists() && ! file.deleteFile()) ok = false;
        }
    // An empty, atomic registry also gives other instances a new disk stamp.
    juce::KnownPluginList empty;
    if (auto xml = empty.createXml())
        ok = DCCIFiles::pluginRegistry().replaceWithText (xml->toString()) && ok;
    reloadKnownPlugins();
    error = ok ? juce::String() : "Some cache files could not be cleared. Check their permissions.";
    return ok;
}

void PluginHost::reloadKnownPlugins()
{
    if (shuttingDown.load() || isScanning())
        return;
    auto& cache = registryCache();
    std::shared_ptr<const juce::XmlElement> xml;
    {
        const juce::ScopedLock guard (cache.lock);
        cache.check (true);
        xml = cache.xml;
        loadedRegistryStamp = cache.stamp;
    }

    if (xml != nullptr)
        knownPlugins.recreateFromXml (*xml);
    else
    {
        knownPlugins.clear();
        knownPlugins.clearBlacklistedFiles();
    }

    ++registryRevision;
    sendChangeMessage();
}

bool PluginHost::isScanning() const
{
    return scanner != nullptr && scanner->isScanning();
}

float PluginHost::getScanProgress() const
{
    return scanner != nullptr ? scanner->getProgress() : 0.0f;
}

juce::String PluginHost::getScanStatus() const
{
    return scanner != nullptr ? scanner->getStatus() : "Ready";
}

juce::ValueTree PluginHost::createState() const
{
    // JUCE's hosted VST3 state getter takes MessageManagerLock. Calling it on
    // a DAW save worker deadlocks when the DAW's UI is joining that worker.
    // State capture must also never hold pluginLock: try-lock failure otherwise
    // turns processed audio into dry input for entire blocks.
    auto* self = const_cast<PluginHost*> (this);
    if (isMessageThread() && ! shuttingDown.load() && ! capturingState
        && pendingReleaseGeneration.load() == 0 && ! isBusy())
        self->refreshStateSnapshot();
    return copyStateSnapshot();
}

bool PluginHost::refreshEffectState (Effect& effect, juce::String* error, bool forceNativeState)
{
    if (effect.plugin == nullptr || shuttingDown.load()) return false;
    const bool notifiedNativeEdit = effect.listener != nullptr && effect.listener->nativeStateChanged.exchange (false);
    bool captured = true;
    const juce::ScopedValueSetter<bool> guard (capturingState, true);
    auto& saved = effect.savedState;
    juce::ValueTree item ("EFFECT");
    if (auto xml = effect.plugin->getPluginDescription().createXml())
        item.setProperty ("pluginDescription", xml->toString(), nullptr);
    juce::MemoryBlock data;
    const auto previousNativeState = saved.nativeState;
    auto captureMirror = saved.parameters;
    captureMirror->settlingStateCapture.store (true);
    auto captureEpoch = ++captureMirror->stateCaptureEpoch;
    try
    {
        DCCITrace::Scope saveTrace (effect.plugin.get(), "save state", effect.diagnosticName);
        effect.plugin->getStateInformation (data);
        item.setProperty ("pluginState", data.toBase64Encoding(), nullptr);
    }
    catch (...)
    {
        // Keep the last successful private-state blob if a plugin rejects a
        // save. Exposed parameters below still reflect current controls.
        item.setProperty ("pluginState", saved.nativeState.getProperty ("pluginState"), nullptr);
        captured = false;
        if (error != nullptr) *error = "This plugin could not copy its current settings. The previous clipboard was kept.";
        juce::Logger::writeToLog ("DCCI: an effect rejected state capture.");
    }
    saved.nativeState = item;
    if (pendingOpaqueChange.load() && previousNativeState.isValid() && ! item.isEquivalentTo (previousNativeState))
        confirmedOpaqueChange.store (true);
    const auto previousParameterIds = saved.parameterIds;
    saved.parameterIds.clear();
    const auto& parameters = effect.plugin->getParameters();
    if (parameters.size() > saved.parameters->capacity)
    {
        const bool listening = effect.listener != nullptr;
        effect.listener.reset();
        saved.parameters = std::make_shared<ParameterMirror> (parameters.size());
        captureMirror->settlingStateCapture.store (false);
        captureMirror = saved.parameters;
        captureMirror->settlingStateCapture.store (true);
        captureEpoch = ++captureMirror->stateCaptureEpoch;
        if (listening)
        effect.listener = std::make_unique<EffectChangeListener> (*this, *effect.plugin, effect.id, saved.parameters, effect.latency, effect.controlLinks);
    }
    bool parametersChanged = effect.capturedParameters.size() != static_cast<std::size_t> (parameters.size());
    effect.capturedParameters.resize (static_cast<std::size_t> (parameters.size()));
    for (int i = 0; i < parameters.size(); ++i)
    {
        auto previous = saved.parameters->values[static_cast<std::size_t> (i)].load (std::memory_order_relaxed);
        const auto value = parameters[i]->getValue();
        auto& capturedValue = effect.capturedParameters[static_cast<std::size_t> (i)];
        parametersChanged = parametersChanged || capturedValue != value;
        capturedValue = value;
        saved.parameterIds.add (parameterKey (*parameters[i], i));
        saved.parameters->values[static_cast<std::size_t> (i)].compare_exchange_strong (
            previous, ParameterMirror::next (previous, value), std::memory_order_relaxed);
    }
    if (notifiedNativeEdit || previousParameterIds != saved.parameterIds) bindControlLinks (effect);
    // Some native getters enqueue an unchanged restart/dirty notification.
    // Settle those already-queued UI callbacks before accepting a new private
    // edit; background changes and parameter values are still captured.
    if (! juce::MessageManager::callAsync ([captureMirror, captureEpoch]
        {
            if (captureMirror->stateCaptureEpoch == captureEpoch)
                captureMirror->settlingStateCapture.store (false);
        })) captureMirror->settlingStateCapture.store (false);
    const bool nativeEdit = forceNativeState || effect.listener == nullptr || notifiedNativeEdit;
    try
    {
        // Parameter edits must preserve DSP tails in every lane. Native preset
        // notifications (or private-state changes without changed controls)
        // require a complete staged replacement; ordinary knobs do not.
        synchronizeReplicas (effect, captured && (nativeEdit || ! parametersChanged));
        if (captured && parametersChanged && ! nativeEdit && effect.replicasSynchronized->load())
            effect.replicatedState = data;
    }
    catch (...) { setPlaybackUnavailable (effect, true); captured = false;
        if (error != nullptr) *error = "Could not synchronize all channel copies."; }
    return captured;
}

void PluginHost::refreshStateSnapshot()
{
    if (shuttingDown.load() || capturingState || isBusy()) return;
    auto keepAlive = weak_from_this().lock();
    ChainEditScope edit (*this);
    // Native state calls may pump UI messages. Keep membership, editor and
    // processor lifetimes stable until every call has returned.
    persistentStateDirty.store (false);
    for (auto& effect : chain) refreshEffectState (effect);
    publishStateSnapshot();
}

void PluginHost::publishStateSnapshot()
{
    if (shuttingDown.load() || restoringState.isValid()) return;
    const juce::ScopedLock pending (pendingStateLock);
    if (pendingRestoreState.isValid()) return;
    refreshAutomationBindings();
    auto snapshot = std::make_shared<ChainStateSnapshot>();
    snapshot->options = auxiliaryState();
    snapshot->effects.reserve (chain.size());
    for (const auto& effect : chain)
    {
        auto saved = effect.savedState;
        saved.bypassed = effect.bypassed;
        saved.automationId = effect.id;
        saved.nativeState = saved.nativeState.createCopy();
        saved.nativeState.setProperty ("alias", effect.alias, nullptr);
        saved.nativeState.setProperty ("instanceUid", effect.automationUid, nullptr);
        saved.nativeState.setProperty ("controlLinks", serialiseControlLinks (*effect.controlLinks), nullptr);
        snapshot->effects.push_back (std::move (saved));
    }
    stateSnapshot.store (std::shared_ptr<const ChainStateSnapshot> (std::move (snapshot)), std::memory_order_release);
}

juce::ValueTree PluginHost::copyStateSnapshot() const
{
    juce::ValueTree state ("DCCI_HOST");
    state.setProperty ("masterBypassed", masterBypassed.load(), nullptr);
    if (shuttingDown.load()) return state;
    const auto snapshot = stateSnapshot.load (std::memory_order_acquire);
    if (snapshot == nullptr) return state;
    if (snapshot->pendingRestore.isValid()) return snapshot->pendingRestore.createCopy();
    state.copyPropertiesFrom (snapshot->options, nullptr);
    state.setProperty ("masterBypassed", masterBypassed.load(), nullptr);
    for (const auto& saved : snapshot->effects)
    {
        auto item = saved.nativeState.isValid() ? saved.nativeState.createCopy() : juce::ValueTree ("EFFECT");
        item.setProperty ("bypassed", saved.bypassed, nullptr);
        juce::Array<juce::var> ids, values;
        for (int i = 0; i < saved.parameterIds.size(); ++i)
        {
            ids.add (saved.parameterIds[i]);
            float value = ParameterMirror::value (saved.parameters->values[static_cast<std::size_t> (i)].load (std::memory_order_relaxed));
            if (automationBank->assigned.load() > 0)
                for (const auto& slot : automationBank->slots)
                    if (slot.effect.load() == saved.automationId && slot.index.load() == i) value = slot.pending.load() ? slot.desired.load() : slot.value.load();
            values.add (value);
        }
        // Overlay the live controls on the last UI-owned private-state blob.
        // A worker save immediately after a gesture therefore loses no edits.
        // JSON strings survive the outer processor's XML state container as
        // well as the app's binary ValueTree connection protocol.
        item.setProperty ("snapshotParameterIds", juce::JSON::toString (juce::var (ids), true), nullptr);
        item.setProperty ("snapshotParameters", juce::JSON::toString (juce::var (values), true), nullptr);
        state.addChild (item, -1, nullptr);
    }
    return state;
}

void PluginHost::restoreParameterSnapshot (juce::AudioPluginInstance& plugin, const juce::ValueTree& item)
{
    const auto idValues = juce::JSON::parse (item.getProperty ("snapshotParameterIds").toString());
    const auto parameterValues = juce::JSON::parse (item.getProperty ("snapshotParameters").toString());
    const auto* ids = idValues.getArray();
    const auto* values = parameterValues.getArray();
    if (ids == nullptr || values == nullptr) return; // Existing sessions keep their full native state.
    for (int i = 0; i < juce::jmin (ids->size(), values->size()); ++i)
    {
        const auto value = static_cast<float> ((*values)[i]);
        if (! std::isfinite (value) || value < 0.0f || value > 1.0f) continue;
        // A mode setter may rebuild subsequent controls; resolve by stable ID
        // each time rather than retaining parameter pointers across setters.
        const auto key = (*ids)[i].toString();
        const auto& current = plugin.getParameters();
        auto* parameter = juce::isPositiveAndBelow (i, current.size()) && parameterKey (*current[i], i) == key
            ? current[i] : findParameter (plugin, key);
        if (parameter != nullptr)
            if (std::abs (parameter->getValue() - value) > 1.0e-7f)
                parameter->setValueNotifyingHost (value);
    }
}

juce::ValueTree PluginHost::copyPluginSettings (std::uint64_t id, juce::String& error)
{
    error.clear();
    if (! isMessageThread() || isBusy() || capturingState || pendingReleaseGeneration.load() != 0
        || consoleGestureActive || activeGestures.load() != 0)
    {
        error = "Wait for this channel's current operation to finish.";
        return {};
    }
    auto keepAlive = weak_from_this().lock();
    flushPendingSettings();
    ChainEditScope edit (*this);
    for (int i = 0; i < static_cast<int> (chain.size()); ++i)
        if (chain[static_cast<std::size_t> (i)].id == id)
        {
            if (! refreshEffectState (chain[static_cast<std::size_t> (i)], &error) || shuttingDown.load()) return {};
            publishStateSnapshot();
            auto settings = copyStateSnapshot().getChild (i).createCopy();
            settings.removeProperty ("bypassed", nullptr);
            settings.removeProperty ("instanceUid", nullptr); settings.removeProperty ("alias", nullptr);
            return settings;
        }
    error = "This plugin is no longer in the channel.";
    return {};
}

bool PluginHost::canPastePluginSettings (std::uint64_t id, const juce::ValueTree& settings) const
{
    if (! settings.hasType ("EFFECT")) return false;
    const auto xml = juce::parseXML (settings.getProperty ("pluginDescription").toString());
    juce::PluginDescription copied;
    if (xml == nullptr || ! copied.loadFromXml (*xml)) return false;
    for (const auto& effect : chain)
        if (effect.id == id)
        {
            const auto target = effect.plugin->getPluginDescription();
            return copied.pluginFormatName == target.pluginFormatName && copied.isDuplicateOf (target);
        }
    return false;
}

void PluginHost::pastePluginSettingsAsync (std::uint64_t id, const juce::ValueTree& settings, LoadCallback callback)
{
    if (! isMessageThread() || isBusy() || consoleGestureActive || activeGestures.load() != 0)
    {
        if (callback) callback (false, "Wait for this channel's current operation to finish.");
        return;
    }
    if (! canPastePluginSettings (id, settings))
    {
        if (callback) callback (false, "Copy settings from the same plugin and format before pasting here.");
        return;
    }
    auto keepAlive = weak_from_this().lock();
    // Capture the destination's complete current state before replacing it.
    // This keeps private preset data exact for saves after Undo as well as
    // for the live cached instance; only this effect's getter is entered.
    juce::String captureError;
    if (! copyPluginSettings (id, captureError).isValid())
    {
        if (callback && ! shuttingDown.load()) callback (false, captureError);
        return;
    }
    auto operation = std::make_shared<PendingPaste>();
    operation->state = juce::ValueTree ("DCCI_HOST");
    auto item = settings.createCopy();
    for (const auto& effect : chain)
        if (effect.id == id)
        {
            // Load the destination's binary, even when copied metadata is old.
            if (auto xml = effect.plugin->getPluginDescription().createXml())
                item.setProperty ("pluginDescription", xml->toString(), nullptr);
            item.setProperty ("bypassed", static_cast<bool> (effect.bypassed), nullptr);
            break;
        }
    operation->state.addChild (item, -1, nullptr);
    operation->settingsTarget = id;
    operation->callback = std::move (callback);
    operation->generation = ++chainGeneration;
    pasteOperation = operation;
    sendChangeMessage();
    stageNextPasteEffect (operation);
}

void PluginHost::pasteEffectsAsync (const juce::ValueTree& state, LoadCallback callback)
{
    if (isBusy())
    {
        if (callback)
            callback (false, "Wait for this channel's current operation to finish.");
        return;
    }
    flushPendingSettings();
    replaceEffectsAsync (state, std::move (callback));
}

void PluginHost::replaceEffectsAsync (const juce::ValueTree& state, LoadCallback callback, bool allowUnavailable)
{
    if (! state.isValid() || ! state.hasType ("DCCI_HOST"))
    {
        if (callback)
            callback (false, "The copied effects are invalid.");
        return;
    }

    bool restorePending;
    {
        const juce::ScopedLock lock (pendingStateLock);
        restorePending = pendingRestoreState.isValid();
    }
    if (restorePending || restoringState.isValid())
    {
        if (callback)
            callback (false, "Wait for this channel's project state to finish loading.");
        return;
    }

    cancelPaste ("Paste replaced by a newer paste.");
    auto operation = std::make_shared<PendingPaste>();
    operation->state = state.createCopy();
    operation->allowUnavailable = allowUnavailable;
    operation->callback = std::move (callback);
    operation->generation = ++chainGeneration;
    pasteOperation = operation;
    sendChangeMessage();
    stageNextPasteEffect (operation);
}

void PluginHost::cancelPaste (const juce::String& reason)
{
    auto operation = std::move (pasteOperation);
    if (operation == nullptr)
        return;

    ++chainGeneration;
    sendChangeMessage();
    if (operation->callback)
        operation->callback (false, reason);
}

void PluginHost::finishPasteWithError (const std::shared_ptr<PendingPaste>& operation,
                                       const juce::String& error)
{
    if (pasteOperation != operation)
        return;

    pasteOperation.reset();
    sendChangeMessage();
    if (operation->callback)
        operation->callback (false, error);
    // The staged effects are released when the operation goes out of scope.
    // The destination chain and its native editors were never touched.
}

void PluginHost::stageNextPasteEffect (const std::shared_ptr<PendingPaste>& operation)
{
    if (shuttingDown.load())
        return;
    auto keepAlive = weak_from_this().lock();
    if (pasteOperation != operation || chainGeneration != operation->generation)
        return;

    if (operation->nextIndex >= operation->state.getNumChildren())
    {
        commitPaste (operation);
        return;
    }

    const auto item = operation->state.getChild (operation->nextIndex++);
    auto xml = juce::parseXML (item.getProperty ("pluginDescription").toString());
    juce::PluginDescription description;
    if (! item.hasType ("EFFECT") || xml == nullptr || ! description.loadFromXml (*xml))
    {
        finishPasteWithError (operation, "A copied effect has an invalid description.");
        return;
    }

    const bool bypassed = static_cast<bool> (item.getProperty ("bypassed", false));
    double rate;
    int blockSize;
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        rate = currentSampleRate;
        blockSize = currentBlockSize;
    }

    juce::WeakReference<PluginHost> weakThis (this);
    createPluginInstanceAsync (
        description, rate, blockSize,
        [weakThis, operation, bypassed, name = description.name]
        (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
        {
            auto* owner = weakThis.get();
            if (owner == nullptr || owner->shuttingDown.load() || owner->pasteOperation != operation
                || owner->chainGeneration != operation->generation)
                return;
            auto keepAlive = owner->weak_from_this().lock();

            if (instance == nullptr)
            {
                owner->finishPasteWithError (operation,
                    "Could not load " + name + ". " + (error.isNotEmpty() ? error : "Plugin unavailable."));
                return;
            }

            const auto id = ++owner->nextEffectId;
            operation->staged.push_back ({ std::move (instance), bypassed, id, false, {} });
            operation->staged.back().diagnosticName = name;
            // Some formats call back immediately; keep a long chain off the C++ stack.
            juce::MessageManager::callAsync ([weakThis, operation]
            {
                if (auto* host = weakThis.get())
                    host->stageNextPasteEffect (operation);
            });
        });
}

void PluginHost::commitPaste (const std::shared_ptr<PendingPaste>& operation)
{
    std::vector<Effect> removed;
    if (operation->settingsTarget != 0)
    {
        if (operation->staged.size() != 1 || std::none_of (chain.begin(), chain.end(), [&] (const auto& effect)
            { return effect.id == operation->settingsTarget; }))
        {
            finishPasteWithError (operation, "This plugin is no longer in the channel.");
            return;
        }
        // Reserve before entering the realtime lock; single-slot commit only
        // moves prepared storage, it never allocates or calls native code.
        removed.reserve (1);
    }
    inactiveEffects.reserve (inactiveEffects.size() + (operation->settingsTarget != 0 ? 1 : chain.size()));
    ++editingChainDepth;
    for (;;)
    {
        if (pasteOperation != operation || chainGeneration != operation->generation)
        {
            endChainEdit();
            return;
        }

        double rate;
        int blockSize;
        int format;
        bool shouldPrepare;
        {
            const juce::SpinLock::ScopedLockType lock (pluginLock);
            rate = currentSampleRate;
            blockSize = currentBlockSize;
            format = currentFormat.load();
            shouldPrepare = prepared;
        }

        // Newly loaded plugins stay private while preparation and state
        // loading run. The audio thread continues to use the old chain.
        for (int i = 0; i < static_cast<int> (operation->staged.size()); ++i)
        {
            auto& effect = operation->staged[static_cast<size_t> (i)];
            if (effect.isPrepared)
                releaseEffectPlayback (effect);
            effect.isPrepared = false;
            try
            {
                const auto configure = [&]
                {
                    try
                    {
                        if (shouldPrepare) configurePluginForPlayback (effect, rate, blockSize, ChannelFormats::layout (format));
                        else { configurePluginForPlayback (effect, rate, blockSize, ChannelFormats::layout (format)); releaseEffectPlayback (effect); }
                    }
                    catch (const LayoutError&)
                    { if (! operation->allowUnavailable) throw; setPlaybackUnavailable (effect, true); }
                };
                configure();
                const auto playbackLayout = effect.plugin->getBusesLayout();
                juce::MemoryBlock savedState;
                const auto encoded = operation->state.getChild (i).getProperty ("pluginState").toString();
                if (encoded.isNotEmpty() && ! savedState.fromBase64Encoding (encoded))
                {
                    endChainEdit();
                    finishPasteWithError (operation, "A copied effect has invalid settings data.");
                    return;
                }
                if (savedState.getSize() != 0)
                    effect.plugin->setStateInformation (savedState.getData(),
                                                        static_cast<int> (savedState.getSize()));
                restoreParameterSnapshot (*effect.plugin, operation->state.getChild (i));
                restoreControlLinks (effect, operation->state.getChild (i));
                // A complete state can re-enable sidechains or change main buses.
                // Renegotiate before this privately staged instance is published.
                if (! effect.isPrepared || playbackLayout != effect.plugin->getBusesLayout())
                {
                    if (effect.isPrepared)
                        releaseEffectPlayback (effect);
                    effect.isPrepared = false;
                    configure();
                }
                refreshEffectState (effect, nullptr, true);
            }
            catch (const std::exception& error)
            {
                endChainEdit();
                finishPasteWithError (operation, "Could not restore a copied effect: " + juce::String (error.what()));
                return;
            }
            catch (...)
            {
                endChainEdit();
                finishPasteWithError (operation, "Could not restore a copied effect.");
                return;
            }
        }

        bool ready;
        {
            const juce::SpinLock::ScopedLockType lock (pluginLock);
            ready = pasteOperation == operation && chainGeneration == operation->generation
                    && rate == currentSampleRate && blockSize == currentBlockSize
                    && format == currentFormat.load()
                    && shouldPrepare == prepared;
            if (ready)
            {
                if (operation->settingsTarget == 0)
                {
                    removed.swap (chain);
                    chain.swap (operation->staged);
                }
                else
                {
                    for (auto& effect : chain)
                        if (effect.id == operation->settingsTarget)
                        {
                            const auto uid = effect.automationUid, alias = effect.alias;
                            removed.push_back (std::move (effect));
                            effect = std::move (operation->staged.front());
                            effect.automationUid = uid; effect.alias = alias;
                            break;
                        }
                }
            }
        }
        if (ready)
            break;
    }

    editorListeners.call (&EditorLifecycleListener::hostedPluginWillChange, operation->settingsTarget);
    for (auto& effect : removed)
    {
        effect.listener.reset();
        inactiveEffects.push_back (std::move (effect));
    }
    removed.clear();

    pasteOperation.reset();
    if (operation->settingsTarget == 0 && operation->state.hasProperty ("preSpace")) restoreAuxiliaryState (operation->state);
    attachEffectListeners();
    endChainEdit();
    captureHistory (operation->settingsTarget != 0 ? "Paste plugin settings" : "Paste replace effects");
    sendChangeMessage();
    if (operation->callback)
        operation->callback (true, {});
}

void PluginHost::restoreStateAsync (const juce::ValueTree& state)
{
    if (shuttingDown.load())
        return;
    if (! state.isValid() || ! state.hasType ("DCCI_HOST"))
        return;

    {
        const juce::ScopedLock lock (pendingStateLock);
        pendingRestoreState = state.createCopy();
        // Preserve the incoming complete chain if the host saves again while
        // native instances are still loading on the UI thread.
        refreshAutomationBindings();
    auto snapshot = std::make_shared<ChainStateSnapshot>();
        snapshot->pendingRestore = pendingRestoreState;
        stateSnapshot.store (std::shared_ptr<const ChainStateSnapshot> (std::move (snapshot)), std::memory_order_release);
    }

    triggerAsyncUpdate();
}

void PluginHost::handleAsyncUpdate()
{
    if (! shuttingDown.load() && automationBank->assigned.load() > 0 && automationBank->pendingValues.load() && ! isBusy())
    { ChainEditScope edit (*this); drainAutomationValues(); }
    drainControlLinks();
    if (shuttingDown.load())
    {
        if (! replayingHistory && ! isEditingChain())
            finishShutdownWhenIdle();
        return;
    }
    // Native controls can pump nested message loops. Defer project replacement
    // until Undo/Redo has stopped using its plugin instances.
    if (replayingHistory || isEditingChain())
        return;
    refreshLatency();
    if (pendingEditorRelease)
    {
        auto keepAlive = weak_from_this().lock();
        if (! keepAlive) { flushRetiredEditors(); return; }
        if (! editorReleaseQueued)
        {
            editorReleaseQueued = true;
            DeferredNativeCleanup::enqueue ([keepAlive]
            {
                if (keepAlive->shuttingDown.load()) { keepAlive->editorReleaseQueued = false; return true; }
                if (keepAlive->replayingHistory || keepAlive->isEditingChain()) return false;
                keepAlive->flushRetiredEditors();
                if (keepAlive->pendingEditorRelease) return false;
                keepAlive->editorReleaseQueued = false;
                keepAlive->triggerAsyncUpdate();
                return true;
            });
        }
        return;
    }
    const auto releaseGeneration = pendingReleaseGeneration.load();
    if (releaseGeneration != handledReleaseGeneration)
    {
        if (releaseGeneration != 0 && releaseGeneration == playbackGeneration.load())
        {
            auto keepAlive = weak_from_this().lock();
            if (keepAlive != nullptr)
            {
                if (! releaseRetryPending)
                {
                    releaseRetryPending = true;
                    DeferredNativeCleanup::enqueue ([keepAlive, releaseGeneration]
                    {
                        if (! keepAlive->shuttingDown.load()
                            && releaseGeneration == keepAlive->playbackGeneration.load())
                        {
                            if (keepAlive->replayingHistory || keepAlive->isEditingChain()) return false;
                            if (! keepAlive->releaseResourcesNow (releaseGeneration)) return false;
                            keepAlive->handledReleaseGeneration = releaseGeneration;
                        }
                        keepAlive->releaseRetryPending = false;
                        if (! keepAlive->shuttingDown.load()) keepAlive->triggerAsyncUpdate();
                        return true;
                    });
                }
                return;
            }
            if (! releaseResourcesNow (releaseGeneration)) return;
            handledReleaseGeneration = releaseGeneration;
            return;
        }
        handledReleaseGeneration = releaseGeneration;
    }
    juce::ValueTree state;
    {
        const juce::ScopedLock lock (pendingStateLock);
        state = pendingRestoreState;
        pendingRestoreState = {};
    }

    if (! state.isValid())
    {
        drainGroupedParameters();
    for (auto& effect : chain)
        try { synchronizeReplicas (effect, false); } catch (...) {}
    if (persistentStateDirty.load()) refreshStateSnapshot();
        return;
    }

    // Older sessions have no master switch and load with processing enabled.
    masterBypassed.store (static_cast<bool> (state.getProperty ("masterBypassed", false)));
    restoreAuxiliaryState (state);
    restoringState = state;
    ignoreHostedChanges.store (true);
    history.reset (juce::ValueTree ("DCCI_HOST"), 0);
    consoleHistory.clear();
    consoleGestureActive = false;
    destroyInactiveEffects();
    restoringIndex = 0;
    // Existing one-effect sessions used properties on the root. Preserve them.
    if (state.getNumChildren() == 0 && state.hasProperty ("pluginDescription"))
    {
        juce::ValueTree legacyEffect ("EFFECT");
        legacyEffect.copyPropertiesFrom (state, nullptr);
        restoringState = juce::ValueTree ("DCCI_HOST");
        restoringState.addChild (legacyEffect, -1, nullptr);
    }

    clearPlugins();
    restoreNextPlugin();
}

void PluginHost::restoreNextPlugin()
{
    if (! restoringState.isValid() || restoringIndex >= restoringState.getNumChildren())
    {
        restoringState = {};
        ignoreHostedChanges.store (false);
        resetHistory();
        sendChangeMessage();
        return;
    }

    const auto item = restoringState.getChild (restoringIndex++);
    const auto xmlText = item.getProperty ("pluginDescription").toString();
    auto xml = juce::parseXML (xmlText);
    if (xml == nullptr)
    {
        restoreNextPlugin();
        return;
    }

    juce::PluginDescription description;
    if (! description.loadFromXml (*xml))
    {
        restoreNextPlugin();
        return;
    }

    const auto generation = chainGeneration;
    juce::WeakReference<PluginHost> weakThis (this);

    addPluginAsync (
        description,
        [weakThis, generation, item]
        (bool ok, const juce::String&) mutable
        {
            auto* owner = weakThis.get();
            if (owner == nullptr || generation != owner->chainGeneration)
                return;
            if (ok)
            {
                owner->finishRestoringEffect (owner->chain.back().id, generation, item);
                return;
            }
            owner->restoreNextPlugin();
        });
}

void PluginHost::finishRestoringEffect (std::uint64_t id, std::uint64_t generation, const juce::ValueTree& item)
{
    if (shuttingDown.load() || generation != chainGeneration) return;
    auto keepAlive = weak_from_this().lock();
    ChainEditScope edit (*this);
    const auto playback = playbackGeneration.load();
    const auto shouldPrepare = prepared.load();
    {
        const juce::SpinLock::ScopedTryLockType lock (pluginLock);
        if (! lock.isLocked())
        {
            juce::WeakReference<PluginHost> weak (this);
            juce::Timer::callAfterDelay (10, [weak, id, generation, item]
            { if (auto* host = weak.get()) host->finishRestoringEffect (id, generation, item); });
            return;
        }
        prepared.store (false);
    }
    auto found = std::find_if (chain.begin(), chain.end(), [id] (const auto& effect) { return effect.id == id; });
    if (found == chain.end()) return;
    auto& effect = *found;
    effect.bypassed = static_cast<bool> (item.getProperty ("bypassed", false));
    try
    {
        const auto playbackLayout = effect.plugin->getBusesLayout();
        juce::MemoryBlock saved;
        saved.fromBase64Encoding (item.getProperty ("pluginState").toString());
        if (saved.getSize() != 0)
            effect.plugin->setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
        restoreParameterSnapshot (*effect.plugin, item);
        restoreControlLinks (effect, item);
        if (! effect.isPrepared || playbackLayout != effect.plugin->getBusesLayout())
        {
            if (effect.isPrepared) releaseEffectPlayback (effect);
            effect.isPrepared = false;
            if (shouldPrepare)
                configurePluginForPlayback (effect, currentSampleRate, currentBlockSize, ChannelFormats::layout (currentFormat.load()));
            else
            { configurePluginForPlayback (effect, currentSampleRate, currentBlockSize, ChannelFormats::layout (currentFormat.load())); releaseEffectPlayback (effect); }
        }
        refreshEffectState (effect, nullptr, true);
    }
    catch (const LayoutError&)
    {
        effect.isPrepared = false;
        setPlaybackUnavailable (effect, true);
        refreshEffectState (effect, nullptr, true);
    }
    catch (...)
    {
        if (effect.isPrepared) releaseEffectPlayback (effect);
        effect.isPrepared = false;
        effect.bypassed = true;
        juce::Logger::writeToLog ("DCCI could not restore " + effect.plugin->getName());
    }
    prepared.store (shouldPrepare && playback == playbackGeneration.load() && ! shuttingDown.load());
    if (! shuttingDown.load()) restoreNextPlugin();
}

PluginHost::EffectChangeListener::EffectChangeListener (PluginHost& h,
                                                       juce::AudioPluginInstance& p,
                                                       std::uint64_t effectId,
                                                       std::shared_ptr<ParameterMirror> mirror,
                                                       std::shared_ptr<std::atomic<int>> samples,
                                                       std::shared_ptr<ControlLinks> links)
    : owner (h), processor (p), id (effectId), parameterMirror (std::move (mirror)), latency (std::move (samples)), controlLinks (std::move (links))
{
    latency->store (juce::jmax (0, processor.getLatencySamples()), std::memory_order_release);
    refreshGroupWritable();
    processor.addListener (this);
    owner.markLatencyDirty();
}

PluginHost::LaneLatencyListener::LaneLatencyListener (PluginHost& h, juce::AudioPluginInstance& p,
                                                      std::shared_ptr<std::atomic<int>> samples)
    : owner (h), processor (p), latency (std::move (samples))
{
    latency->store (juce::jmax (0, processor.getLatencySamples()), std::memory_order_release);
    processor.addListener (this);
    owner.markLatencyDirty();
}

PluginHost::LaneLatencyListener::~LaneLatencyListener() { processor.removeListener (this); }

void PluginHost::LaneLatencyListener::audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details)
{
    if (details.parameterInfoChanged) owner.automationBank->assigned.store (0);
    if (details.latencyChanged)
    {
        latency->store (juce::jmax (0, processor.getLatencySamples()), std::memory_order_release);
        owner.markLatencyDirty();
    }
}

PluginHost::EffectChangeListener::~EffectChangeListener()
{
    processor.removeListener (this);
    owner.activeGestures.fetch_sub (gestures.exchange (0));
}

void PluginHost::EffectChangeListener::audioProcessorParameterChanged (juce::AudioProcessor*,
                                                                      int parameter, float value)
{
    owner.automationBank->observe (id, parameter, value);
    // Silent UI state replay (Undo/session/remote refresh) changes the local
    // baseline, so a later knob edit cannot accidentally rebroadcast it.
    if (owner.groupPluginTracking.load() && owner.ignoreHostedChanges.load() && ! owner.recordingRemoteGroupEdit && ! groupDirty.load() && isMessageThread())
        if (auto* effect = owner.activeEffect (id); effect && juce::isPositiveAndBelow (parameter, static_cast<int> (effect->groupValues.size())))
            effect->groupValues[static_cast<std::size_t> (parameter)] = value;
    if (owner.groupPluginTracking.load (std::memory_order_relaxed) && parameter >= 0
        && (parameter >= trackedParameters || (groupWritable[static_cast<std::size_t> (parameter / 64)].load (std::memory_order_relaxed) & (std::uint64_t { 1 } << (parameter % 64))) != 0)
        && ! owner.ignoreHostedChanges.load() && ! owner.applyingGroupPlugin && ! owner.shuttingDown.load())
    {
        if (isMessageThread() && ! owner.applyingAutomation) groupManual.store (true);
        groupDirty.store (true, std::memory_order_release);
    }
    // Update live save values even for automation and history replay, which
    // deliberately do not record new Undo actions. No allocation or UI call.
    if (juce::isPositiveAndBelow (parameter, parameterMirror->capacity))
        parameterMirror->store (parameter, value);
    else if (! owner.shuttingDown.load()) owner.persistentStateDirty.store (true);
    if (controlLinks->observe (parameter, value, ! owner.ignoreHostedChanges.load() && ! owner.shuttingDown.load() && ! owner.applyingGroupPlugin, owner.applyingAutomation) && isMessageThread())
        owner.triggerAsyncUpdate();
    if (owner.noteHostedChange (id, parameter, gestures.load() > 0))
    {
        if (juce::isPositiveAndBelow (parameter, trackedParameters))
            changedControls[static_cast<size_t> (parameter / 64)].fetch_or (std::uint64_t { 1 } << (parameter % 64));
        else
            changedAllControls.store (true);
    }
}

void PluginHost::EffectChangeListener::audioProcessorChanged (juce::AudioProcessor*,
                                                             const ChangeDetails& details)
{
    if (details.parameterInfoChanged) groupLayoutDirty.store (true);
    if (details.latencyChanged)
    {
        // This notification runs after the native processor writes its own
        // latency. Cache it here rather than racing a UI getter with DSP.
        latency->store (juce::jmax (0, processor.getLatencySamples()), std::memory_order_release);
        owner.markLatencyDirty();
    }
    if (details.programChanged || details.nonParameterStateChanged || details.parameterInfoChanged)
    {
        if (isMessageThread() && parameterMirror->settlingStateCapture.load()) return;
        nativeStateChanged.store (true);
        // Background preset/sample notifications also invalidate private state,
        // even when they are intentionally excluded from parameter Undo.
        if (! owner.ignoreHostedChanges.load() && ! owner.shuttingDown.load())
            if (! isMessageThread() || ! owner.capturingState)
                owner.persistentStateDirty.store (true);
        if (owner.noteHostedChange (id, -1, gestures.load() > 0))
            changedAllControls.store (true);
    }
}

void PluginHost::EffectChangeListener::audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int parameter)
{
    owner.automationBank->gesture (id, parameter, true);
    if (! owner.ignoreHostedChanges.load())
    {
        ++gestures;
        ++owner.activeGestures;
    }
}

void PluginHost::EffectChangeListener::audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int parameter)
{
    owner.automationBank->gesture (id, parameter, false);
    int count = gestures.load();
    while (count > 0)
        if (gestures.compare_exchange_weak (count, count - 1))
        {
            --owner.activeGestures;
            owner.gestureEnded.store (true);
            break;
        }
}

void PluginHost::attachEffectListeners()
{
    // Message-thread ownership keeps plugin pointers stable here. Registering
    // a listener must not hold pluginLock across third-party callbacks.
    for (auto& effect : chain)
        if (effect.listener == nullptr)
        {
            effect.listener = std::make_unique<EffectChangeListener> (*this, *effect.plugin, effect.id, effect.savedState.parameters, effect.latency, effect.controlLinks);
            effect.groupValues.clear();
            if (groupPluginTracking.load())
                for (auto* parameter : effect.plugin->getParameters()) effect.groupValues.push_back (parameter->getValue());
        }
}

bool PluginHost::noteHostedChange (std::uint64_t id, int parameter, bool hasGesture)
{
    if (ignoreHostedChanges.load() || applyingAutomation)
        return false;
    auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    // Ungestured background notifications can be automation or modulation.
    // Never snapshot plugin state or acquire the chain lock on an audio thread.
    if (! hasGesture && (manager == nullptr || ! manager->isThisTheMessageThread()))
        return false;
    if (parameter < 0 && isMessageThread() && capturingState) return false;
    changedEffect.store (id);
    changedParameter.store (parameter);
    if (parameter < 0 && ! capturingState)
    {
        pendingOpaqueChange.store (true);
        persistentStateDirty.store (true);
        if (isMessageThread()) triggerAsyncUpdate(); // Background/audio notifications use the UI timer.
    }
    ++settingsRevision;
    return true;
}

bool PluginHost::isBusy() const
{
    if (shuttingDown.load())
        return true;
    const juce::ScopedLock lock (pendingStateLock);
    return isEditingChain() || replayingHistory || pasteOperation != nullptr
           || pendingPluginLoads != 0 || restoringState.isValid() || pendingRestoreState.isValid();
}

bool PluginHost::canUndo() const
{
    return ! isBusy() && ! consoleGestureActive && activeGestures.load() == 0
           && (history.canUndo() || pendingSettings || settingsRevision.load() != observedSettingsRevision);
}

bool PluginHost::canRedo() const
{
    return ! isBusy() && ! consoleGestureActive && activeGestures.load() == 0 && ! pendingSettings
           && settingsRevision.load() == observedSettingsRevision && history.canRedo();
}

juce::String PluginHost::getUndoDescription() const
{
    return pendingSettings || settingsRevision.load() != observedSettingsRevision
               ? pendingSettingsName() : juce::String (history.undoName());
}

juce::String PluginHost::getRedoDescription() const
{
    return juce::String (history.redoName());
}

std::size_t PluginHost::stateSize (const juce::ValueTree& state)
{
    juce::MemoryOutputStream stream;
    state.writeToStream (stream);
    return stream.getDataSize();
}

void PluginHost::resetHistory()
{
    auto state = createHistoryState();
    history.reset (state, stateSize (state));
    consoleHistory.clear();
    consoleGestureActive = false;
    observedSettingsRevision = settingsRevision.load();
    pendingSettings = false;
    gestureEnded.store (false);
    pendingOpaqueChange.store (false);
    confirmedOpaqueChange.store (false);
    for (auto& effect : chain)
        if (effect.listener != nullptr)
        {
            effect.listener->changedAllControls.store (false);
            for (auto& word : effect.listener->changedControls) word.store (0);
        }
    trimInactiveEffects();
    publishStateSnapshot();
}

void PluginHost::captureHistory (const juce::String& name)
{
    if (shuttingDown || ignoreHostedChanges.load() || restoringState.isValid() || replayingHistory)
        return;
    auto keepAlive = weak_from_this().lock();
    auto state = createHistoryState();
    const bool opaqueChange = pendingOpaqueChange.exchange (false);
    const bool privateStateChanged = confirmedOpaqueChange.exchange (false);
    auto comparison = history.current().createCopy();
    comparison.removeProperty ("historyConsoleAction", nullptr);
    for (int i = 0; i < comparison.getNumChildren(); ++i)
        comparison.getChild (i).removeProperty ("historyEditedParameterIds", nullptr);
    const bool controlsAction = name.startsWith ("Change ");
    bool controlsChanged = false;
    for (int i = 0; i < static_cast<int> (chain.size()); ++i)
    {
        auto item = state.getChild (i);
        const auto old = comparison.getChild (i);
        const auto* ids = item.getProperty ("historyParameterIds").getArray();
        const auto* values = item.getProperty ("historyParameters").getArray();
        const auto* oldIds = old.getProperty ("historyParameterIds").getArray();
        const auto* oldValues = old.getProperty ("historyParameters").getArray();
        juce::Array<juce::var> edited;
        auto* listener = chain[static_cast<size_t> (i)].listener.get();
        bool all = listener != nullptr && listener->changedAllControls.exchange (false);
        std::array<std::uint64_t, EffectChangeListener::trackedParameters / 64> bits {};
        if (listener != nullptr)
            for (size_t word = 0; word < bits.size(); ++word)
                bits[word] = listener->changedControls[word].exchange (0);
        if (controlsAction && ids != nullptr && values != nullptr && oldIds != nullptr && oldValues != nullptr)
            for (int p = 0; p < juce::jmin (ids->size(), values->size()); ++p)
            {
                const bool reported = all || (p < EffectChangeListener::trackedParameters
                    && (bits[static_cast<size_t> (p / 64)] & (std::uint64_t { 1 } << (p % 64))) != 0);
                if (! reported) continue;
                const auto previousIndex = oldIds->indexOf ((*ids)[p]);
                if (juce::isPositiveAndBelow (previousIndex, oldValues->size())
                    && std::abs (static_cast<float> ((*values)[p])
                               - static_cast<float> ((*oldValues)[previousIndex])) > 1.0e-7f)
                {
                    edited.add ((*ids)[p]);
                    controlsChanged = true;
                }
            }
        item.setProperty ("historyEditedParameterIds", juce::var (edited), nullptr);
    }
    // A control action records exactly the reported controls. Automation drift
    // on a different parameter must not become part of the next knob's undo.
    bool shouldRecord = controlsChanged;
    if (! controlsAction)
    {
        auto withoutActions = state.createCopy();
        for (int i = 0; i < withoutActions.getNumChildren(); ++i)
            withoutActions.getChild (i).removeProperty ("historyEditedParameterIds", nullptr);
        shouldRecord = ! withoutActions.isEquivalentTo (comparison);
    }
    if (shouldRecord)
    {
        history.record (state, name.toStdString(), stateSize (state));
        ++stateRevision;
    }
    else if (opaqueChange && privateStateChanged)
        ++stateRevision; // Only changed hidden sample/preset state dirties the project.
    publishStateSnapshot();
    observedSettingsRevision = settingsRevision.load();
    pendingSettings = false;
    gestureEnded.store (false);
    trimInactiveEffects();
}

juce::String PluginHost::pendingSettingsName() const
{
    const auto id = changedEffect.load();
    const auto parameterIndex = changedParameter.load();
    for (const auto& effect : chain)
        if (effect.id == id)
        {
            const auto& parameters = effect.plugin->getParameters();
            if (juce::isPositiveAndBelow (parameterIndex, parameters.size()))
                return "Change " + effect.plugin->getName() + ": " + parameters[parameterIndex]->getName (32);
            return "Change " + effect.plugin->getName() + " settings";
        }
    return "Change plugin settings";
}

void PluginHost::flushPendingSettings()
{
    if (shuttingDown.load())
        return;
    if (pendingSettings || settingsRevision.load() != observedSettingsRevision)
        captureHistory (pendingSettingsName());
}

void PluginHost::timerCallback()
{
    if (! shuttingDown.load()) ChannelRegistry::get().dispatchGroupAdditions();
    if (! shuttingDown.load() && automationBank->assigned.load() > 0 && automationBank->pendingValues.load() && ! isBusy())
    { ChainEditScope edit (*this); drainAutomationValues(); }
    drainControlLinks();
    if (shuttingDown || ignoreHostedChanges.load() || isBusy())
        return;
    drainGroupedParameters();
    for (auto& effect : chain)
        try { synchronizeReplicas (effect, false); } catch (...) {}
    refreshLatency();
    if (persistentStateDirty.load()) refreshStateSnapshot();
    if (shuttingDown.load() || isBusy()) return;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (! isScanning() && now - lastRegistryCheck >= 1000.0)
    {
        lastRegistryCheck = now;
        juce::String stamp;
        auto& cache = registryCache();
        { const juce::ScopedLock guard (cache.lock); cache.check (false); stamp = cache.stamp; }
        if (loadedRegistryStamp != stamp)
            reloadKnownPlugins();
    }
    const auto revision = settingsRevision.load();
    if (revision != observedSettingsRevision)
    {
        observedSettingsRevision = revision;
        pendingSettings = true;
        lastSettingsChange = now;
        sendChangeMessage();
    }
    const bool ended = gestureEnded.exchange (false);
    if (pendingSettings && activeGestures.load() == 0
        && (ended || now - lastSettingsChange >= 300.0))
    {
        flushPendingSettings();
        sendChangeMessage();
    }
}

bool PluginHost::beginConsoleGesture()
{
    if (isBusy() || consoleGestureActive) return false;
    flushPendingSettings();
    consoleGestureActive = true;
    sendChangeMessage();
    return true;
}

void PluginHost::finishConsoleGesture (ConsoleReplay replay, const juce::String& actionName)
{
    if (! consoleGestureActive) return; // A project replacement cancelled it.
    consoleGestureActive = false;
    if (! isBusy() && replay)
    {
        flushPendingSettings();
        auto state = createHistoryState();
        const auto id = ++nextConsoleAction;
        state.setProperty ("historyConsoleAction", static_cast<juce::int64> (id), nullptr);
        consoleHistory.emplace (id, std::move (replay));
        history.record (state, actionName.toStdString(), stateSize (state));
        // Output parameters already notify the DAW; this publishes the history
        // change without capturing another effect's private/native state.
        trimInactiveEffects();
        if (actionName != "Change output trim") ++stateRevision;
        publishStateSnapshot();
    }
    sendChangeMessage();
}

void PluginHost::undoAsync (LoadCallback callback)
{
    replayHistoryAsync (true, std::move (callback));
}

void PluginHost::redoAsync (LoadCallback callback)
{
    replayHistoryAsync (false, std::move (callback));
}

namespace
{
struct ScopedChainEdit
{
    explicit ScopedChainEdit (std::atomic<int>& value) : depth (value) { ++depth; }
    ~ScopedChainEdit() { --depth; }
    std::atomic<int>& depth;
};

juce::String parameterKey (juce::AudioProcessorParameter& parameter, int index)
{
    if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (&parameter))
        return "id:" + hosted->getParameterID();
    if (auto* identified = dynamic_cast<juce::AudioProcessorParameterWithID*> (&parameter))
        return "id:" + identified->paramID;
    return "index:" + juce::String (index) + ":" + parameter.getName (128);
}

std::uint64_t effectId (const juce::ValueTree& item)
{
    return static_cast<std::uint64_t> (static_cast<juce::int64> (item.getProperty ("historyId")));
}

juce::AudioProcessorParameter* findParameter (juce::AudioPluginInstance& plugin, const juce::String& key)
{
    const auto& parameters = plugin.getParameters();
    for (int i = 0; i < parameters.size(); ++i)
        if (parameterKey (*parameters[i], i) == key)
            return parameters[i];
    return nullptr;
}
}

juce::ValueTree PluginHost::createHistoryState() const
{
    // Only the message thread edits chain membership. Parameter getters are
    // designed for concurrent audio use. Never call third-party state getters
    // or hold the realtime chain lock while building history.
    auto state = auxiliaryState();
    state.setProperty ("masterBypassed", masterBypassed.load(), nullptr);
    for (const auto& effect : chain)
    {
        juce::ValueTree item ("EFFECT");
        item.setProperty ("alias", effect.alias, nullptr);
        item.setProperty ("instanceUid", effect.automationUid, nullptr);
        item.setProperty ("controlLinks", serialiseControlLinks (*effect.controlLinks), nullptr);
        item.setProperty ("historyId", static_cast<juce::int64> (effect.id), nullptr);
        item.setProperty ("bypassed", static_cast<bool> (effect.bypassed), nullptr);
        juce::Array<juce::var> values, ids;
        const auto& parameters = effect.plugin->getParameters();
        for (int i = 0; i < parameters.size(); ++i)
        {
            values.add (parameters[i]->getValue());
            ids.add (parameterKey (*parameters[i], i));
        }
        item.setProperty ("historyParameters", juce::var (values), nullptr);
        item.setProperty ("historyParameterIds", juce::var (ids), nullptr);
        state.addChild (item, -1, nullptr);
    }
    return state;
}

void PluginHost::disposeEffect (Effect& effect)
{
    // Listener teardown must precede processor teardown: it refers to the
    // processor. No native editor may still be owned by this inactive effect.
    disposeEditor (std::move (effect.retiredEditor), effect.diagnosticName);
    effect.listener.reset();
    if (effect.plugin != nullptr)
        effect.plugin->setPlayHead (nullptr);
    if (effect.plugin != nullptr && effect.isPrepared)
    {
        effect.isPrepared = false;
        DCCITrace::Scope releaseTrace (effect.plugin.get(), "deactivate", effect.diagnosticName);
        try { releaseEffectPlayback (effect); }
        catch (...) { juce::Logger::writeToLog ("DCCI: an effect rejected resource release."); }
    }
    effect.lanes.clear();
    if (effect.plugin != nullptr)
    {
        DCCITrace::Scope destroyTrace (effect.plugin.get(), "destroy processor", effect.diagnosticName);
        effect.plugin.reset();
    }
}

void PluginHost::disposeEditor (std::unique_ptr<juce::AudioProcessorEditor> editor, const juce::String& name)
{
    if (editor != nullptr)
    {
        DCCITrace::Scope editorTrace (editor->getAudioProcessor(), "close editor", name);
        editor->getAudioProcessor()->editorBeingDeleted (editor.get());
        editor.reset();
    }
}

void PluginHost::destroyInactiveEffects()
{
    for (auto& effect : inactiveEffects)
        disposeEffect (effect);
    inactiveEffects.clear();
}

void PluginHost::trimConsoleHistory()
{
    std::set<std::uint64_t> referenced;
    history.visitStates ([&] (const auto& state)
    {
        referenced.insert (static_cast<std::uint64_t> (static_cast<juce::int64> (state.getProperty ("historyConsoleAction", 0))));
    });
    std::erase_if (consoleHistory, [&] (const auto& item) { return referenced.count (item.first) == 0; });
}

void PluginHost::trimInactiveEffects()
{
    auto keepAlive = weak_from_this().lock();
    ChainEditScope edit (*this);
    for (auto& effect : inactiveEffects)
    {
        if (shuttingDown.load()) return;
        archiveInactiveEffect (effect);
    }
    for (;;)
    {
        std::set<std::uint64_t> referenced;
        history.visitStates ([&] (const auto& state)
        {
            for (int i = 0; i < state.getNumChildren(); ++i)
                referenced.insert (effectId (state.getChild (i)));
        });
        for (auto it = inactiveEffects.begin(); it != inactiveEffects.end();)
        {
            if (referenced.count (it->id) != 0) { ++it; continue; }
            disposeEffect (*it);
            it = inactiveEffects.erase (it);
        }
        std::size_t savedBytes = history.getRetainedBytes();
        for (const auto& effect : inactiveEffects)
        {
            savedBytes += stateSize (effect.savedState.nativeState);
            savedBytes += static_cast<std::size_t> (effect.savedState.parameterIds.joinIntoString ("\n").getNumBytesAsUTF8());
            if (effect.savedState.parameters) savedBytes += static_cast<std::size_t> (effect.savedState.parameters->capacity) * sizeof (std::atomic<std::uint64_t>);
        }
        if (savedBytes <= 64 * 1024 * 1024 || ! history.discardDistantAction()) break;
    }
    trimConsoleHistory();
}

void PluginHost::retireNativeEffect (Effect&& effect)
{
    // Listeners refer to this host. Detach them while the owner still exists,
    // rather than leaving a callback into it during queued native teardown.
    effect.listener.reset();
    for (auto& lane : effect.lanes) lane->latencyListener.reset();
    // Retirement owns native objects only until their queued disposal runs;
    // Undo owns an independent settings-only entry. Never hold native effects
    // indefinitely merely because an Undo checkpoint references their IDs.
    struct Retirement
    {
        Effect effect;
        ClosePhase phase = ClosePhase::editor;
        std::size_t lane = 0;
    };
    auto retirement = std::make_shared<Retirement>();
    retirement->effect = std::move (effect);
    retainModuleForDeferredCleanup();
    DeferredNativeCleanup::enqueue ([retirement]
    {
        auto& fx = retirement->effect;
        for (;;)
            switch (retirement->phase)
            {
                case ClosePhase::editor:
                    retirement->phase = ClosePhase::releaseCopies;
                    fx.listener.reset();
                    if (fx.plugin) fx.plugin->setPlayHead (nullptr);
                    if (fx.retiredEditor) { disposeEditor (std::move (fx.retiredEditor), fx.diagnosticName); return false; }
                    break;
                case ClosePhase::releaseCopies:
                    while (retirement->lane < fx.lanes.size())
                    {
                        auto& lane = fx.lanes[retirement->lane++]; lane->latencyListener.reset();
                        if (lane->plugin) lane->plugin->setPlayHead (nullptr);
                        if (lane->plugin && lane->prepared)
                        { lane->prepared = false; try { lane->plugin->releaseResources(); } catch (...) {} return false; }
                    }
                    retirement->phase = ClosePhase::releasePrimary; break;
                case ClosePhase::releasePrimary:
                    retirement->phase = ClosePhase::destroyCopies;
                    if (fx.plugin && fx.isPrepared)
                    { fx.isPrepared = false; try { fx.plugin->releaseResources(); } catch (...) {} return false; }
                    break;
                case ClosePhase::destroyCopies:
                    if (! fx.lanes.empty()) { fx.lanes.pop_back(); return false; }
                    retirement->phase = ClosePhase::destroyPrimary; break;
                case ClosePhase::destroyPrimary:
                    fx.plugin.reset(); return true;
            }
    });
}

void PluginHost::archiveInactiveEffect (Effect& effect)
{
    if (! effect.plugin) return;
    effect.listener.reset();
    auto saved = effect.savedState.nativeState.createCopy();
    if (! saved.isValid()) saved = juce::ValueTree ("EFFECT");
    if (const auto xml = effect.plugin->getPluginDescription().createXml()) saved.setProperty ("pluginDescription", xml->toString(), nullptr);
    {
        const juce::ScopedValueSetter<bool> capture (capturingState, true);
        try
        {
            juce::MemoryBlock data;
            DCCITrace::Scope trace (effect.plugin.get(), "archive removed settings", effect.diagnosticName);
            effect.plugin->getStateInformation (data);
            saved.setProperty ("pluginState", data.toBase64Encoding(), nullptr);
        }
        catch (...) { juce::Logger::writeToLog ("DCC-I: removed effect kept its last successfully saved private settings."); }
    }
    saved.setProperty ("controlLinks", serialiseControlLinks (*effect.controlLinks), nullptr);
    juce::StringArray ids;
    const auto& parameters = effect.plugin->getParameters();
    auto values = std::make_shared<ParameterMirror> (parameters.size());
    for (int i = 0; i < parameters.size(); ++i)
    { ids.add (parameterKey (*parameters[i], i)); values->store (i, parameters[i]->getValue()); }
    Effect archive;
    archive.id = effect.id; archive.alias = effect.alias; archive.automationUid = effect.automationUid; archive.bypassed = static_cast<bool> (effect.bypassed); archive.diagnosticName = effect.diagnosticName;
    archive.savedState = { saved, ids, values, static_cast<bool> (effect.bypassed) };
    retireNativeEffect (std::move (effect));
    effect = std::move (archive);
}

void PluginHost::reloadHistoryEffectsAsync (const juce::ValueTree& target, int next, LoadCallback callback)
{
    if (shuttingDown.load()) { callback (false, "Undo/Redo cancelled because this channel is unloading."); return; }
    while (next < target.getNumChildren())
    {
        const auto id = effectId (target.getChild (next));
        if (activeEffect (id)) { ++next; continue; }
        const auto found = std::find_if (inactiveEffects.begin(), inactiveEffects.end(), [id] (const auto& fx) { return fx.id == id; });
        if (found == inactiveEffects.end()) { callback (false, "This Undo step is no longer available."); return; }
        if (found->plugin) { ++next; continue; }
        const auto item = target.getChild (next).createCopy();
        const auto saved = found->savedState.nativeState.createCopy();
        juce::PluginDescription description;
        const auto xml = juce::parseXML (saved.getProperty ("pluginDescription").toString());
        if (! xml || ! description.loadFromXml (*xml)) { callback (false, "This Undo step has no saved plugin description."); return; }
        const auto generation = chainGeneration;
        juce::WeakReference<PluginHost> weak (this);
        createPluginInstanceAsync (description, currentSampleRate, currentBlockSize,
            [weak, target, next, item, saved, id, generation, callback = std::move (callback)]
            (std::unique_ptr<juce::AudioPluginInstance> plugin, const juce::String& loadError) mutable
            {
                auto* owner = weak.get();
                if (! owner) return;
                auto lifetime = owner->weak_from_this().lock();
                if (owner->shuttingDown.load() || owner->chainGeneration != generation)
                { callback (false, "Undo/Redo cancelled by a project change."); return; }
                if (! plugin) { callback (false, "Could not reload the removed plugin. " + loadError); return; }
                Effect restored;
                restored.plugin = std::move (plugin); restored.id = id; restored.diagnosticName = restored.plugin->getName();
                restored.bypassed = static_cast<bool> (item.getProperty ("bypassed"));
                try
                {
                    owner->configurePluginForPlayback (restored, owner->currentSampleRate, owner->currentBlockSize, ChannelFormats::layout (owner->currentFormat.load()));
                    juce::MemoryBlock data;
                    if (! data.fromBase64Encoding (saved.getProperty ("pluginState").toString())) throw std::runtime_error ("Invalid saved private settings");
                    if (data.getSize()) restored.plugin->setStateInformation (data.getData(), static_cast<int> (data.getSize()));
                    const auto* ids = item.getProperty ("historyParameterIds").getArray();
                    const auto* values = item.getProperty ("historyParameters").getArray();
                    if (ids && values)
                        for (int i = 0; i < juce::jmin (ids->size(), values->size()); ++i)
                            if (auto* control = findParameter (*restored.plugin, (*ids)[i].toString()))
                                control->setValueNotifyingHost (juce::jlimit (0.f, 1.f, static_cast<float> ((*values)[i])));
                    releaseEffectPlayback (restored); restored.isPrepared = false;
                    owner->configurePluginForPlayback (restored, owner->currentSampleRate, owner->currentBlockSize, ChannelFormats::layout (owner->currentFormat.load()));
                    if (! owner->prepared.load()) releaseEffectPlayback (restored);
                    owner->restoreControlLinks (restored, item);
                    owner->refreshEffectState (restored, nullptr, true);
                    restored.listener.reset();
                }
                catch (const std::exception& error)
                { retireNativeEffect (std::move (restored)); callback (false, "Could not restore a removed plugin: " + juce::String (error.what())); return; }
                catch (...)
                { retireNativeEffect (std::move (restored)); callback (false, "Could not restore a removed plugin."); return; }
                if (owner->shuttingDown.load() || owner->chainGeneration != generation)
                { retireNativeEffect (std::move (restored)); callback (false, "Undo/Redo cancelled by a project change."); return; }
                const auto found = std::find_if (owner->inactiveEffects.begin(), owner->inactiveEffects.end(), [id] (const auto& fx) { return fx.id == id; });
                if (found == owner->inactiveEffects.end())
                { retireNativeEffect (std::move (restored)); callback (false, "This Undo step is no longer available."); return; }
                *found = std::move (restored);
                juce::MessageManager::callAsync ([weak, target, next, callback = std::move (callback)] () mutable
                { if (auto* host = weak.get()) host->reloadHistoryEffectsAsync (target, next + 1, std::move (callback)); });
            });
        return;
    }
    callback (true, {});
}

bool PluginHost::restoreHistoryState (const juce::ValueTree& state, const juce::ValueTree& action,
                                      bool restoreParameters, juce::String& error)
{
    std::set<std::uint64_t> wanted;
    const auto findEffect = [this] (std::uint64_t id) -> Effect*
    {
        for (auto& effect : chain) if (effect.id == id) return &effect;
        for (auto& effect : inactiveEffects) if (effect.id == id) return &effect;
        return nullptr;
    };
    for (int i = 0; i < state.getNumChildren(); ++i)
    {
        const auto id = effectId (state.getChild (i));
        if (id == 0 || ! wanted.insert (id).second || findEffect (id) == nullptr || ! findEffect (id)->plugin)
        {
            error = "This Undo step is no longer available.";
            return false;
        }
    }

    if (restoreParameters)
    {
        struct ParameterChange
        {
            juce::AudioPluginInstance* plugin;
            juce::String key;
            float target, previous;
        };
        std::vector<ParameterChange> changes;
        const auto source = history.current();
        for (int i = 0; i < state.getNumChildren(); ++i)
        {
            const auto item = state.getChild (i);
            juce::ValueTree old;
            for (int j = 0; j < source.getNumChildren(); ++j)
                if (effectId (source.getChild (j)) == effectId (item)) { old = source.getChild (j); break; }
            const auto* ids = item.getProperty ("historyParameterIds").getArray();
            const auto* values = item.getProperty ("historyParameters").getArray();
            const auto* oldIds = old.getProperty ("historyParameterIds").getArray();
            const auto* oldValues = old.getProperty ("historyParameters").getArray();
            if (ids == nullptr || values == nullptr || oldIds == nullptr || oldValues == nullptr)
            {
                error = "This plugin changed its exposed controls. Use its own Undo for this change.";
                return false;
            }
            const juce::Array<juce::var>* edited = nullptr;
            for (int j = 0; j < action.getNumChildren(); ++j)
                if (effectId (action.getChild (j)) == effectId (item))
                { edited = action.getChild (j).getProperty ("historyEditedParameterIds").getArray(); break; }
            auto& plugin = *findEffect (effectId (item))->plugin;
            for (int p = 0; p < juce::jmin (ids->size(), values->size()); ++p)
            {
                const auto key = (*ids)[p].toString();
                if (edited == nullptr || ! edited->contains (juce::var (key))) continue;
                const auto oldIndex = oldIds->indexOf (juce::var (key));
                if (! juce::isPositiveAndBelow (oldIndex, oldValues->size())) continue;
                const float value = static_cast<float> ((*values)[p]);
                if (std::abs (value - static_cast<float> ((*oldValues)[oldIndex])) <= 1.0e-7f) continue;
                auto* parameter = findParameter (plugin, key);
                if (parameter == nullptr || ! std::isfinite (value) || value < 0.0f || value > 1.0f)
                {
                    error = "This plugin changed its exposed controls. Use its own Undo for this change.";
                    return false;
                }
                changes.push_back ({ &plugin, key, value, parameter->getValue() });
            }
        }
        std::size_t attempted = 0;
        const auto apply = [] (const ParameterChange& change, bool rollback)
        {
            // Resolve IDs afresh: a plugin may rebuild its controls when a mode
            // parameter changes. Do not retain parameter pointers across setters.
            auto* parameter = findParameter (*change.plugin, change.key);
            if (parameter == nullptr) throw std::runtime_error ("Parameter no longer exists");
            const float value = rollback ? change.previous : change.target;
            if (std::abs (parameter->getValue() - value) > 1.0e-7f)
                parameter->setValueNotifyingHost (value);
        };
        try
        {
            // Parameter setters are the normal real-time-safe control path.
            // Holding pluginLock here deadlocks reentrant editor/host callbacks
            // and makes the audio callback randomly pass the dry input through.
            for (const auto& change : changes) { ++attempted; apply (change, false); }
            for (auto& effect : chain) synchronizeReplicas (effect, false);
        }
        catch (...)
        {
            bool rollbackFailed = false;
            while (attempted != 0)
                try { apply (changes[--attempted], true); }
                catch (...) { rollbackFailed = true; }
            error = rollbackFailed ? "A plugin rejected the control change and rollback. Check its controls."
                                   : "A plugin rejected the control change. Its previous values were kept.";
            for (auto& effect : chain)
                try { synchronizeReplicas (effect, false); } catch (...) { rollbackFailed = true; }
            if (rollbackFailed) resetHistory();
            return false;
        }
        return true;
    }

    // Removed effects were reloaded privately before this commit. Unaffected
    // effects retain their processors, editors and playback state.
    double rate;
    int blockSize;
    int format;
    bool shouldPrepare;
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        rate = currentSampleRate; blockSize = currentBlockSize; format = currentFormat.load(); shouldPrepare = prepared;
    }
    for (auto& effect : inactiveEffects)
        if (wanted.count (effect.id) != 0)
        {
            if (effect.isPrepared && (! shouldPrepare || effect.plugin->getSampleRate() != rate
                                                     || effect.plugin->getBlockSize() != blockSize
                                                     || effect.playbackLayout != ChannelFormats::layout (format)))
            {
                effect.isPrepared = false;
                releaseEffectPlayback (effect);
            }
            if (shouldPrepare && ! effect.isPrepared)
            {
                configurePluginForPlayback (effect, rate, blockSize, ChannelFormats::layout (format));
            }
        }

    ScopedChainEdit edit (editingChainDepth);
    // Close only editors whose effect leaves the active chain. The audio swap
    // has not happened yet; their processors still exist throughout teardown.
    for (const auto& effect : chain)
        if (wanted.count (effect.id) == 0)
            editorListeners.call (&EditorLifecycleListener::hostedPluginWillChange, effect.id);
    std::vector<Effect> replacement;
    replacement.reserve (wanted.size());
    inactiveEffects.reserve (inactiveEffects.size() + chain.size());
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        if (rate != currentSampleRate || blockSize != currentBlockSize || shouldPrepare != prepared)
        {
            error = "Playback settings changed. Try Undo/Redo again.";
            sendChangeMessage();
            return false;
        }
        for (int i = 0; i < state.getNumChildren(); ++i)
        {
            const auto item = state.getChild (i);
            auto* effect = findEffect (effectId (item));
            effect->alias = item.getProperty ("alias", effect->alias).toString();
            effect->automationUid = item.getProperty ("instanceUid", effect->automationUid).toString();
            effect->bypassed = static_cast<bool> (item.getProperty ("bypassed"));
            replacement.push_back (std::move (*effect));
            effect->id = 0;
        }
        for (auto& effect : chain)
            if (effect.plugin != nullptr)
                inactiveEffects.push_back (std::move (effect));
        chain.swap (replacement);
    }
    // Move-from effects must be pruned before listeners are reattached. Only
    // moves/allocation and membership changes run inside the short audio lock.
    inactiveEffects.erase (std::remove_if (inactiveEffects.begin(), inactiveEffects.end(),
                                          [] (const auto& effect) { return effect.id == 0; }),
                           inactiveEffects.end());
    for (auto& effect : inactiveEffects) effect.listener.reset();
    attachEffectListeners();
    return true;
}

void PluginHost::replayHistoryAsync (bool undo, LoadCallback callback)
{
    if (isBusy() || consoleGestureActive || activeGestures.load() != 0)
    {
        if (callback)
            callback (false, "Wait for this channel's current operation to finish.");
        return;
    }
    flushPendingSettings();
    if (undo ? ! history.canUndo() : ! history.canRedo())
    {
        sendChangeMessage();
        if (callback)
            callback (false, undo ? "Nothing to undo." : "Nothing to redo.");
        return;
    }

    const auto target = undo ? history.undoTarget() : history.redoTarget();
    const auto action = undo ? history.current() : target;
    replayingHistory = true;
    ignoreHostedChanges.store (true);
    sendChangeMessage();
    juce::WeakReference<PluginHost> weakThis (this);
    auto complete = [weakThis, undo, callback = std::move (callback)] (bool ok, const juce::String& error)
    {
        auto* owner = weakThis.get();
        if (owner == nullptr)
            return;
        if (owner->shuttingDown.load())
        {
            owner->replayingHistory = false;
            owner->triggerAsyncUpdate();
            return;
        }
        if (ok)
        {
            if (undo) owner->history.completeUndo();
            else      owner->history.completeRedo();
            ++owner->stateRevision;
        }
        owner->replayingHistory = false;
        owner->ignoreHostedChanges.store (owner->restoringState.isValid() || owner->shuttingDown);
        owner->observedSettingsRevision = owner->settingsRevision.load();
        owner->pendingSettings = false;
        owner->gestureEnded.store (false);
        owner->pendingOpaqueChange.store (false);
        owner->trimInactiveEffects();
        owner->markLatencyDirty();
        owner->refreshLatency();
        owner->startTimerHz (owner->chain.empty() ? 10 : 30);
        owner->publishStateSnapshot();
        owner->triggerAsyncUpdate();
        owner->sendChangeMessage();
        if (callback)
            callback (ok, error);
    };
    const auto name = undo ? history.undoName() : history.redoName();
    const bool restoreMasterBypass = name == "Master bypass on" || name == "Master bypass off";
    const bool restoreParameters = name != "Bypass effect" && name != "Enable effect"
                                   && name != "Move effect" && name != "Add effect"
                                   && name != "Remove effect" && name != "Clear effects"
                                   && name != "Paste replace effects" && name != "Paste plugin settings";
    // Unwind the button/key dispatch before closing a hosted editor. Keep a
    // shared host alive if a native setter pumps a nested message loop.
    const auto generation = chainGeneration;
    const auto consoleAction = static_cast<std::uint64_t> (static_cast<juce::int64> (action.getProperty ("historyConsoleAction", 0)));
    juce::MessageManager::callAsync ([weakThis, target, action, generation, restoreParameters, restoreMasterBypass, consoleAction, undo,
                                    complete = std::move (complete)]
    {
        auto* owner = weakThis.get();
        if (owner == nullptr) return;
        auto keepAlive = owner->weak_from_this().lock();
        if (owner->shuttingDown.load())
        {
            complete (false, "Undo/Redo cancelled because this channel is unloading.");
            return;
        }
        if (generation != owner->chainGeneration || owner->restoringState.isValid())
        {
            complete (false, "Undo/Redo cancelled by a project change.");
            return;
        }
        juce::String error;
        bool ok = false;
        try
        {
            // A master-switch action does not replay third-party controls,
            // swap the chain or touch native resources, even during playback.
            if (consoleAction != 0)
            {
                const auto found = owner->consoleHistory.find (consoleAction);
                if (found != owner->consoleHistory.end())
                {
                    auto replay = found->second; // A host callback may reset the history reentrantly.
                    ok = replay (undo, error);
                }
                else error = "This fader edit is no longer available.";
            }
            else if (restoreMasterBypass)
            {
                owner->masterBypassed.store (static_cast<bool> (target.getProperty ("masterBypassed", false)));
                ok = true;
            }
            else
            {
                auto finish = [weakThis, target, action, restoreParameters, generation, complete = std::move (complete)] (bool loaded, const juce::String& loadError) mutable
                {
                    auto* host = weakThis.get();
                    if (! host) return;
                    juce::String replayError = loadError;
                    bool restored = false;
                    if (loaded && ! host->shuttingDown.load() && host->chainGeneration == generation)
                        try
                        {
                            restored = host->restoreHistoryState (target, action, restoreParameters, replayError);
                            if (restored)
                            {
                                host->restoreAuxiliaryState (target);
                                for (int i = 0; i < target.getNumChildren(); ++i)
                                    if (auto* effect = host->activeEffect (effectId (target.getChild (i))))
                                        host->restoreControlLinks (*effect, target.getChild (i));
                                host->resetGroupedParameters();
                            }
                        }
                        catch (...) { replayError = "The hosted plugin rejected Undo/Redo."; }
                    complete (restored, replayError);
                };
                owner->reloadHistoryEffectsAsync (target, 0, std::move (finish));
                return;
            }
        }
        catch (...) { error = "The hosted plugin rejected Undo/Redo."; }
        complete (ok, error);
    });
}


juce::ValueTree PluginHost::createParameterSnapshot() const
{
    juce::ValueTree result ("PARAMETERS");
    if (isBusy() || shuttingDown.load()) return result;
    // Chain metadata is message-thread-owned. Parameter getters are the
    // plugin format's normal atomically-readable host control interface.
    result.copyPropertiesFrom (auxiliaryState(), nullptr);
    result.setProperty ("masterBypassed", masterBypassed.load(), nullptr);
    for (const auto& effect : chain)
    {
        juce::ValueTree item ("EFFECT");
        item.setProperty ("name", effect.plugin->getName(), nullptr);
        item.setProperty ("alias", effect.alias, nullptr);
        item.setProperty ("instanceUid", effect.automationUid, nullptr);
        item.setProperty ("controlLinks", serialiseControlLinks (*effect.controlLinks), nullptr);
        item.setProperty ("bypassed", static_cast<bool> (effect.bypassed), nullptr);
        juce::Array<juce::var> values;
        for (const auto* parameter : effect.plugin->getParameters()) values.add (parameter->getValue());
        item.setProperty ("values", juce::var (values), nullptr);
        result.addChild (item, -1, nullptr);
    }
    return result;
}

void PluginHost::applyParameterSnapshot (const juce::ValueTree& state, bool recordEdit)
{
    const juce::ScopedValueSetter<bool> remoteGroup (recordingRemoteGroupEdit, recordEdit);
    if (isBusy() || ! state.hasType ("PARAMETERS") || state.getNumChildren() != getNumPlugins()) return;
    for (int i = 0; i < getNumPlugins(); ++i)
        if (state.getChild (i).getProperty ("name").toString() != chain[static_cast<std::size_t> (i)].plugin->getName()) return;
    ignoreHostedChanges.store (true);
    std::vector<std::pair<std::uint64_t, int>> changes;
    bool bypassChanged = false, featureChanged = false;
    if (state.hasProperty ("preSpace"))
    {
        const auto before = auxiliaryState();
        restoreAuxiliaryState (state);
        featureChanged = ! before.isEquivalentTo (auxiliaryState());
    }
    for (int i = 0; i < getNumPlugins(); ++i)
    {
        auto& effect = chain[static_cast<std::size_t> (i)];
        if (state.getChild (i).hasProperty ("instanceUid") && effect.automationUid != state.getChild (i).getProperty ("instanceUid").toString())
        { effect.automationUid = state.getChild (i).getProperty ("instanceUid").toString(); featureChanged = true; }
        if (state.getChild (i).hasProperty ("alias") && effect.alias != state.getChild (i).getProperty ("alias").toString())
        { effect.alias = state.getChild (i).getProperty ("alias").toString(); featureChanged = true; }
        if (state.getChild (i).hasProperty ("controlLinks") && state.getChild (i).getProperty ("controlLinks").toString() != serialiseControlLinks (*effect.controlLinks))
        { restoreControlLinks (effect, state.getChild (i)); featureChanged = true; }
        const auto* values = state.getChild (i).getProperty ("values").getArray();
        if (values == nullptr) continue;
        const auto& parameters = effect.plugin->getParameters();
        for (int p = 0; p < juce::jmin (values->size(), parameters.size()); ++p)
        {
            const auto value = juce::jlimit (0.0f, 1.0f, static_cast<float> ((*values)[p]));
            if (std::abs (parameters[p]->getValue() - value) > 1.0e-6f)
            { parameters[p]->setValueNotifyingHost (value); changes.emplace_back (effect.id, p); }
        }
        const bool bypass = static_cast<bool> (state.getChild (i).getProperty ("bypassed", false));
        bypassChanged = bypassChanged || effect.bypassed != bypass; effect.bypassed = bypass;
    }
    const bool master = static_cast<bool> (state.getProperty ("masterBypassed", false));
    bypassChanged = bypassChanged || masterBypassed.load() != master; masterBypassed.store (master);
    if (bypassChanged) { markLatencyDirty(); refreshLatency(); }
    ignoreHostedChanges.store (false);
    if (recordEdit)
    {
        for (const auto& [id, p] : changes)
        {
            noteHostedChange (id, p, false);
            for (auto& effect : chain) if (effect.id == id && effect.listener)
            {
                if (groupPluginTracking.load() && ! applyingGroupPlugin) { effect.listener->groupManual.store (true); effect.listener->groupDirty.store (true); }
                if (p < EffectChangeListener::trackedParameters)
                    effect.listener->changedControls[static_cast<std::size_t> (p / 64)].fetch_or (std::uint64_t { 1 } << (p % 64));
                else effect.listener->changedAllControls.store (true);
            }
        }
        // Existing 300 ms quiet interval coalesces remote knob drags. Bypass
        // is a discrete action and commits immediately for project saving.
        if (bypassChanged || featureChanged) captureHistory (featureChanged ? "Remote feature edit" : "Remote bypass change");
    }
    if (featureChanged && ! recordEdit) publishStateSnapshot();
    sendChangeMessage();
}

void PluginHost::synchroniseRemoteState (const juce::ValueTree& state, LoadCallback callback)
{
    if (isBusy() || ! state.hasType ("DCCI_HOST"))
    { if (callback) callback (false, "Channel is busy; retry the edit."); return; }
    bool same = state.getNumChildren() == getNumPlugins();
    for (int i = 0; same && i < getNumPlugins(); ++i)
    {
        const auto xml = chain[static_cast<std::size_t> (i)].plugin->getPluginDescription().createXml();
        same = xml != nullptr && xml->toString() == state.getChild (i).getProperty ("pluginDescription").toString();
    }
    if (! same) { replaceEffectsAsync (state, std::move (callback), true); return; }
    // Built-in/UI edits must not suspend audio or reapply native presets.
    // Only take this path when both the opaque native blobs and the exposed
    // controls are unchanged; private preset changes still use the full path.
    const auto current = copyStateSnapshot();
    bool nativeUnchanged = true;
    for (int i = 0; nativeUnchanged && i < getNumPlugins(); ++i)
        for (const auto* key : { "pluginState", "snapshotParameterIds", "snapshotParameters" })
            nativeUnchanged = nativeUnchanged && current.getChild (i).getProperty (key) == state.getChild (i).getProperty (key);
    if (nativeUnchanged)
    {
        auto controls = createParameterSnapshot();
        controls.copyPropertiesFrom (state, nullptr);
        for (int i = 0; i < getNumPlugins(); ++i)
        {
            const auto item = state.getChild (i); auto target = controls.getChild (i);
            target.setProperty ("bypassed", item.getProperty ("bypassed", false), nullptr);
            if (item.hasProperty ("instanceUid")) target.setProperty ("instanceUid", item.getProperty ("instanceUid"), nullptr);
            if (item.hasProperty ("alias")) target.setProperty ("alias", item.getProperty ("alias"), nullptr);
            if (item.hasProperty ("controlLinks")) target.setProperty ("controlLinks", item.getProperty ("controlLinks"), nullptr);
        }
        applyParameterSnapshot (controls, true);
        if (callback) callback (true, {});
        return;
    }
    auto keepAlive = weak_from_this().lock();
    ChainEditScope edit (*this);
    const bool shouldPrepare = prepared.load();
    const auto generation = playbackGeneration.load();
    {
        const juce::SpinLock::ScopedTryLockType lock (pluginLock);
        if (! lock.isLocked())
        {
            juce::WeakReference<PluginHost> weak (this);
            juce::Timer::callAfterDelay (10, [weak, saved = state.createCopy(), cb = std::move (callback)]() mutable
            { if (auto* host = weak.get()) host->synchroniseRemoteState (saved, std::move (cb)); else if (cb) cb (false, "Channel closed."); });
            return;
        }
        // Drain the current audio block, then make native state calls without
        // holding the audio lock. The processor and editor identities stay alive.
        prepared.store (false);
    }
    ignoreHostedChanges.store (true);
    juce::String error;
    try
    {
        for (int i = 0; i < getNumPlugins(); ++i)
        {
            auto& effect = chain[static_cast<std::size_t> (i)];
            const auto item = state.getChild (i);
            const auto previousLayout = effect.plugin->getBusesLayout();
            juce::MemoryBlock data;
            const auto encoded = item.getProperty ("pluginState").toString();
            if (encoded.isNotEmpty() && ! data.fromBase64Encoding (encoded)) throw std::runtime_error ("Invalid remote effect state.");
            if (data.getSize() > 0)
                effect.plugin->setStateInformation (data.getData(), static_cast<int> (data.getSize()));
            restoreParameterSnapshot (*effect.plugin, item);
            restoreControlLinks (effect, item);
            if (effect.plugin->getBusesLayout() != previousLayout)
            {
                if (effect.isPrepared) releaseEffectPlayback (effect);
                effect.isPrepared = false;
                if (shouldPrepare) configurePluginForPlayback (effect, currentSampleRate, currentBlockSize, ChannelFormats::layout (currentFormat.load()));
                else { configurePluginForPlayback (effect, currentSampleRate, currentBlockSize, ChannelFormats::layout (currentFormat.load())); releaseEffectPlayback (effect); }
            }
            effect.bypassed = static_cast<bool> (item.getProperty ("bypassed", false));
            refreshEffectState (effect, nullptr, true);
        }
        masterBypassed.store (static_cast<bool> (state.getProperty ("masterBypassed", false)));
        if (state.hasProperty ("preSpace")) restoreAuxiliaryState (state);
    }
    catch (const std::exception& e) { error = "Could not apply remote state: " + juce::String (e.what()); }
    catch (...) { error = "The hosted plugin rejected remote state."; }
    ignoreHostedChanges.store (false);
    prepared.store (shouldPrepare && generation == playbackGeneration.load() && ! shuttingDown.load());
    if (error.isNotEmpty()) { if (callback) callback (false, error); return; }
    captureHistory ("Remote console edit");
    ++stateRevision;
    sendChangeMessage();
    if (callback) callback (true, {});
}

DCCICpu::Snapshot PluginHost::getPluginCpu (std::uint64_t id) const
{
    const auto* effect = activeEffect (id);
    if (! effect || effect->bypassed || masterBypassed.load() || effect->playbackUnavailable->load()) return {};
    if (mirrorCpuAvailable.load())
    {
        const auto found = mirrorCpu.find (effect->automationUid);
        return found != mirrorCpu.end() ? found->second : DCCICpu::Snapshot {};
    }
    return effect->cpu->read (juce::Time::getMillisecondCounterHiRes());
}
juce::ValueTree PluginHost::createCpuTelemetry() const
{
    juce::ValueTree result ("CPU");
    for (const auto& effect : chain)
    {
        const auto value = getPluginCpu (effect.id); juce::ValueTree item ("INSTANCE");
        item.setProperty ("uid", effect.automationUid, nullptr); item.setProperty ("current", value.current, nullptr);
        item.setProperty ("average", value.average, nullptr); item.setProperty ("peak", value.peak, nullptr);
        item.setProperty ("active", value.active, nullptr); result.addChild (item, -1, nullptr);
    }
    return result;
}
void PluginHost::setMirrorCpuTelemetry (const juce::ValueTree& data)
{
    mirrorCpuAvailable.store (true); mirrorCpu.clear();
    for (const auto& item : data)
    {
        DCCICpu::Snapshot value;
        const auto finite = [&] (const char* key) { const auto n = static_cast<double> (item.getProperty (key)); return std::isfinite (n) ? juce::jmax (0.0, n) : 0.0; };
        value.current = finite ("current"); value.average = finite ("average"); value.peak = finite ("peak");
        value.active = static_cast<bool> (item.getProperty ("active")); mirrorCpu[item.getProperty ("uid").toString()] = value;
    }
}

bool PluginHost::isPluginFolded (std::uint64_t id) const
{
    const auto* effect = activeEffect (id); return effect && foldedPluginUids.contains (effect->automationUid);
}
void PluginHost::setPluginFolded (std::uint64_t id, bool folded)
{
    if (const auto* effect = activeEffect (id))
    {
        const bool changed = folded ? foldedPluginUids.insert (effect->automationUid).second : foldedPluginUids.erase (effect->automationUid) != 0;
        if (changed) sendChangeMessage();
    }
}
void PluginHost::setAllPluginsFolded (bool folded)
{
    bool changed = false;
    for (const auto& effect : chain)
        changed |= folded ? foldedPluginUids.insert (effect.automationUid).second : foldedPluginUids.erase (effect.automationUid) != 0;
    if (changed) sendChangeMessage();
}
