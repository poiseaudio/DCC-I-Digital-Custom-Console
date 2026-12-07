#include "ConsoleLinkService.h"
#include "PluginRegistry.h"
#include <algorithm>

namespace
{
bool writeAtomic (const juce::File& file, const juce::ValueTree& value)
{
    // Binary ValueTrees preserve parameter arrays; XML attributes cannot.
    juce::MemoryOutputStream stream;
    value.writeToStream (stream);
    juce::TemporaryFile temporary (file);
    return temporary.getFile().replaceWithData (stream.getData(), stream.getDataSize())
        && temporary.overwriteTargetFileWithTemporary();
}
juce::ValueTree readTree (const juce::File& file)
{
    if (file.getSize() > 64 * 1024 * 1024) return {};
    juce::FileInputStream stream (file);
    return stream.openedOk() ? juce::ValueTree::readFromStream (stream) : juce::ValueTree {};
}
void prop (juce::ValueTree& tree, const char* name, const juce::var& value) { tree.setProperty (name, value, nullptr); }
void trace (const juce::String& message)
{
   #if DCCI_TEST_FILES
    if (std::getenv ("DCCI_LINK_TRACE") != nullptr) juce::Logger::writeToLog (message);
   #else
    juce::ignoreUnused (message);
   #endif
}
}

std::shared_ptr<ConsoleLinkService> ConsoleLinkService::acquire (bool standalone)
{
    static std::weak_ptr<ConsoleLinkService> current;
    if (auto service = current.lock()) return service;
    auto service = std::shared_ptr<ConsoleLinkService> (new ConsoleLinkService (standalone));
    current = service;
    service->startTimerHz (10);
    return service;
}

juce::File ConsoleLinkService::rootDirectory()
{
    return DCCIFiles::supportDirectory().getChildFile ("ConsoleLink");
}

ConsoleLinkService::ConsoleLinkService (bool isStandalone) : standalone (isStandalone)
{
    directory = rootDirectory().getChildFile (sessionId);
    if (! directory.createDirectory()) statusText = "Cannot create local connection folder";
    else statusText = standalone ? "Looking for DCC-I channels" : "DAW channels available to DCC-I app";
}

ConsoleLinkService::~ConsoleLinkService()
{
    stopTimer();
    dropRemotes();
    directory.deleteRecursively();
}

void ConsoleLinkService::setConnected (bool on)
{
    connected = on;
    if (! on) { dropRemotes(); statusText = "Standalone audio mode"; }
}

void ConsoleLinkService::watch (std::uint64_t id, bool force)
{
    for (auto& [identity, remote] : remotes)
    {
        juce::ignoreUnused (identity);
        if (remote.watched && remote.id != id)
        {
            remote.watched = false;
            remote.unviewedSince = juce::Time::getMillisecondCounterHiRes();
            if (remote.preview) { remote.preview->stop(); remote.retiringPreviews.push_back (remote.preview); }
            remote.preview.reset();
            remote.previewFile.clear();
            if (const auto channel = ChannelRegistry::get().find (remote.id))
            { juce::ValueTree command ("COMMAND"); prop (command, "action", "unwatch"); send (*channel, command); }
        }
    }
    if (const auto channel = ChannelRegistry::get().find (id); channel && channel->remote)
    {
        const auto identity = channel->endpoint + ":" + channel->remoteKey;
        if (auto it = remotes.find (identity); it != remotes.end())
        {
            if (it->second.watched && ! force) return;
            it->second.watched = true;
            it->second.unviewedSince = 0;
            juce::ValueTree command ("COMMAND"); prop (command, "action", "watch");
            prop (command, "analyzers", preferences->liveAnalyzers());
            prop (command, "cpuMeters", it->second.host->isCpuMeterRequested());
            send (*channel, command);
        }
    }
}

void ConsoleLinkService::send (const ChannelRegistry::Channel& channel, const juce::ValueTree& value)
{
    // Endpoint paths originate exclusively from immediate children of our
    // private per-user runtime directory. Never accept a path from a command.
    const auto endpoint = juce::File (channel.endpoint);
    if (endpoint.getParentDirectory() != rootDirectory() || ! endpoint.isDirectory()) return;
    auto command = value.createCopy();
    prop (command, "channel", channel.remoteKey);
    prop (command, "client", sessionId);
    prop (command, "created", juce::Time::currentTimeMillis());
    const auto serial = juce::String (static_cast<juce::int64> (++commandSerial)).paddedLeft ('0', 20);
    trace ("Send " + command.getProperty ("action").toString() + " channel " + channel.remoteKey);
    writeAtomic (endpoint.getChildFile ("command-" + command.getProperty ("created").toString() + "-" + serial + "-" + sessionId + ".bin"), command);
}

void ConsoleLinkService::timerCallback()
{
    if (standalone && lastAnalyzers != preferences->liveAnalyzers())
    {
        lastAnalyzers = preferences->liveAnalyzers();
        for (auto& [key, remote] : remotes)
        {
            juce::ignoreUnused (key);
            if (! remote.watched) continue;
            if (! lastAnalyzers && remote.preview) { remote.preview->stop(); remote.preview.reset(); remote.previewFile.clear(); }
            watch (remote.id, true);
        }
    }
    if (standalone)
    {
        if (connected)
        {
            juce::ValueTree beacon ("DCCI_CONTROLLER"); prop (beacon, "heartbeat", juce::Time::currentTimeMillis());
            if (++idleTicks % 5 == 0) writeAtomic (directory.getChildFile ("controller.bin"), beacon);
            discover();
        }
        for (auto& [identity, remote] : remotes)
        {
            juce::ignoreUnused (identity);
            if (const auto channel = ChannelRegistry::get().find (remote.id))
            {
                if (channel->manualName != remote.manualName || channel->order != remote.order || channel->manualOrder != remote.manualOrder)
                {
                    juce::ValueTree command ("COMMAND"); prop (command, "action", "metadata");
                    prop (command, "manualName", channel->manualName); prop (command, "order", channel->order); prop (command, "manualOrder", channel->manualOrder);
                    send (*channel, command); remote.manualName = channel->manualName; remote.order = channel->order; remote.manualOrder = channel->manualOrder;
                    remote.metadataEditUntil = juce::Time::getMillisecondCounterHiRes() + 1800;
                }
                if (channel->group != remote.group || channel->linkMask != remote.links
                    || channel->groupLinkBypassed != remote.groupLinkBypassed)
                {
                    juce::ValueTree command ("COMMAND"); prop (command, "action", "group");
                    prop (command, "group", channel->group); prop (command, "links", static_cast<int> (channel->linkMask));
                    prop (command, "groupLinkBypassed", channel->groupLinkBypassed);
                    send (*channel, command); remote.group = channel->group; remote.links = channel->linkMask;
                    remote.groupLinkBypassed = channel->groupLinkBypassed;
                    remote.groupEditUntil = juce::Time::getMillisecondCounterHiRes() + 1800;
                }
                if (remote.host->isBusy()) continue;
                if (remote.syncing)
                {
                    if (! remote.syncFinished) continue;
                    remote.syncing = false;
                    // The ready callback already captured this baseline before
                    // enabling editing. Do not discard an immediate user edit.
                    continue;
                }
                if (! remote.loaded) continue;
                const auto parameters = remote.host->createParameterSnapshot();
                if (remote.lastParameters.isValid() && ! parameters.isEquivalentTo (remote.lastParameters))
                {
                    juce::ValueTree command ("COMMAND"); prop (command, "action", "parameters");
                    command.addChild (parameters.createCopy(), -1, nullptr);
                    send (*channel, command);
                    remote.localEditUntil = juce::Time::getMillisecondCounterHiRes() + 450;
                }
                remote.lastParameters = parameters;
                if (remote.host->getStateRevision() != remote.lastLocalRevision)
                {
                    juce::ValueTree command ("COMMAND"); prop (command, "action", "state");
                    command.addChild (remote.host->createState(), -1, nullptr);
                    if (auto edits = remote.host->takeRemoteGroupEdits(); edits.isValid())
                        command.addChild (edits, -1, nullptr);
                    send (*channel, command);
                    remote.lastLocalRevision = remote.host->getStateRevision();
                    remote.localEditUntil = juce::Time::getMillisecondCounterHiRes() + 600;
                }
                // Native UI mirrors are only needed while a chain is viewed.
                // Flush outgoing edits first, then unload unviewed copies after
                // a short grace period. Preserve every currently owned editor.
                std::erase_if (remote.retiringPreviews, [] (const auto& preview) { return preview->isIdle(); });
                const auto now = juce::Time::getMillisecondCounterHiRes();
                if (! remote.watched && ! remote.host->hasEditorView() && remote.retiringPreviews.empty()
                    && remote.unviewedSince > 0 && now - remote.unviewedSince > 2000 && now > remote.localEditUntil
                    && remote.host->unloadUnviewedMirror())
                {
                    remote.loaded = false; remote.stateVersion = 0; remote.lastParameters = {};
                    remote.controls->remoteReady.store (false);
                }
            }
        }
    }
    else
    {
        receiveCommands();
        if (idleTicks % 10 == 0)
        {
            bool live = false;
            for (const auto& candidate : rootDirectory().findChildFiles (juce::File::findDirectories, false))
            {
                const auto beacon = readTree (candidate.getChildFile ("controller.bin"));
                if (beacon.hasType ("DCCI_CONTROLLER") && juce::Time::currentTimeMillis() - static_cast<juce::int64> (beacon.getProperty ("heartbeat", 0)) < 3000) { live = true; break; }
            }
            if (! live)
            {
                watchedChannels.clear(); watchOwners.clear();
                for (const auto& channel : ChannelRegistry::get().all()) if (! channel.remote)
                {
                    if (auto h = ChannelRegistry::get().findHost (channel.id, channel.bank)) h->setRemoteCpuRequested (false);
                    if (remoteLoudness.contains (channel.id)) if (auto c = ChannelRegistry::get().controls (channel.id)) c->loudness.setOnline (false);
                }
                remoteLoudness.clear();
                for (const auto& channel : ChannelRegistry::get().all())
                    if (! channel.remote) if (auto c = ChannelRegistry::get().controls (channel.id)) c->previewAudio.stop();
            }
        }
    }
    for (const auto& channel : ChannelRegistry::get().all())
        if (! channel.remote) if (auto controls = ChannelRegistry::get().controls (channel.id)) controls->tickMeters();
    // Only publish active DAW sessions. With no app attached the snapshot is
    // one small metadata file per second, independent of the audio callback.
    if (! standalone && (++idleTicks % 10 == 0 || ! watchedChannels.empty())) publish();
}

void ConsoleLinkService::publish()
{
    juce::ValueTree snapshot ("DCCI_SESSION");
    prop (snapshot, "protocol", 1); prop (snapshot, "heartbeat", juce::Time::currentTimeMillis());
    const auto now = juce::Time::getMillisecondCounterHiRes();
    for (const auto& channel : ChannelRegistry::get().all())
    {
        if (channel.remote) continue;
        auto controls = ChannelRegistry::get().controls (channel.id);
        auto host = ChannelRegistry::get().findHost (channel.id, channel.bank);
        if (! controls || ! host) continue;
        juce::ValueTree item ("CHANNEL");
        prop (item, "key", juce::String (static_cast<juce::int64> (channel.id)));
        prop (item, "name", channel.name); prop (item, "bank", channel.bank); prop (item, "order", channel.order);
        prop (item, "hostName", channel.hostName); prop (item, "manualName", channel.manualName);
        prop (item, "index", static_cast<juce::int64> (channel.hostIndex.value_or (0)));
        prop (item, "namespace", static_cast<juce::int64> (channel.hostNamespaceOrder.value_or (0)));
        prop (item, "manualOrder", channel.manualOrder);
        prop (item, "group", channel.group); prop (item, "links", static_cast<int> (channel.linkMask));
        prop (item, "groupLinkBypassed", channel.groupLinkBypassed);
        prop (item, "output", controls->outputDb.load()); prop (item, "pan", controls->pan.load());
        prop (item, "solo", controls->solo.load()); prop (item, "mute", controls->mute.load()); prop (item, "linked", controls->linked.load());
        prop (item, "bridge", controls->bridgeAvailable.load()); prop (item, "dawDb", controls->dawDb.load());
        prop (item, "nativeFader", controls->nativeFader.load()); prop (item, "dawFaderPosition", controls->dawFaderPosition.load());
        prop (item, "dawDefaultPosition", controls->dawDefaultPosition.load()); prop (item, "dawCapabilities", static_cast<int> (controls->dawCapabilities.load()));
        prop (item, "bridgeStatus", controls->bridgeStatus);
        prop (item, "channelFormat", controls->channelFormat.load());
        prop (item, "previewFile", controls->previewAudio.fileName);
        prop (item, "previewClient", controls->previewAudio.ownerClient);
        prop (item, "sampleRate", controls->sourceSampleRate.load());
        prop (item, "deesserReduction", host->getDeesserReduction());
        item.addChild (host->createCpuTelemetry(), -1, nullptr);
        const auto loudness = controls->loudness.read();
        juce::ValueTree lm ("LOUDNESS");
        prop (lm, "active", loudness.active); prop (lm, "momentary", loudness.momentary);
        prop (lm, "shortTerm", loudness.shortTerm); prop (lm, "integrated", loudness.integrated);
        prop (lm, "range", loudness.range); prop (lm, "rangeReady", loudness.rangeReady);
        prop (lm, "rms", loudness.rms); prop (lm, "samplePeak", loudness.samplePeak);
        prop (lm, "truePeak", loudness.truePeak); prop (lm, "seconds", loudness.seconds);
        item.addChild (lm, -1, nullptr);
        prop (item, "previewFeature", "Live plugin analyzer preview");
        // Names remain available when an unviewed app mirror has released DSP.
        prop (item, "pluginMenu", true);
        auto& cachedMenu = exports[channel.id];
        if (cachedMenu.menuRevision != host->getStateRevision())
        {
            cachedMenu.pluginNames.clear();
            for (int i = 0; i < host->getNumPlugins(); ++i) cachedMenu.pluginNames.add (host->getPluginName (i));
            cachedMenu.menuRevision = host->getStateRevision();
        }
        for (const auto& name : cachedMenu.pluginNames)
        { juce::ValueTree plugin ("PLUGIN"); prop (plugin, "name", name); item.addChild (plugin, -1, nullptr); }
        prop (item, "dawPan", controls->dawPan.load()); prop (item, "dawSolo", controls->dawSolo.load()); prop (item, "dawMute", controls->dawMute.load());
        for (std::size_t i = 0; i < controls->inputLevel.size(); ++i)
        {
            const auto suffix = juce::String (static_cast<int> (i));
            item.setProperty ("in" + suffix, controls->inputLevel[i].load(), nullptr);
            item.setProperty ("out" + suffix, controls->outputLevel[i].load(), nullptr);
            item.setProperty ("inClip" + suffix, controls->inputClip[i].load(), nullptr);
            item.setProperty ("outClip" + suffix, controls->outputClip[i].load(), nullptr);
        }
        if (watchedChannels.contains (channel.id) && ! host->isBusy())
        {
            auto& entry = exports[channel.id];
            if (entry.lastRevision != host->getStateRevision() && now - entry.lastSave > 400)
            {
                if (writeAtomic (directory.getChildFile ("state-" + juce::String (static_cast<juce::int64> (channel.id)) + ".bin"), host->createState()))
                { entry.lastRevision = host->getStateRevision(); ++entry.version; entry.lastSave = now; }
            }
            prop (item, "stateVersion", static_cast<juce::int64> (entry.version));
            item.addChild (host->createParameterSnapshot(), -1, nullptr);
        }
        snapshot.addChild (item, -1, nullptr);
    }
    writeAtomic (directory.getChildFile ("snapshot.bin"), snapshot);
}

void ConsoleLinkService::receiveCommands()
{
    auto files = directory.findChildFiles (juce::File::findFiles, false, "command-*.bin");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName() < b.getFileName(); });
    for (const auto& file : files)
    {
        const auto command = readTree (file);
        const auto id = static_cast<std::uint64_t> (command.getProperty ("channel").toString().getLargeIntValue());
        const auto channel = ChannelRegistry::get().find (id);
        if (! command.hasType ("COMMAND") || ! channel || channel->remote
            || juce::Time::currentTimeMillis() - static_cast<juce::int64> (command.getProperty ("created", 0)) > 5000)
        { file.deleteFile(); continue; }
        const auto action = command.getProperty ("action").toString();
        trace ("Receive " + action + " channel " + juce::String (static_cast<juce::int64> (id)));
        auto controls = ChannelRegistry::get().controls (id);
        auto host = ChannelRegistry::get().findHost (id, channel->bank);
        if (! controls || ! host) { file.deleteFile(); continue; }
        if ((action == "state" || action == "parameters") && host->isBusy()) continue;
        file.deleteFile();
        if (action == "watch")
        {
            watchedChannels.insert (id);
            host->setRemoteCpuRequested (static_cast<bool> (command.getProperty ("cpuMeters", true)));
            if (! directory.getChildFile ("state-" + juce::String (static_cast<juce::int64> (id)) + ".bin").existsAsFile())
                exports[id].lastRevision = ~std::uint64_t { 0 };
            watchOwners[id] = command.getProperty ("client").toString();
            if (static_cast<bool> (command.getProperty ("analyzers", true))) controls->previewAudio.start (directory, watchOwners[id]);
            else controls->previewAudio.stop();
        }
        else if (action == "unwatch" && watchOwners[id] == command.getProperty ("client").toString())
        { watchedChannels.erase (id); watchOwners.erase (id); controls->previewAudio.stop(); host->setRemoteCpuRequested (false); if (remoteLoudness.erase (id) != 0) controls->loudness.setOnline (false); }
        else if (action == "loudness")
        {
            const bool on = static_cast<bool> (command.getProperty ("online"));
            controls->loudness.setOnline (on);
            if (static_cast<bool> (command.getProperty ("reset"))) controls->loudness.reset();
            if (on) remoteLoudness.insert (id); else remoteLoudness.erase (id);
        }
        else if (action == "control")
        {
            // Group propagation was already performed in the app; applying it
            // again here would move the remaining members twice.
            if (controls->change) controls->change (static_cast<unsigned> (static_cast<int> (command.getProperty ("control"))), static_cast<float> (command.getProperty ("value")));
            ChannelRegistry::get().refreshSolo();
        }
        else if (action == "link") ChannelRegistry::get().setLinked (id, static_cast<bool> (command.getProperty ("on")));
        else if (action == "focus") { if (controls->focusTrack) controls->focusTrack(); }
        else if (action == "gesture") { if (controls->gesture) controls->gesture (static_cast<unsigned> (static_cast<int> (command.getProperty ("control"))), static_cast<bool> (command.getProperty ("beginning"))); }
        else if (action == "metadata")
        {
            const auto name = command.getProperty ("manualName").toString();
            if (channel->manualName != name) ChannelRegistry::get().setManualName (id, name);
            ChannelRegistry::get().setOrder (id, static_cast<double> (command.getProperty ("order")), static_cast<bool> (command.getProperty ("manualOrder")));
        }
        else if (action == "clearClips") controls->clearClips();
        else if (action == "group")
        {
            ChannelRegistry::get().setGroup (id, static_cast<int> (command.getProperty ("group", 0)));
            ChannelRegistry::get().setGroupLinks (id, static_cast<unsigned> (static_cast<int> (command.getProperty ("links", 0))));
            ChannelRegistry::get().setGroupLinkBypassed (id, static_cast<bool> (command.getProperty ("groupLinkBypassed", false)));
        }
        else if (action == "parameters") host->applyParameterSnapshot (command.getChildWithName ("PARAMETERS"), true);
        else if (action == "state")
        {
            // Deliver preceding control edits before an append/preset replaces
            // native listeners or emits redundant state-restore notifications.
            host->dispatchPendingGroupControls();
            const auto previous = host->createStateForHost();
            const auto edits = command.getChildWithName ("GROUP_PLUGIN_EDITS").createCopy();
            std::weak_ptr<PluginHost> weak = host;
            host->synchroniseRemoteState (command.getChildWithName ("DCCI_HOST"), [weak, previous, edits] (bool ok, const juce::String&)
            { if (ok) juce::MessageManager::callAsync ([weak, previous, edits] { if (auto source = weak.lock()) source->publishRemoteGroupEdits (previous, edits); }); });
        }
    }
}

void ConsoleLinkService::discover()
{
    std::set<juce::String> seen;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    for (const auto& endpoint : rootDirectory().findChildFiles (juce::File::findDirectories, false))
    {
        if (endpoint == directory) continue;
        const auto snapshot = readTree (endpoint.getChildFile ("snapshot.bin"));
        if (! snapshot.hasType ("DCCI_SESSION") || static_cast<int> (snapshot.getProperty ("protocol")) != 1
            || juce::Time::currentTimeMillis() - static_cast<juce::int64> (snapshot.getProperty ("heartbeat", 0)) > 3000) continue;
        for (const auto& item : snapshot)
        {
            if (! item.hasType ("CHANNEL")) continue;
            const auto key = item.getProperty ("key").toString();
            if (key.isEmpty() || key.containsAnyOf ("/\\.")) continue;
            const auto identity = endpoint.getFullPathName() + ":" + key;
            seen.insert (identity);
            auto [it, inserted] = remotes.try_emplace (identity);
            auto& remote = it->second;
            if (inserted)
            {
                remote.host = PluginHost::createShared(); remote.controls = std::make_shared<ConsoleState>();
                remote.controls->remoteReady.store (false);
                    if (remote.preview) remote.preview->setActive (false);
                remote.endpoint = endpoint.getFullPathName(); remote.key = key;
                remote.host->prepareToPlay (44100, 512);
                remote.id = ChannelRegistry::get().addRemote (remote.host, remote.controls, remote.endpoint, key);
                const auto id = remote.id;
                const std::weak_ptr<ConsoleLinkService> weak = shared_from_this();
                remote.controls->change = [weak, id] (unsigned control, float value)
                {
                    if (auto service = weak.lock()) if (const auto channel = ChannelRegistry::get().find (id))
                    {
                        juce::ValueTree command ("COMMAND"); prop (command, "action", "control");
                        prop (command, "control", static_cast<int> (control)); prop (command, "value", value);
                        service->send (*channel, command);
                        if (auto entry = service->remotes.find (channel->endpoint + ":" + channel->remoteKey); entry != service->remotes.end())
                        {
                            auto& remoteChannel = entry->second;
                            const unsigned flags[] { ConsoleMath::output, ConsoleMath::pan, ConsoleMath::solo, ConsoleMath::mute, ConsoleMath::nativeOutput };
                            for (std::size_t i = 0; i < 5; ++i) if (flags[i] == control) remoteChannel.requestedControls[i] = value;
                            remoteChannel.pendingControls |= control;
                            remoteChannel.controlEditUntil = juce::Time::getMillisecondCounterHiRes() + 1800;
                        }
                        if (auto state = ChannelRegistry::get().controls (id))
                        {
                            state->setLocal (control, value);
                            if (state->linked.load())
                            {
                                if (control == ConsoleMath::output) state->dawDb.store (value);
                                if (control == ConsoleMath::pan) state->dawPan.store (value);
                                if (control == ConsoleMath::solo) state->dawSolo.store (value >= .5f);
                                if (control == ConsoleMath::mute) state->dawMute.store (value >= .5f);
                                if (control == ConsoleMath::nativeOutput) state->dawFaderPosition.store (value);
                            }
                        }
                    }
                };
                remote.controls->changeLink = [weak, id] (bool on)
                {
                    if (auto service = weak.lock()) if (const auto channel = ChannelRegistry::get().find (id))
                    {
                        juce::ValueTree command ("COMMAND"); prop (command, "action", "link"); prop (command, "on", on);
                        service->send (*channel, command);
                        if (auto entry = service->remotes.find (channel->endpoint + ":" + channel->remoteKey); entry != service->remotes.end())
                        { entry->second.requestedLink = on; entry->second.linkEditUntil = juce::Time::getMillisecondCounterHiRes() + 1800; }
                        if (auto state = ChannelRegistry::get().controls (id)) state->linked.store (false);
                    }
                };
                remote.controls->gesture = [weak, id] (unsigned control, bool beginning)
                {
                    if (auto service = weak.lock()) if (const auto channel = ChannelRegistry::get().find (id))
                    {
                        juce::ValueTree command ("COMMAND"); prop (command, "action", "gesture");
                        prop (command, "control", static_cast<int> (control)); prop (command, "beginning", beginning);
                        service->send (*channel, command);
                    }
                };
                remote.controls->changeLoudness = [weak, id] (bool on)
                {
                    if (auto service = weak.lock()) if (const auto channel = ChannelRegistry::get().find (id))
                    { juce::ValueTree command ("COMMAND"); prop (command, "action", "loudness"); prop (command, "online", on); service->send (*channel, command); }
                };
                remote.controls->requestLoudnessReset = [weak, id]
                {
                    if (auto service = weak.lock()) if (const auto channel = ChannelRegistry::get().find (id))
                    { juce::ValueTree command ("COMMAND"); prop (command, "action", "loudness"); prop (command, "online", true); prop (command, "reset", true); service->send (*channel, command); }
                };
                remote.controls->focusTrack = [weak, id]
                {
                    if (auto service = weak.lock()) if (const auto channel = ChannelRegistry::get().find (id))
                    { juce::ValueTree command ("COMMAND"); prop (command, "action", "focus"); service->send (*channel, command); }
                };
            }
            ChannelRegistry::get().setHostName (remote.id, item.getProperty ("hostName", item.getProperty ("name")).toString());
            ChannelRegistry::get().setBank (remote.id, item.getProperty ("bank", "Main").toString());
            const auto incomingName = item.getProperty ("manualName").toString();
            const double incomingOrder = static_cast<double> (item.getProperty ("order"));
            const bool incomingManual = static_cast<bool> (item.getProperty ("manualOrder"));
            if (incomingName == remote.manualName && incomingOrder == remote.order && incomingManual == remote.manualOrder) remote.metadataEditUntil = 0;
            const auto metadata = ChannelRegistry::get().find (remote.id);
            if (inserted || (metadata && metadata->manualName == remote.manualName && metadata->order == remote.order
                && metadata->manualOrder == remote.manualOrder && now >= remote.metadataEditUntil))
            {
                if (metadata && metadata->manualName != incomingName) ChannelRegistry::get().setManualName (remote.id, incomingName);
                ChannelRegistry::get().setOrder (remote.id, incomingOrder, incomingManual);
                remote.manualName = incomingName; remote.order = incomingOrder; remote.manualOrder = incomingManual;
            }
            const auto index = static_cast<std::int64_t> (static_cast<juce::int64> (item.getProperty ("index", 0)));
            const auto ns = static_cast<std::int64_t> (static_cast<juce::int64> (item.getProperty ("namespace", 0)));
            ChannelRegistry::get().setHostPosition (remote.id, index > 0 ? std::optional<std::int64_t> (index) : std::nullopt,
                                                   ns > 0 ? std::optional<std::int64_t> (ns) : std::nullopt);
            // Preserve a new local grouping until its command has been sent.
            const auto current = ChannelRegistry::get().find (remote.id);
            const int incomingGroup = static_cast<int> (item.getProperty ("group", 0));
            const unsigned incomingLinks = static_cast<unsigned> (static_cast<int> (item.getProperty ("links", 0)));
            const bool incomingBypass = static_cast<bool> (item.getProperty ("groupLinkBypassed", false));
            if (incomingGroup == remote.group && incomingLinks == remote.links && incomingBypass == remote.groupLinkBypassed) remote.groupEditUntil = 0;
            if (current && current->group == remote.group && current->linkMask == remote.links
                && current->groupLinkBypassed == remote.groupLinkBypassed && now >= remote.groupEditUntil)
            {
                const int group = incomingGroup;
                const unsigned links = incomingLinks;
                if (group != remote.group) ChannelRegistry::get().setGroup (remote.id, group);
                if (links != remote.links) ChannelRegistry::get().setGroupLinks (remote.id, links);
                if (incomingBypass != remote.groupLinkBypassed) ChannelRegistry::get().setGroupLinkBypassed (remote.id, incomingBypass);
                remote.group = group; remote.links = links; remote.groupLinkBypassed = incomingBypass;
            }
            auto& c = *remote.controls;
            remote.host->setMirrorCpuTelemetry (item.getChildWithName ("CPU"));
            const auto lm = item.getChildWithName ("LOUDNESS");
            if (c.loudness.isOnline() && static_cast<bool> (lm.getProperty ("active")))
            {
                DCCILoudness::Snapshot value;
                const auto number = [&lm] (const char* key, double fallback) { const double v = static_cast<double> (lm.getProperty (key, fallback)); return std::isfinite (v) ? v : fallback; };
                value.momentary = number ("momentary", -100); value.shortTerm = number ("shortTerm", -100); value.integrated = number ("integrated", -100);
                value.range = number ("range", 0); value.rms = number ("rms", -100); value.samplePeak = number ("samplePeak", -150);
                value.truePeak = number ("truePeak", -150); value.seconds = number ("seconds", 0);
                value.rangeReady = static_cast<bool> (lm.getProperty ("rangeReady")); value.active = true; c.loudness.receive (value);
            }
            remote.host->setMirrorDeesserReduction (static_cast<float> (item.getProperty ("deesserReduction", 0)));
            const int format = static_cast<int> (item.getProperty ("channelFormat", ChannelFormats::stereo));
            c.setFormat (format);
            // Pause before layout preparation. Keep UI dispatching until any
            // current preview native callback completes; never join it here.
            if (remote.preview && (remote.previewFormat != format
                || remote.previewRate != static_cast<double> (item.getProperty ("sampleRate", 44100))))
                remote.preview->setActive (false);
            if (! remote.preview || remote.preview->isIdle()) remote.host->setMirrorChannelFormat (format);
            const bool incomingLinked = static_cast<bool> (item.getProperty ("linked"));
            if (remote.requestedLink && (incomingLinked == *remote.requestedLink || now >= remote.linkEditUntil)) remote.requestedLink.reset();
            if (! remote.requestedLink) c.linked.store (false);
            c.bridgeAvailable.store (static_cast<bool> (item.getProperty ("bridge")));
            c.nativeFader.store (static_cast<bool> (item.getProperty ("nativeFader", false)));
            c.dawDefaultPosition.store (static_cast<float> (item.getProperty ("dawDefaultPosition", -1.0f)));
            c.dawCapabilities.store (static_cast<unsigned> (static_cast<int> (item.getProperty ("dawCapabilities", 15))));
            c.bridgeStatus = item.getProperty ("bridgeStatus").toString();
            const unsigned flags[] { ConsoleMath::output, ConsoleMath::pan, ConsoleMath::solo, ConsoleMath::mute, ConsoleMath::nativeOutput };
            const float localValues[] { static_cast<float> (item.getProperty ("output", 0)), static_cast<float> (item.getProperty ("pan", 0)),
                static_cast<bool> (item.getProperty ("solo")) ? 1.0f : 0.0f, static_cast<bool> (item.getProperty ("mute")) ? 1.0f : 0.0f, 0 };
            const float dawValues[] { static_cast<float> (item.getProperty ("dawDb", 0)), static_cast<float> (item.getProperty ("dawPan", 0)),
                static_cast<bool> (item.getProperty ("dawSolo")) ? 1.0f : 0.0f, static_cast<bool> (item.getProperty ("dawMute")) ? 1.0f : 0.0f,
                static_cast<float> (item.getProperty ("dawFaderPosition", 0)) };
            for (std::size_t i = 0; i < 5; ++i)
            {
                const auto reported = incomingLinked ? dawValues[i] : localValues[i];
                if (std::abs (reported - remote.requestedControls[i]) < .001f || now >= remote.controlEditUntil) remote.pendingControls &= ~flags[i];
                if ((remote.pendingControls & flags[i]) != 0) continue;
                if (i == 0) { c.outputDb.store (localValues[i]); c.dawDb.store (dawValues[i]); }
                if (i == 1) { c.pan.store (localValues[i]); c.dawPan.store (dawValues[i]); }
                if (i == 2) { c.solo.store (localValues[i] > .5f); c.dawSolo.store (dawValues[i] > .5f); }
                if (i == 3) { c.mute.store (localValues[i] > .5f); c.dawMute.store (dawValues[i] > .5f); }
                if (i == 4) c.dawFaderPosition.store (dawValues[i]);
            }
            for (std::size_t i = 0; i < c.inputLevel.size(); ++i)
            {
                const auto suffix = juce::String (static_cast<int> (i));
                c.inputLevel[i].store (static_cast<float> (item.getProperty ("in" + suffix, 0))); c.outputLevel[i].store (static_cast<float> (item.getProperty ("out" + suffix, 0)));
                c.inputClip[i].store (static_cast<bool> (item.getProperty ("inClip" + suffix))); c.outputClip[i].store (static_cast<bool> (item.getProperty ("outClip" + suffix)));
            }
            if (static_cast<bool> (item.getProperty ("pluginMenu", false)))
            {
                juce::StringArray names;
                for (const auto& child : item) if (child.hasType ("PLUGIN")) names.add (child.getProperty ("name").toString());
                ChannelRegistry::get().setPluginMenu (remote.id, std::move (names));
            }
            const auto previewFile = item.getProperty ("previewFile").toString();
            const bool ownsPreview = item.getProperty ("previewClient").toString() == sessionId;
            const double rate = static_cast<double> (item.getProperty ("sampleRate", 44100));
            if (preferences->liveAnalyzers() && remote.watched && ownsPreview && previewFile.startsWith ("audio-")
                && previewFile.endsWith (".bin") && ! previewFile.containsAnyOf ("/\\") && ! previewFile.contains (".."))
            {
                if (remote.previewFile != previewFile || ! remote.preview)
                {
                    if (remote.preview) remote.preview->stop();
                    remote.preview = LiveAudioPreview::start (endpoint.getChildFile (previewFile), remote.host);
                    remote.previewFile = previewFile;
                }
                if (! remote.host->isBusy() && (! remote.preview || remote.preview->isIdle()) && std::isfinite (rate) && rate > 0
                    && (remote.previewRate != rate || remote.previewFormat != format))
                {
                    if (remote.preview) remote.preview->setActive (false);
                    remote.host->prepareToPlay (rate, PreviewAudioStream::frames, ChannelFormats::layout (format));
                    remote.previewRate = rate; remote.previewFormat = format;
                }
            }
            if (remote.preview) remote.preview->configure (remote.previewRate, remote.previewFormat);
            if (remote.preview) remote.preview->setActive (preferences->liveAnalyzers() && remote.watched && ownsPreview
                && remote.previewRate == rate && remote.previewFormat == format
                && ! remote.syncing && ! remote.host->isBusy() && c.remoteReady.load());
            if (! remote.watched || remote.host->isBusy() || now < remote.localEditUntil) continue;
            // Send a local edit before considering a new full-state revision.
            // This also prevents a delayed initial snapshot undoing an edit.
            if (! remote.syncing && remote.lastParameters.isValid()
                && (remote.host->getStateRevision() != remote.lastLocalRevision
                    || ! remote.host->createParameterSnapshot().isEquivalentTo (remote.lastParameters))) continue;
            const auto version = static_cast<std::uint64_t> (static_cast<juce::int64> (item.getProperty ("stateVersion", 0)));
            if (version > 0 && version != remote.stateVersion)
            {
                const auto state = readTree (endpoint.getChildFile ("state-" + key + ".bin"));
                if (state.hasType ("DCCI_HOST"))
                {
                    remote.stateVersion = version; remote.syncing = true; remote.syncFinished = false;
                    remote.controls->remoteReady.store (false);
                    if (remote.preview) remote.preview->setActive (false);
                    const std::weak_ptr<ConsoleLinkService> weak = shared_from_this();
                    remote.host->synchroniseRemoteState (state, [weak, identity, version, controls = remote.controls] (bool ok, const juce::String& error)
                    {
                        // Native lifecycle callbacks can still be inside a
                        // chain-edit scope. Publish a complete baseline on the
                        // next UI turn, then enable the companion controls.
                        juce::MessageManager::callAsync ([weak, identity, version, controls, ok, error]
                        {
                            if (auto service = weak.lock()) if (auto entry = service->remotes.find (identity); entry != service->remotes.end() && entry->second.stateVersion == version)
                            {
                                auto& remote = entry->second;
                                remote.lastLocalRevision = remote.host->getStateRevision();
                                remote.lastParameters = remote.host->createParameterSnapshot();
                                remote.syncFinished = true; remote.loaded = ok;
                                controls->remoteError = error; controls->remoteReady.store (ok);
                                if (! ok) { remote.stateVersion = 0; remote.localEditUntil = juce::Time::getMillisecondCounterHiRes() + 1500; }
                            }
                        });
                    });
                }
            }
            else if (! remote.syncing)
            {
                // Capture local parameter movement before applying host updates.
                const auto local = remote.host->createParameterSnapshot();
                if (! remote.lastParameters.isValid() || local.isEquivalentTo (remote.lastParameters))
                {
                    remote.host->applyParameterSnapshot (item.getChildWithName ("PARAMETERS"));
                    remote.lastParameters = remote.host->createParameterSnapshot();
                }
            }
        }
    }
    for (auto it = remotes.begin(); it != remotes.end();)
        if (! seen.contains (it->first))
        {
            if (it->second.preview) it->second.preview->stop();
            ChannelRegistry::get().remove (it->second.id); it->second.host->shutdown(); it = remotes.erase (it);
        }
        else ++it;
    statusText = remotes.empty() ? "Looking for DCC-I channels" : juce::String (static_cast<int> (remotes.size())) + " DAW channels connected";
}

void ConsoleLinkService::dropRemotes()
{
    for (auto& [identity, remote] : remotes)
    {
        juce::ignoreUnused (identity);
        if (remote.preview) remote.preview->stop();
        ChannelRegistry::get().remove (remote.id); remote.host->shutdown();
    }
    remotes.clear();
}

void ConsoleLinkService::clearClips (std::uint64_t id)
{
    if (auto controls = ChannelRegistry::get().controls (id)) controls->clearClips();
    if (const auto channel = ChannelRegistry::get().find (id); channel && channel->remote)
    { juce::ValueTree command ("COMMAND"); prop (command, "action", "clearClips"); send (*channel, command); }
}
