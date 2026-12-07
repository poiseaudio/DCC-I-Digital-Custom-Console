#include "ChannelRegistry.h"
#include "PluginHost.h"
#include <algorithm>
#include <cmath>
#include <utility>

ChannelRegistry& ChannelRegistry::get()
{
    static ChannelRegistry registry;
    return registry;
}

void ChannelRegistry::setPluginMenu (std::uint64_t id, juce::StringArray names)
{
    const std::lock_guard<std::mutex> lock (mutex);
    for (auto& entry : entries) if (entry.channel.id == id) { entry.pluginNames = std::move (names); return; }
}
std::optional<juce::StringArray> ChannelRegistry::pluginMenu (std::uint64_t id) const
{
    const std::lock_guard<std::mutex> lock (mutex);
    for (const auto& entry : entries) if (entry.channel.id == id) return entry.pluginNames;
    return {};
}

void ChannelRegistry::updateName (Channel& channel)
{
    channel.name = channel.manualName.isNotEmpty() ? channel.manualName
                 : channel.hostName.isNotEmpty() ? channel.hostName
                 : "Channel " + juce::String (static_cast<juce::int64> (channel.id));
}

std::uint64_t ChannelRegistry::add (const std::shared_ptr<PluginHost>& host, const std::shared_ptr<ConsoleState>& controls)
{
    std::uint64_t id;
    {
        const std::lock_guard<std::mutex> lock (mutex);
        id = ++nextId;
        Entry entry;
        entry.channel.id = id;
        entry.channel.bank = "Main";
        entry.channel.order = (nextOrder += 1000.0);
        updateName (entry.channel);
        entry.host = host;
        entry.controls = controls ? controls : std::make_shared<ConsoleState>();
        entries.push_back (std::move (entry));
    }
    sendChangeMessage();
    return id;
}

void ChannelRegistry::remove (std::uint64_t id)
{
    {
        const std::lock_guard<std::mutex> lock (mutex);
        std::erase_if (entries, [id] (const Entry& entry) { return entry.channel.id == id; });
        if (entries.empty())
            effectClipboard.reset();
    }
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating(); manager && manager->isThisTheMessageThread())
    {
        std::erase_if (groupAdditions, [id] (const auto& job) { return job.source == id || job.target == id; });
        std::erase_if (groupPluginEdits, [id] (const auto& job) { return job.source == id || job.target == id; });
        std::erase_if (groupLoads, [id] (const auto& weak)
        { if (auto load = weak.lock()) { if (load->source == id || load->target == id) load->cancelled = true; return false; } return true; });
    }
    refreshSolo();
    sendChangeMessage();
}

void ChannelRegistry::setHostName (std::uint64_t id, const juce::String& name)
{
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (auto& entry : entries)
            if (entry.channel.id == id)
            {
                if (entry.channel.hostName != name)
                {
                    entry.channel.hostName = name;
                    updateName (entry.channel);
                    changed = true;
                }
                break;
            }
    }
    if (changed)
        sendChangeMessage();
}

void ChannelRegistry::setHostPosition (std::uint64_t id, std::optional<std::int64_t> index,
                                       std::optional<std::int64_t> namespaceOrder)
{
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (auto& entry : entries)
            if (entry.channel.id == id)
            {
                // VST3 context notifications may contain only a name or colour.
                // Keep the last index until the host sends another one.
                if (index && *index > 0 && entry.channel.hostIndex != index)
                {
                    entry.channel.hostIndex = index;
                    changed = true;
                }
                if (namespaceOrder && *namespaceOrder > 0
                    && entry.channel.hostNamespaceOrder != namespaceOrder)
                {
                    entry.channel.hostNamespaceOrder = namespaceOrder;
                    changed = true;
                }
                break;
            }
    }
    if (changed)
        sendChangeMessage();
}

void ChannelRegistry::setManualName (std::uint64_t id, const juce::String& name)
{
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (auto& entry : entries)
            if (entry.channel.id == id)
            {
                entry.channel.manualName = name.trim();
                updateName (entry.channel);
                break;
            }
    }
    sendChangeMessage();
}

void ChannelRegistry::setBank (std::uint64_t id, const juce::String& bank)
{
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock (mutex);
        const auto next = bank.trim().isEmpty() ? juce::String ("Main") : bank.trim();
        for (auto& entry : entries) if (entry.channel.id == id && entry.channel.bank != next)
        { entry.channel.bank = next; changed = true; break; }
    }
    if (changed) { refreshSolo(); sendChangeMessage(); }
}

void ChannelRegistry::restore (std::uint64_t id, const juce::String& manualName,
                               const juce::String& bank, double order, bool manualOrder)
{
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (auto& entry : entries)
            if (entry.channel.id == id)
            {
                entry.channel.manualName = manualName.trim();
                entry.channel.bank = bank.trim().isEmpty() ? "Main" : bank.trim();
                entry.channel.manualOrder = manualOrder;
                if (std::isfinite (order) && order > 0.0)
                {
                    entry.channel.order = order;
                    nextOrder = std::max (nextOrder, order);
                }
                updateName (entry.channel);
                break;
            }
    }
    sendChangeMessage();
}

std::optional<ChannelRegistry::Channel> ChannelRegistry::find (std::uint64_t id) const
{
    const std::lock_guard<std::mutex> lock (mutex);
    for (const auto& entry : entries)
        if (entry.channel.id == id)
            return entry.channel;
    return {};
}

std::vector<ChannelRegistry::Channel> ChannelRegistry::list (const juce::String& bank) const
{
    std::vector<Channel> result;
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (const auto& entry : entries)
            if (entry.channel.bank == bank)
                result.push_back (entry.channel);
    }
    const bool followHost = ! result.empty()
        && std::all_of (result.begin(), result.end(), [] (const Channel& channel)
        {
            return channel.hostIndex.has_value() && ! channel.manualOrder;
        });
    std::sort (result.begin(), result.end(), [followHost] (const Channel& a, const Channel& b)
    {
        if (followHost)
        {
            const auto aNamespace = a.hostNamespaceOrder.value_or (0);
            const auto bNamespace = b.hostNamespaceOrder.value_or (0);
            if (aNamespace != bNamespace)
                return aNamespace < bNamespace;
            if (a.hostIndex != b.hostIndex)
                return a.hostIndex < b.hostIndex;
        }
        return a.order == b.order ? a.id < b.id : a.order < b.order;
    });
    return result;
}

std::shared_ptr<PluginHost> ChannelRegistry::findHost (std::uint64_t id,
                                                        const juce::String& bank) const
{
    const std::lock_guard<std::mutex> lock (mutex);
    for (const auto& entry : entries)
        if (entry.channel.id == id && entry.channel.bank == bank)
            return entry.host.lock();
    return {};
}

void ChannelRegistry::copyEffects (const juce::ValueTree& state, const juce::String& sourceName)
{
    if (! state.isValid() || ! state.hasType ("DCCI_HOST"))
        return;

    auto snapshot = state.createCopy();
    {
        const std::lock_guard<std::mutex> lock (mutex);
        effectClipboard = EffectClipboard { std::move (snapshot), sourceName };
    }
    sendChangeMessage();
}

std::optional<ChannelRegistry::EffectClipboard> ChannelRegistry::copiedEffects() const
{
    const std::lock_guard<std::mutex> lock (mutex);
    if (! effectClipboard)
        return {};
    return EffectClipboard { effectClipboard->state.createCopy(), effectClipboard->sourceName };
}

bool ChannelRegistry::hasCopiedEffects() const
{
    const std::lock_guard<std::mutex> lock (mutex);
    return effectClipboard.has_value();
}

void ChannelRegistry::copyPluginSettings (const juce::ValueTree& state, const juce::String& sourceName)
{
    if (! state.hasType ("EFFECT")) return;
    auto snapshot = state.createCopy();
    {
        const std::lock_guard<std::mutex> lock (mutex);
        pluginSettingsClipboard = EffectClipboard { std::move (snapshot), sourceName };
    }
    sendChangeMessage();
}

std::optional<ChannelRegistry::EffectClipboard> ChannelRegistry::copiedPluginSettings() const
{
    const std::lock_guard<std::mutex> lock (mutex);
    if (! pluginSettingsClipboard) return {};
    return EffectClipboard { pluginSettingsClipboard->state.createCopy(), pluginSettingsClipboard->sourceName };
}

void ChannelRegistry::move (std::uint64_t id, int direction)
{
    if (direction != -1 && direction != 1)
        return;

    auto channel = find (id);
    if (! channel)
        return;
    auto ordered = list (channel->bank);
    std::erase_if (ordered, [&channel] (const Channel& c)
    { return c.remote != channel->remote || c.endpoint != channel->endpoint || c.hostNamespaceOrder != channel->hostNamespaceOrder; });
    for (int i = 0; i < static_cast<int> (ordered.size()); ++i)
        if (ordered[static_cast<size_t> (i)].id == id
            && juce::isPositiveAndBelow (i + direction, static_cast<int> (ordered.size())))
        {
            const auto otherId = ordered[static_cast<size_t> (i + direction)].id;
            {
                const std::lock_guard<std::mutex> lock (mutex);
                auto a = std::find_if (entries.begin(), entries.end(), [id] (const Entry& e) { return e.channel.id == id; });
                auto b = std::find_if (entries.begin(), entries.end(), [otherId] (const Entry& e) { return e.channel.id == otherId; });
                if (a == entries.end() || b == entries.end()
                    || a->channel.bank != b->channel.bank)
                    return;
                // Copy the order currently on screen before switching to
                // manual mode. Otherwise a move from DAW order would reveal
                // an old manual order and shift unrelated channels too.
                double next = nextOrder;
                for (const auto& visible : ordered)
                {
                    auto entry = std::find_if (entries.begin(), entries.end(), [&visible] (const Entry& item)
                    {
                        return item.channel.id == visible.id;
                    });
                    if (entry != entries.end())
                        entry->channel.order = (next += 1000.0);
                }
                nextOrder = next;
                std::swap (a->channel.order, b->channel.order);
                for (auto& entry : entries)
                    if (entry.channel.bank == channel->bank && entry.channel.remote == channel->remote
                        && entry.channel.endpoint == channel->endpoint && entry.channel.hostNamespaceOrder == channel->hostNamespaceOrder)
                        entry.channel.manualOrder = true;
            }
            sendChangeMessage();
            return;
        }
}

std::vector<ChannelRegistry::Channel> ChannelRegistry::orderingTargets (std::uint64_t id) const
{
    const auto source = find (id); if (! source) return {};
    auto ordered = list (source->bank);
    std::erase_if (ordered, [&source] (const Channel& c)
    { return c.remote != source->remote || c.endpoint != source->endpoint || c.hostNamespaceOrder != source->hostNamespaceOrder; });
    return ordered;
}

bool ChannelRegistry::placeRelative (std::uint64_t id, std::uint64_t target, bool after)
{
    if (id == target) return false;
    auto ordered = orderingTargets (id);
    const auto moving = std::find_if (ordered.begin(), ordered.end(), [id] (const auto& c) { return c.id == id; });
    if (moving == ordered.end() || std::none_of (ordered.begin(), ordered.end(), [target] (const auto& c) { return c.id == target; })) return false;
    auto placed = ordered;
    auto row = *moving;
    std::erase_if (placed, [id] (const auto& c) { return c.id == id; });
    auto position = std::find_if (placed.begin(), placed.end(), [target] (const auto& c) { return c.id == target; });
    placed.insert (position + (after ? 1 : 0), row);
    if (std::equal (ordered.begin(), ordered.end(), placed.begin(), [] (const auto& a, const auto& b) { return a.id == b.id; })) return false;
    {
        const std::lock_guard<std::mutex> lock (mutex);
        // A popup can outlive a removed track or a changed session/bank.
        // Validate every stable identity before committing any metadata.
        for (const auto& channel : placed)
            if (std::none_of (entries.begin(), entries.end(), [&] (const Entry& e)
            { return e.channel.id == channel.id && e.channel.bank == row.bank && e.channel.remote == row.remote
                && e.channel.endpoint == row.endpoint && e.channel.hostNamespaceOrder == row.hostNamespaceOrder; })) return false;
        for (const auto& channel : placed)
            for (auto& entry : entries) if (entry.channel.id == channel.id)
            {
                entry.channel.order = (nextOrder += 1000.0);
                entry.channel.manualOrder = true;
                break;
            }
    }
    sendChangeMessage();
    return true;
}

void ChannelRegistry::setOrder (std::uint64_t id, double order, bool manual)
{
    if (! std::isfinite (order) || order <= 0) return;
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (auto& entry : entries) if (entry.channel.id == id)
        {
            changed = entry.channel.order != order || entry.channel.manualOrder != manual;
            entry.channel.order = order; entry.channel.manualOrder = manual;
            nextOrder = std::max (nextOrder, order); break;
        }
    }
    if (changed) sendChangeMessage();
}

void ChannelRegistry::setFollowHostOrder (std::uint64_t id, bool follow)
{
    const auto selected = find (id); if (! selected) return;
    auto ordered = list (selected->bank);
    std::erase_if (ordered, [&selected] (const Channel& c)
    { return c.remote != selected->remote || c.endpoint != selected->endpoint || c.hostNamespaceOrder != selected->hostNamespaceOrder; });
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (const auto& row : ordered) for (auto& entry : entries) if (entry.channel.id == row.id)
        {
            if (! follow) entry.channel.order = (nextOrder += 1000.0);
            entry.channel.manualOrder = ! follow;
        }
    }
    sendChangeMessage();
}

void ChannelRegistry::followHostOrder (const juce::String& bank)
{
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (auto& entry : entries)
            if (entry.channel.bank == bank && entry.channel.manualOrder)
            {
                entry.channel.manualOrder = false;
                changed = true;
            }
    }
    if (changed)
        sendChangeMessage();
}

std::uint64_t ChannelRegistry::addRemote (const std::shared_ptr<PluginHost>& host,
    const std::shared_ptr<ConsoleState>& state, const juce::String& endpoint, const juce::String& key)
{
    const auto id = add (host, state);
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (auto& entry : entries) if (entry.channel.id == id)
        {
            entry.channel.remote = true;
            entry.channel.endpoint = endpoint;
            entry.channel.remoteKey = key;
        }
    }
    sendChangeMessage();
    return id;
}

std::shared_ptr<ConsoleState> ChannelRegistry::controls (std::uint64_t id) const
{
    const std::lock_guard<std::mutex> lock (mutex);
    for (const auto& entry : entries) if (entry.channel.id == id) return entry.controls;
    return {};
}

std::vector<ChannelRegistry::Channel> ChannelRegistry::all() const
{
    const std::lock_guard<std::mutex> lock (mutex);
    std::vector<Channel> result;
    for (const auto& entry : entries) result.push_back (entry.channel);
    return result;
}

void ChannelRegistry::setGroup (std::uint64_t id, int group)
{
    const auto previous = find (id);
    const bool changed = previous && previous->group != juce::jlimit (0, 12, group);
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (auto& entry : entries) if (entry.channel.id == id)
        {
            const auto nextGroup = juce::jlimit (0, 12, group);
            if (entry.channel.group != nextGroup) entry.channel.groupLinkBypassed = false;
            entry.channel.group = nextGroup;
            entry.channel.linkMask = 0;
            if (group != 0)
                for (const auto& peer : entries)
                    if (peer.channel.id != id && peer.channel.group == group
                        && peer.channel.bank == entry.channel.bank && peer.channel.hostNamespaceOrder == entry.channel.hostNamespaceOrder
                        && peer.channel.endpoint == entry.channel.endpoint)
                    { entry.channel.linkMask = peer.channel.linkMask; break; }
            break;
        }
    }
    if (changed)
    {
        const std::lock_guard<std::mutex> lock (mutex);
        groupResetIds.insert (id);
    }
    updateGroupPluginTracking();
    sendChangeMessage();
}

void ChannelRegistry::setGroupLinks (std::uint64_t id, unsigned mask)
{
    {
        const std::lock_guard<std::mutex> lock (mutex);
        const auto source = std::find_if (entries.begin(), entries.end(), [id] (const Entry& e) { return e.channel.id == id; });
        if (source == entries.end() || source->channel.group == 0) return;
        for (auto& entry : entries)
            if (entry.channel.group == source->channel.group && entry.channel.bank == source->channel.bank
                && entry.channel.hostNamespaceOrder == source->channel.hostNamespaceOrder && entry.channel.endpoint == source->channel.endpoint)
            {
                entry.channel.linkMask = mask & ConsoleMath::allControls;
                if (entry.channel.linkMask == 0) entry.channel.groupLinkBypassed = false;
            }
    }
    updateGroupPluginTracking();
    sendChangeMessage();
}

void ChannelRegistry::setGroupLinkBypassed (std::uint64_t id, bool bypassed)
{
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock (mutex);
        for (auto& entry : entries) if (entry.channel.id == id)
        {
            const bool next = bypassed && entry.channel.group > 0 && entry.channel.linkMask != 0;
            changed = entry.channel.groupLinkBypassed != next;
            entry.channel.groupLinkBypassed = next;
            break;
        }
    }
    if (! changed) return;
    // The atomic channel flag isolates this track immediately. Rebuilding the
    // parameter baselines can wait for the next UI turn, keeping the button
    // responsive even when hosted plugins expose thousands of parameters.
    groupTrackingDirty.store (true, std::memory_order_release);
    juce::MessageManager::callAsync ([this] { applyGroupPluginTracking(); });
    sendChangeMessage();
}

void ChannelRegistry::setControl (std::uint64_t id, unsigned control, float value)
{
    const auto source = find (id);
    const auto state = controls (id);
    if (! source || ! state) return;
    const float delta = value - state->displayed (control);
    const bool grouped = source->group > 0 && ! source->groupLinkBypassed
        && (source->linkMask & (control == ConsoleMath::nativeOutput ? ConsoleMath::output : control)) != 0;
    for (const auto& channel : list (source->bank))
    {
        if (channel.id != id && (! grouped || channel.groupLinkBypassed || channel.group != source->group
            || channel.hostNamespaceOrder != source->hostNamespaceOrder || channel.endpoint != source->endpoint)) continue;
        if (auto target = controls (channel.id))
        {
            // A native-position movement cannot be expressed as a dB delta
            // on an independent stage. Preserve both scales rather than move
            // a differently linked group member by an invented gain amount.
            const bool native = target->nativeFader.load() && target->linked.load();
            if ((control == ConsoleMath::nativeOutput && ! native) || (control == ConsoleMath::output && native)) continue;
            // Faders and pan move relatively, preserving the group's balance.
            // Solo/mute are switched to the same state across its members.
            float next = channel.id == id || control == ConsoleMath::solo || control == ConsoleMath::mute
                ? value : target->displayed (control) + delta;
            if (control == ConsoleMath::output) next = juce::jlimit (-60.0f, 12.0f, next);
            if (control == ConsoleMath::nativeOutput) next = juce::jlimit (0.0f, 1.0f, next);
            if (control == ConsoleMath::pan) next = juce::jlimit (-1.0f, 1.0f, next);
            if (target->change) target->change (control, next);
            else target->setLocal (control, next);
        }
    }
    refreshSolo();
    sendChangeMessage();
}

bool ChannelRegistry::setLinked (std::uint64_t id, bool linked)
{
    juce::ignoreUnused (linked);
    if (auto state = controls (id))
    {
        if (state->changeLink) state->changeLink (false);
        state->linked.store (false);
    }
    return false; // 2.0: the output stage is always an independent trim.

}

void ChannelRegistry::refreshSolo()
{
    const std::lock_guard<std::mutex> lock (mutex);
    for (const auto& entry : entries)
    {
        bool active = false;
        for (const auto& peer : entries)
            if (peer.channel.bank == entry.channel.bank && peer.channel.hostNamespaceOrder == entry.channel.hostNamespaceOrder
                && peer.channel.remote == entry.channel.remote && peer.channel.endpoint == entry.channel.endpoint
                && ! peer.controls->linked.load() && peer.controls->solo.load()) { active = true; break; }
        entry.controls->soloBlocked.store (active && ! entry.controls->solo.load());
    }
}
