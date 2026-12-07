#include "PluginHost.h"
#include "ChannelRegistry.h"
#include <cmath>

namespace
{
// Prevent a native setter/getter that pumps UI messages from allowing its
// own chain to be deleted/reordered mid-dispatch. Audio keeps processing.
struct GroupParameterEdit
{
    explicit GroupParameterEdit (std::atomic<int>& d) : depth (d) { ++depth; }
    ~GroupParameterEdit() { --depth; }
    std::atomic<int>& depth;
};
juce::String keyFor (juce::AudioProcessorParameter& parameter, int index)
{
    if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (&parameter)) return "id:" + hosted->getParameterID();
    if (auto* named = dynamic_cast<juce::AudioProcessorParameterWithID*> (&parameter)) return "id:" + named->paramID;
    return "index:" + juce::String (index) + ":" + parameter.getName (128);
}
bool samePlugin (const juce::String& saved, const juce::PluginDescription& actual)
{
    juce::PluginDescription expected;
    auto xml = juce::parseXML (saved);
    return xml && expected.loadFromXml (*xml)
        && expected.pluginFormatName == actual.pluginFormatName
        && expected.fileOrIdentifier == actual.fileOrIdentifier
        && expected.uniqueId == actual.uniqueId && expected.deprecatedUid == actual.deprecatedUid
        && expected.manufacturerName == actual.manufacturerName && expected.name == actual.name
        && expected.version == actual.version;
}
bool sameDescription (const juce::String& expected, const juce::String& saved)
{
    juce::PluginDescription actual;
    auto xml = juce::parseXML (saved);
    return xml && actual.loadFromXml (*xml) && samePlugin (expected, actual);
}
bool sameScope (const ChannelRegistry::Channel& a, const ChannelRegistry::Channel& b)
{
    return a.group > 0 && a.group == b.group && a.bank == b.bank
        && a.hostNamespaceOrder == b.hostNamespaceOrder && a.endpoint == b.endpoint
        && ! a.remote && ! b.remote && ! a.groupLinkBypassed && ! b.groupLinkBypassed
        && (a.linkMask & ConsoleMath::plugins) != 0 && (b.linkMask & ConsoleMath::plugins) != 0;
}
}

void PluginHost::EffectChangeListener::refreshGroupWritable()
{
    const auto& parameters = processor.getParameters();
    for (std::size_t word = 0; word < groupWritable.size(); ++word)
    {
        std::uint64_t mask = 0;
        for (int bit = 0; bit < 64; ++bit)
        {
            const int index = static_cast<int> (word * 64) + bit;
            if (index < parameters.size() && static_cast<int> (parameters[index]->getCategory()) < static_cast<int> (juce::AudioProcessorParameter::inputMeter))
                mask |= std::uint64_t { 1 } << bit;
        }
        groupWritable[word].store (mask, std::memory_order_relaxed);
    }
}

void PluginHost::resetGroupedParameters()
{
    if (! groupPluginTracking.load()) return;
    GroupParameterEdit stableChain (editingChainDepth);
    setGroupPluginTracking (false); setGroupPluginTracking (true);
}

void PluginHost::setGroupPluginTracking (bool enabled)
{
    if (enabled == groupPluginTracking.load()) return;
    if (enabled)
        for (auto& effect : chain)
        {
            effect.groupValues.clear();
            for (auto* p : effect.plugin->getParameters()) effect.groupValues.push_back (p->getValue());
            if (effect.listener) { effect.listener->groupDirty.store (false); effect.listener->groupManual.store (false); }
        }
    groupPluginTracking.store (enabled, std::memory_order_release);
}

juce::ValueTree PluginHost::groupParameterValues (int slot) const
{
    juce::ValueTree packet ("GROUP_PARAMETERS");
    if (isBusy() || ! juce::isPositiveAndBelow (slot, getNumPlugins())) return packet;
    const auto& effect = chain[static_cast<std::size_t> (slot)];
    auto xml = effect.plugin->getPluginDescription().createXml();
    if (! xml) return packet;
    juce::ValueTree item ("EFFECT"); item.setProperty ("slot", slot, nullptr);
    item.setProperty ("pluginDescription", xml->toString(), nullptr);
    const auto& parameters = effect.plugin->getParameters();
    for (int i = 0; i < parameters.size(); ++i)
    {
        auto& p = *parameters[i]; const auto value = p.getValue();
        if (static_cast<int> (p.getCategory()) >= static_cast<int> (juce::AudioProcessorParameter::inputMeter) || ! std::isfinite (value)) continue;
        juce::ValueTree control ("PARAMETER");
        control.setProperty ("index", i, nullptr); control.setProperty ("key", keyFor (p, i), nullptr);
        control.setProperty ("value", juce::jlimit (0.0f, 1.0f, value), nullptr); item.addChild (control, -1, nullptr);
    }
    packet.addChild (item, -1, nullptr); return packet;
}

void PluginHost::drainGroupedParameters()
{
    if (! groupPluginTracking.load() || isBusy()) return;
    GroupParameterEdit stableChain (editingChainDepth);
    juce::ValueTree packet; // No packet allocations at all while idle.
    for (int slot = 0; slot < getNumPlugins(); ++slot)
    {
        auto& effect = chain[static_cast<std::size_t> (slot)];
        if (! effect.listener) continue;
        if (effect.listener->groupLayoutDirty.exchange (false)) effect.listener->refreshGroupWritable();
        if (! effect.listener->groupDirty.exchange (false)) continue;
        const bool manual = effect.listener->groupManual.exchange (false);
        try
        {
            const auto& parameters = effect.plugin->getParameters();
            if (effect.groupValues.size() != static_cast<std::size_t> (parameters.size()))
            {
                effect.groupValues.clear();
                for (auto* p : parameters) effect.groupValues.push_back (p->getValue());
                continue; // Never guess a rebuilt native parameter layout.
            }
            juce::ValueTree item;
            for (int i = 0; i < parameters.size(); ++i)
            {
                auto& parameter = *parameters[i]; const auto value = parameter.getValue();
                auto& previous = effect.groupValues[static_cast<std::size_t> (i)];
                const bool changed = std::isfinite (value) && std::abs (value - previous) > 1e-7f;
                previous = value;
                if (! changed || static_cast<int> (parameter.getCategory()) >= static_cast<int> (juce::AudioProcessorParameter::inputMeter)) continue;
                if (! item.isValid())
                {
                    auto xml = effect.plugin->getPluginDescription().createXml(); if (! xml) break;
                    item = juce::ValueTree ("EFFECT"); item.setProperty ("slot", slot, nullptr);
                    item.setProperty ("pluginDescription", xml->toString(), nullptr); item.setProperty ("manual", manual, nullptr);
                }
                juce::ValueTree control ("PARAMETER"); control.setProperty ("index", i, nullptr);
                control.setProperty ("key", keyFor (parameter, i), nullptr);
                control.setProperty ("value", juce::jlimit (0.0f, 1.0f, value), nullptr); item.addChild (control, -1, nullptr);
            }
            if (item.getNumChildren() > 0)
            {
                if (! packet.isValid()) packet = juce::ValueTree ("GROUP_PARAMETERS");
                packet.addChild (item, -1, nullptr);
            }
        }
        catch (...) { juce::Logger::writeToLog ("DCC-I: a linked plugin rejected parameter inspection."); }
    }
    if (packet.isValid()) ChannelRegistry::get().pluginParametersChanged (this, packet);
}

void PluginHost::applyGroupedParameters (const juce::ValueTree& packet)
{
    if (isBusy() || ! packet.hasType ("GROUP_PARAMETERS")) return;
    GroupParameterEdit stableChain (editingChainDepth);
    const juce::ScopedValueSetter<bool> groupEdit (applyingGroupPlugin, true);
    for (const auto& item : packet)
    {
        const int slot = item.getProperty ("slot", -1);
        if (! juce::isPositiveAndBelow (slot, getNumPlugins())) continue;
        auto& effect = chain[static_cast<std::size_t> (slot)];
        try
        {
            if (! samePlugin (item.getProperty ("pluginDescription").toString(), effect.plugin->getPluginDescription())) continue;
            const juce::ScopedValueSetter<bool> automated (applyingAutomation, ! static_cast<bool> (item.getProperty ("manual", false)));
            const auto& parameters = effect.plugin->getParameters();
            for (const auto& control : item)
            {
                const int index = control.getProperty ("index", -1); const float value = control.getProperty ("value");
                if (! juce::isPositiveAndBelow (index, parameters.size()) || ! std::isfinite (value)) continue;
                auto& target = *parameters[index];
                if (keyFor (target, index) != control.getProperty ("key").toString()
                    || static_cast<int> (target.getCategory()) >= static_cast<int> (juce::AudioProcessorParameter::inputMeter)) continue;
                const auto next = juce::jlimit (0.0f, 1.0f, value);
                if (std::abs (target.getValue() - next) <= 1e-7f) continue;
                target.setValueNotifyingHost (next);
                for (auto& lane : effect.lanes)
                    if (lane->plugin && index < lane->plugin->getParameters().size()
                        && keyFor (*lane->plugin->getParameters()[index], index) == control.getProperty ("key").toString())
                        lane->plugin->getParameters()[index]->setValueNotifyingHost (next);
            }
            effect.groupValues.clear();
            for (auto* p : parameters) effect.groupValues.push_back (p->getValue());
        }
        catch (...) { juce::Logger::writeToLog ("DCC-I: a linked plugin rejected a control change; other tracks remain independent."); }
    }
}

void PluginHost::addGroupedPluginAsync (const juce::ValueTree& settings, LoadCallback callback)
{
    juce::PluginDescription description; auto xml = juce::parseXML (settings.getProperty ("pluginDescription").toString());
    if (! xml || ! description.loadFromXml (*xml)) { if (callback) callback (false, "Invalid linked plugin description."); return; }
    addPluginAsyncImpl (description, std::move (callback), settings, false);
}

std::vector<PluginHost::GroupPluginSlot> PluginHost::groupPluginSlots() const
{
    std::vector<GroupPluginSlot> slots;
    slots.reserve (chain.size());
    for (const auto& effect : chain)
        slots.push_back ({ effect.id, effect.savedState.nativeState.getProperty ("pluginDescription").toString() });
    return slots; // UI metadata only, including while a native append is loading
}

void PluginHost::removeGroupedPlugin (int slot, std::uint64_t expected, const juce::String& description)
{
    if (isBusy() || ! juce::isPositiveAndBelow (slot, getNumPlugins())) return;
    const auto& effect = chain[static_cast<std::size_t> (slot)];
    if (effect.id != expected || ! sameDescription (description, effect.savedState.nativeState.getProperty ("pluginDescription").toString())) return;
    const juce::ScopedValueSetter<bool> groupEdit (applyingGroupPlugin, true);
    removePlugin (slot); // normal editor retirement, latency refresh and local Undo
}

void PluginHost::applyGroupedReorder (int slot, int destination, std::uint64_t expected, const juce::String& description)
{
    if (isBusy() || ! juce::isPositiveAndBelow (slot, getNumPlugins())
        || ! juce::isPositiveAndBelow (destination, getNumPlugins())) return;
    const auto& effect = chain[static_cast<std::size_t> (slot)];
    if (effect.id != expected || ! sameDescription (description, effect.savedState.nativeState.getProperty ("pluginDescription").toString())) return;
    const juce::ScopedValueSetter<bool> groupEdit (applyingGroupPlugin, true);
    movePluginToIndexById (expected, destination);
}

bool PluginHost::recordRemoteGroupEdit (const juce::ValueTree& edit)
{
    if (! remoteGroupEdits.isValid()) remoteGroupEdits = juce::ValueTree ("GROUP_PLUGIN_EDITS");
    if (edit.hasType ("BYPASS"))
        for (auto saved : remoteGroupEdits)
            if (saved.hasType ("BYPASS") && saved.getProperty ("instanceUid") == edit.getProperty ("instanceUid"))
            { saved.copyPropertiesFrom (edit, nullptr); return true; }
    if (remoteGroupEdits.getNumChildren() >= 1024) return false;
    remoteGroupEdits.addChild (edit.createCopy(), -1, nullptr); return true;
}

juce::ValueTree PluginHost::takeRemoteGroupEdits()
{
    auto edits = remoteGroupEdits; remoteGroupEdits = {}; return edits;
}

juce::ValueTree PluginHost::groupBypassValue (int slot) const
{
    if (! juce::isPositiveAndBelow (slot, getNumPlugins())) return {};
    const auto& effect = chain[static_cast<std::size_t> (slot)];
    juce::ValueTree value ("BYPASS");
    value.setProperty ("slot", slot, nullptr);
    value.setProperty ("instanceUid", effect.automationUid, nullptr);
    value.setProperty ("pluginDescription", effect.savedState.nativeState.getProperty ("pluginDescription"), nullptr);
    value.setProperty ("bypassed", static_cast<bool> (effect.bypassed), nullptr);
    return value;
}

void PluginHost::applyGroupedBypass (int slot, std::uint64_t expected, const juce::String& description, bool bypass)
{
    if (isBusy() || ! juce::isPositiveAndBelow (slot, getNumPlugins())) return;
    const auto& effect = chain[static_cast<std::size_t> (slot)];
    if (effect.id != expected || ! sameDescription (description, effect.savedState.nativeState.getProperty ("pluginDescription").toString())) return;
    const juce::ScopedValueSetter<bool> groupEdit (applyingGroupPlugin, true);
    setPluginBypassedById (expected, bypass);
}

void PluginHost::publishRemoteGroupEdits (const juce::ValueTree& previous, const juce::ValueTree& edits)
{
    if (isBusy() || ! previous.hasType ("DCCI_HOST") || ! edits.hasType ("GROUP_PLUGIN_EDITS")) return;
    auto remaining = previous.createCopy();
    for (const auto& edit : edits)
    {
        const bool removal = edit.hasType ("REMOVE"), movement = edit.hasType ("MOVE");
        if (! removal && ! movement) continue;
        const int slot = edit.getProperty ("slot", -1), destination = edit.getProperty ("destination", -1);
        const auto uid = edit.getProperty ("instanceUid").toString();
        if (uid.isEmpty() || ! juce::isPositiveAndBelow (slot, remaining.getNumChildren())) continue;
        const auto old = remaining.getChild (slot).createCopy();
        if (old.getProperty ("instanceUid").toString() != uid
            || ! sameDescription (edit.getProperty ("pluginDescription").toString(), old.getProperty ("pluginDescription").toString())) continue;
        const auto current = std::find_if (chain.begin(), chain.end(), [&uid] (const auto& effect) { return effect.automationUid == uid; });
        // Explicit intent, not a full-state difference, authorizes group edits.
        // The final chain also rejects an edit already reversed by local Undo.
        if (removal ? current != chain.end() : current == chain.end()) continue;
        if (movement && ! juce::isPositiveAndBelow (destination, remaining.getNumChildren())) continue;
        if (removal) ChannelRegistry::get().pluginRemoved (this, edit);
        else
        {
            auto forwarded = edit.createCopy();
            forwarded.setProperty ("effectId", juce::String (static_cast<juce::int64> (current->id)), nullptr);
            ChannelRegistry::get().pluginMoved (this, forwarded);
        }
        remaining.removeChild (slot, nullptr);
        if (movement) remaining.addChild (old, destination, nullptr);
    }
    for (const auto& edit : edits)
        if (edit.hasType ("BYPASS"))
        {
            int slot = -1;
            for (int i = 0; i < remaining.getNumChildren(); ++i)
                if (remaining.getChild (i).getProperty ("instanceUid") == edit.getProperty ("instanceUid")) { slot = i; break; }
            if (! juce::isPositiveAndBelow (slot, getNumPlugins())) continue;
            const auto actual = groupBypassValue (slot);
            if (actual.getProperty ("instanceUid") == edit.getProperty ("instanceUid")
                && actual.getProperty ("bypassed") == edit.getProperty ("bypassed")
                && sameDescription (edit.getProperty ("pluginDescription").toString(), actual.getProperty ("pluginDescription").toString()))
                ChannelRegistry::get().pluginBypassChanged (this, slot);
        }
    if (remaining.getNumChildren() >= getNumPlugins()) return;
    for (int i = 0; i < remaining.getNumChildren(); ++i)
        if (remaining.getChild (i).getProperty ("instanceUid").toString() != chain[static_cast<std::size_t> (i)].automationUid
            || ! sameDescription (remaining.getChild (i).getProperty ("pluginDescription").toString(), chain[static_cast<std::size_t> (i)].savedState.nativeState.getProperty ("pluginDescription").toString())) return;
    for (int i = remaining.getNumChildren(); i < getNumPlugins(); ++i)
        for (const auto& edit : edits)
            if (edit.hasType ("INSERT") && edit.getProperty ("instanceUid").toString() == chain[static_cast<std::size_t> (i)].automationUid)
            { ChannelRegistry::get().pluginAdded (this, getPluginId (i)); break; }
}

void ChannelRegistry::updateGroupPluginTracking()
{
    groupTrackingDirty.store (true, std::memory_order_release);
    auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (manager && manager->isThisTheMessageThread()) applyGroupPluginTracking();
}

void ChannelRegistry::applyGroupPluginTracking()
{
    if (! groupTrackingDirty.exchange (false)) return;
    std::set<std::uint64_t> reset;
    { const std::lock_guard<std::mutex> lock (mutex); reset.swap (groupResetIds); }
    const auto cancelled = [this, &reset] (const auto& job) { return reset.count (job.source) || reset.count (job.target) || ! groupPeers (job.source, job.target); };
    std::erase_if (groupAdditions, cancelled);
    std::erase_if (groupPluginEdits, cancelled);
    std::erase_if (groupLoads, [&cancelled] (const auto& weak)
    { if (auto load = weak.lock()) { if (cancelled (*load)) load->cancelled = true; return false; } return true; });
    for (const auto& channel : all())
        if (auto host = findHost (channel.id, channel.bank))
            try
            {
                if (reset.count (channel.id)) host->setGroupPluginTracking (false);
                host->setGroupPluginTracking (! channel.remote && channel.group > 0 && ! channel.groupLinkBypassed
                    && (channel.linkMask & ConsoleMath::plugins) != 0);
            }
            catch (...) { host->setGroupPluginTracking (false); groupStatus = "A plugin rejected group setup; that track remains independent."; }
}

bool ChannelRegistry::groupPeers (std::uint64_t source, std::uint64_t target) const
{
    const auto a = find (source), b = find (target); return a && b && sameScope (*a, *b);
}

void ChannelRegistry::pluginParametersChanged (PluginHost* host, const juce::ValueTree& packet)
{
    const auto channels = all();
    for (const auto& source : channels)
        if (! source.remote && findHost (source.id, source.bank).get() == host)
        {
            if (source.group == 0 || source.groupLinkBypassed || (source.linkMask & ConsoleMath::plugins) == 0) return;
            for (const auto& target : channels)
                if (target.id != source.id && sameScope (source, target))
                    if (auto peer = findHost (target.id, target.bank)) peer->applyGroupedParameters (packet);
            return;
        }
}

void ChannelRegistry::pluginAdded (PluginHost* host, std::uint64_t effect)
{
    const auto channels = all();
    for (const auto& source : channels)
        if (findHost (source.id, source.bank).get() == host)
        {
            if (source.group == 0 || source.groupLinkBypassed || (source.linkMask & ConsoleMath::plugins) == 0) return;
            int slot = -1; for (int i = 0; i < host->getNumPlugins(); ++i) if (host->getPluginId (i) == effect) { slot = i; break; }
            if (slot < 0) return;
            const auto saved = host->createStateForHost();
            if (slot >= saved.getNumChildren()) return;
            const auto uid = saved.getChild (slot).getProperty ("instanceUid").toString();
            if (source.remote)
            {
                juce::ValueTree edit ("INSERT"); edit.setProperty ("instanceUid", uid, nullptr);
                if (! host->recordRemoteGroupEdit (edit)) { groupStatus = "Plugin group queue is full; an edit was skipped."; sendChangeMessage(); }
                return;
            }
            auto settings = saved.getChild (slot).createCopy();
            for (const auto* key : { "instanceUid", "alias", "controlLinks", "historyId" }) settings.removeProperty (key, nullptr);
            for (const auto& target : channels)
                if (target.id != source.id && sameScope (source, target))
                    if (auto peer = findHost (target.id, target.bank))
                    {
                        if (groupAdditions.size() + groupPluginEdits.size() >= 1024) { groupStatus = "Plugin group queue is full; an edit was skipped."; break; }
                        groupAdditions.push_back ({ source.id, target.id, effect, host->getChainGeneration(), peer->getChainGeneration(), slot,
                                                    juce::Time::getMillisecondCounterHiRes() + 60000, settings, uid });
                    }
            return;
        }
}

void ChannelRegistry::queueGroupPluginEdit (const Channel& source, const Channel& target, int slot,
                                          const juce::String& description, std::uint64_t required, std::optional<bool> bypass,
                                          std::optional<int> destination, std::uint64_t movedSourceEffect)
{
    if (! sameScope (source, target)) return;
    auto origin = findHost (source.id, source.bank), peer = findHost (target.id, target.bank);
    if (! origin || ! peer || origin->isShuttingDown() || peer->isShuttingDown()) return;
    auto slots = peer->groupPluginSlots();
    // Project earlier ordered edits so rapid moves and removals retain their
    // exact intended instances even before the first queued job is dispatched.
    for (const auto& pending : groupPluginEdits)
    {
        if (pending.bypass.has_value() || pending.target != target.id || pending.targetGeneration != peer->getChainGeneration()
            || ! juce::isPositiveAndBelow (pending.slot, static_cast<int> (slots.size()))
            || slots[static_cast<std::size_t> (pending.slot)].id != pending.expected) continue;
        const auto a = find (pending.source);
        const auto host = a ? findHost (pending.source, a->bank) : nullptr;
        if (! host || host->getChainGeneration() != pending.sourceGeneration || ! groupPeers (pending.source, pending.target)
            || juce::Time::getMillisecondCounterHiRes() >= pending.deadline) continue;
        const auto position = slots.begin() + pending.slot;
        if (pending.destination.has_value())
        {
            if (! juce::isPositiveAndBelow (*pending.destination, static_cast<int> (slots.size()))) continue;
            const auto targetPosition = slots.begin() + *pending.destination;
            if (pending.slot < *pending.destination) std::rotate (position, position + 1, targetPosition + 1);
            else std::rotate (targetPosition, position, position + 1);
        }
        else slots.erase (position);
    }
    if (! juce::isPositiveAndBelow (slot, static_cast<int> (slots.size()))
        || (destination.has_value() && ! juce::isPositiveAndBelow (*destination, static_cast<int> (slots.size())))) return;
    const auto& candidate = slots[static_cast<std::size_t> (slot)];
    if ((required != 0 && required != candidate.id) || ! sameDescription (description, candidate.description)) return;
    const auto sourceEffect = movedSourceEffect != 0 ? movedSourceEffect : bypass.has_value() ? origin->getPluginId (slot) : 0;
    if (bypass.has_value())
        for (auto& pending : groupPluginEdits)
            if (pending.bypass.has_value() && pending.source == source.id && pending.target == target.id
                && pending.expected == candidate.id && pending.slot == slot && pending.expectedSource == sourceEffect
                && pending.sourceGeneration == origin->getChainGeneration() && pending.targetGeneration == peer->getChainGeneration())
            { pending.bypass = bypass; pending.deadline = juce::Time::getMillisecondCounterHiRes() + 60000; return; }
    if (groupAdditions.size() + groupPluginEdits.size() >= 1024)
    { groupStatus = "Plugin group queue is full; an edit was skipped."; sendChangeMessage(); return; }
    groupPluginEdits.push_back ({ source.id, target.id, candidate.id, origin->getChainGeneration(), peer->getChainGeneration(),
                                 slot, juce::Time::getMillisecondCounterHiRes() + 60000, description, sourceEffect, bypass, destination });
}

void ChannelRegistry::pluginBypassChanged (PluginHost* host, int slot)
{
    const auto channels = all();
    for (const auto& source : channels)
        if (findHost (source.id, source.bank).get() == host)
        {
            if (source.group == 0 || source.groupLinkBypassed || (source.linkMask & ConsoleMath::plugins) == 0) return;
            const auto edit = host->groupBypassValue (slot);
            if (! edit.isValid()) return;
            if (source.remote)
            {
                if (! host->recordRemoteGroupEdit (edit)) { groupStatus = "Plugin group queue is full; an edit was skipped."; sendChangeMessage(); }
                return;
            }
            const auto description = edit.getProperty ("pluginDescription").toString();
            const bool bypass = edit.getProperty ("bypassed");
            for (const auto& target : channels)
                if (target.id != source.id) queueGroupPluginEdit (source, target, slot, description, 0, bypass);
            return;
        }
}

void ChannelRegistry::pluginRemoved (PluginHost* host, const juce::ValueTree& removal)
{
    if (! removal.hasType ("REMOVE")) return;
    const int slot = removal.getProperty ("slot", -1);
    const auto uid = removal.getProperty ("instanceUid").toString();
    const auto description = removal.getProperty ("pluginDescription").toString();
    if (slot < 0 || uid.isEmpty() || description.isEmpty()) return;
    const auto channels = all();
    for (const auto& source : channels)
        if (findHost (source.id, source.bank).get() == host)
        {
            if (source.group == 0 || source.groupLinkBypassed || (source.linkMask & ConsoleMath::plugins) == 0) return;
            if (source.remote)
            {
                if (! host->recordRemoteGroupEdit (removal)) { groupStatus = "Plugin group queue is full; an edit was skipped."; sendChangeMessage(); }
                return;
            }
            std::erase_if (groupAdditions, [&] (const auto& job) { return job.source == source.id && job.sourceUid == uid; });
            std::erase_if (groupLoads, [&] (const auto& weak)
            {
                if (auto load = weak.lock())
                {
                    if (load->source == source.id && load->uid == uid)
                    { load->removed = true; load->removalSlot = slot; load->removalGeneration = host->getChainGeneration(); }
                    return false;
                }
                return true;
            });
            for (const auto& target : channels)
                if (target.id != source.id) queueGroupPluginEdit (source, target, slot, description);
            return;
        }
}

void ChannelRegistry::pluginMoved (PluginHost* host, const juce::ValueTree& movement)
{
    if (! movement.hasType ("MOVE")) return;
    const int slot = movement.getProperty ("slot", -1), destination = movement.getProperty ("destination", -1);
    const auto uid = movement.getProperty ("instanceUid").toString();
    const auto description = movement.getProperty ("pluginDescription").toString();
    if (slot < 0 || destination < 0 || slot == destination || uid.isEmpty() || description.isEmpty()) return;
    const auto channels = all();
    for (const auto& source : channels)
        if (findHost (source.id, source.bank).get() == host)
        {
            if (source.group == 0 || source.groupLinkBypassed || (source.linkMask & ConsoleMath::plugins) == 0) return;
            if (source.remote)
            {
                if (! host->recordRemoteGroupEdit (movement)) { groupStatus = "Plugin group queue is full; an edit was skipped."; sendChangeMessage(); }
                return;
            }
            const auto effect = movement.getProperty ("effectId").toString().getLargeIntValue();
            for (const auto& target : channels)
                if (target.id != source.id)
                    queueGroupPluginEdit (source, target, slot, description, 0, {}, destination, static_cast<std::uint64_t> (effect));
            return;
        }
}

bool ChannelRegistry::dispatchGroupPluginEdit()
{
    if (groupPluginEdits.empty()) return false;
    const auto job = groupPluginEdits.front();
    const auto a = find (job.source), b = find (job.target);
    const auto source = a ? findHost (job.source, a->bank) : nullptr;
    const auto target = b ? findHost (job.target, b->bank) : nullptr;
    const bool expired = juce::Time::getMillisecondCounterHiRes() >= job.deadline;
    if (! groupPeers (job.source, job.target) || ! source || ! target || source->isShuttingDown() || target->isShuttingDown()
        || source->getChainGeneration() != job.sourceGeneration || target->getChainGeneration() != job.targetGeneration || expired)
    {
        groupPluginEdits.pop_front();
        if (expired)
        {
            groupStatus = job.destination.has_value() ? "A linked channel stayed busy; its plugin reorder was skipped."
                         : job.bypass.has_value() ? "A linked channel stayed busy; its plugin bypass change was skipped."
                                                  : "A linked channel stayed busy; its plugin removal was skipped.";
            sendChangeMessage();
        }
        return true;
    }
    if (source->isBusy() || target->isBusy())
    {
        std::deque<GroupPluginEdit> waiting;
        const auto count = groupPluginEdits.size();
        for (std::size_t i = 0; i < count; ++i)
        {
            auto pending = std::move (groupPluginEdits.front()); groupPluginEdits.pop_front();
            if (pending.target == job.target) waiting.push_back (std::move (pending));
            else groupPluginEdits.push_back (std::move (pending));
        }
        while (! waiting.empty()) { groupPluginEdits.push_back (std::move (waiting.front())); waiting.pop_front(); }
        return false; // an unrelated insertion may still start on this UI turn
    }
    groupPluginEdits.pop_front();
    if (job.destination.has_value())
        target->applyGroupedReorder (job.slot, *job.destination, job.expected, job.description);
    else if (job.bypass.has_value())
    {
        if (source->getPluginId (job.slot) == job.expectedSource && source->isPluginBypassedById (job.expectedSource) == *job.bypass)
            target->applyGroupedBypass (job.slot, job.expected, job.description, *job.bypass);
    }
    else target->removeGroupedPlugin (job.slot, job.expected, job.description);
    return true;
}

void ChannelRegistry::dispatchGroupAdditions()
{
    applyGroupPluginTracking();
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if ((groupAdditions.empty() && groupPluginEdits.empty()) || dispatchingGroupAdd || now - lastGroupDispatch < 20) return;
    lastGroupDispatch = now;
    const juce::ScopedValueSetter<bool> dispatch (dispatchingGroupAdd, true);
    if (dispatchGroupPluginEdit() || groupAdditions.empty()) return;
    // Work on a copy: a native loader may re-enter UI code and change groups.
    const auto job = groupAdditions.front();
    const auto sourceChannel = find (job.source), targetChannel = find (job.target);
    const auto source = sourceChannel ? findHost (job.source, sourceChannel->bank) : nullptr;
    const auto target = targetChannel ? findHost (job.target, targetChannel->bank) : nullptr;
    const bool expired = juce::Time::getMillisecondCounterHiRes() >= job.deadline;
    if (! groupPeers (job.source, job.target) || ! source || ! target || source->isShuttingDown() || target->isShuttingDown()
        || source->getChainGeneration() != job.sourceGeneration || target->getChainGeneration() != job.targetGeneration
        || source->getPluginId (job.slot) != job.effect || expired)
    {
        groupAdditions.pop_front();
        if (expired) { groupStatus = "A linked channel stayed busy; its plugin addition was skipped."; sendChangeMessage(); }
        return;
    }
    if (source->isBusy() || target->isBusy())
    {
        // A slow member must not stall other tracks. Move all of this target's
        // waiting jobs together, preserving the order of additions on it.
        std::deque<GroupAddition> waiting;
        const auto count = groupAdditions.size();
        for (std::size_t i = 0; i < count; ++i)
        {
            auto pending = std::move (groupAdditions.front()); groupAdditions.pop_front();
            if (pending.target == job.target) waiting.push_back (std::move (pending));
            else groupAdditions.push_back (std::move (pending));
        }
        while (! waiting.empty()) { groupAdditions.push_back (std::move (waiting.front())); waiting.pop_front(); }
        return;
    }
    groupAdditions.pop_front();
    std::weak_ptr<PluginHost> weakSource = source, weakTarget = target;
    auto load = std::make_shared<GroupLoad>(); load->source = job.source; load->target = job.target; load->uid = job.sourceUid;
    std::erase_if (groupLoads, [] (const auto& weak) { return weak.expired(); }); groupLoads.push_back (load);
    target->addGroupedPluginAsync (job.settings, [weakSource, weakTarget, job, load] (bool ok, const juce::String& error)
    {
        auto& registry = ChannelRegistry::get();
        if (! ok) { registry.groupStatus = "Linked plugin could not be added: " + error; registry.sendChangeMessage(); return; }
        if (load->cancelled) return;
        if (load->removed)
        {
            const auto a = registry.find (job.source), b = registry.find (job.target);
            if (auto origin = weakSource.lock()) if (auto peer = weakTarget.lock())
                if (a && b && origin->getChainGeneration() == load->removalGeneration && peer->getChainGeneration() == job.targetGeneration)
                    registry.queueGroupPluginEdit (*a, *b, load->removalSlot, job.settings.getProperty ("pluginDescription").toString(),
                                                peer->getPluginId (peer->getNumPlugins() - 1));
            return;
        }
        // Catch up changes made while the native copy was loading, strictly at
        // the original source slot. A different append position stays independent.
        juce::MessageManager::callAsync ([weakSource, weakTarget, job]
        {
            auto& current = ChannelRegistry::get();
            if (auto a = weakSource.lock()) if (auto b = weakTarget.lock())
                if (current.groupPeers (job.source, job.target) && a->getPluginId (job.slot) == job.effect
                    && a->getChainGeneration() == job.sourceGeneration && b->getChainGeneration() == job.targetGeneration)
                {
                    b->applyGroupedParameters (a->groupParameterValues (job.slot));
                    b->applyGroupedBypass (job.slot, b->getPluginId (job.slot), job.settings.getProperty ("pluginDescription").toString(),
                                           a->isPluginBypassedById (job.effect));
                }
        });
    });
}
