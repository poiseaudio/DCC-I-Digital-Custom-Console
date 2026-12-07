#pragma once

#include <JuceHeader.h>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>
#include <deque>
#include <set>
#include <atomic>
#include "ConsoleState.h"

class PluginHost;

// All instances loaded into the same process share this directory. It contains
// metadata and weak host references only; audio is always processed by the
// instance on its original DAW track.
class ChannelRegistry final : public juce::ChangeBroadcaster
{
public:
    struct Channel
    {
        std::uint64_t id = 0;
        juce::String name, hostName, manualName, bank;
        double order = 0.0;
        std::optional<std::int64_t> hostIndex, hostNamespaceOrder;
        bool manualOrder = false;
        int group = 0; // 0: ungrouped; 1-12: colour wheel clockwise from red.
        unsigned linkMask = 0;
        bool groupLinkBypassed = false; // Runtime-only suspension; never saved.
        bool remote = false;
        juce::String endpoint, remoteKey;
    };

    struct EffectClipboard
    {
        juce::ValueTree state;
        juce::String sourceName;
    };

    static ChannelRegistry& get();

    std::uint64_t add (const std::shared_ptr<PluginHost>&, const std::shared_ptr<ConsoleState>& = {});
    std::uint64_t addRemote (const std::shared_ptr<PluginHost>&, const std::shared_ptr<ConsoleState>&,
                             const juce::String& endpoint, const juce::String& key);
    std::shared_ptr<ConsoleState> controls (std::uint64_t) const;
    std::vector<Channel> all() const;
    void setGroup (std::uint64_t, int);
    void setGroupLinks (std::uint64_t, unsigned);
    void setGroupLinkBypassed (std::uint64_t, bool);
    void setControl (std::uint64_t, unsigned, float);
    void pluginAdded (PluginHost*, std::uint64_t effect);
    void pluginRemoved (PluginHost*, const juce::ValueTree& removal);
    void pluginMoved (PluginHost*, const juce::ValueTree& movement);
    void pluginBypassChanged (PluginHost*, int slot);
    void dispatchGroupAdditions(); // existing PluginHost UI maintenance timer
    void pluginParametersChanged (PluginHost*, const juce::ValueTree&);
    juce::String groupPluginStatus() const { return groupStatus; }
    bool setLinked (std::uint64_t, bool);
    void refreshSolo();
    void remove (std::uint64_t id);
    void setHostName (std::uint64_t id, const juce::String&);
    void setHostPosition (std::uint64_t id, std::optional<std::int64_t> index,
                          std::optional<std::int64_t> namespaceOrder);
    void setManualName (std::uint64_t id, const juce::String&);
    void setBank (std::uint64_t id, const juce::String&);
    void restore (std::uint64_t id, const juce::String& manualName,
                  const juce::String& bank, double order, bool manualOrder);
    void move (std::uint64_t id, int direction);
    std::vector<Channel> orderingTargets (std::uint64_t id) const;
    bool placeRelative (std::uint64_t id, std::uint64_t target, bool after);
    void setOrder (std::uint64_t id, double order, bool manual);
    void setFollowHostOrder (std::uint64_t id, bool follow);
    void followHostOrder (const juce::String& bank);

    std::optional<Channel> find (std::uint64_t id) const;
    void setPluginMenu (std::uint64_t, juce::StringArray);
    std::optional<juce::StringArray> pluginMenu (std::uint64_t) const;
    std::vector<Channel> list (const juce::String& bank) const;
    std::shared_ptr<PluginHost> findHost (std::uint64_t id,
                                          const juce::String& bank) const;
    void copyEffects (const juce::ValueTree&, const juce::String& sourceName);
    std::optional<EffectClipboard> copiedEffects() const;
    bool hasCopiedEffects() const;
    // Separate clipboard: copying an effect never overwrites Copy Channel.
    void copyPluginSettings (const juce::ValueTree&, const juce::String& sourceName);
    std::optional<EffectClipboard> copiedPluginSettings() const;

private:
    struct Entry
    {
        Channel channel;
        std::weak_ptr<PluginHost> host;
        std::shared_ptr<ConsoleState> controls;
        std::optional<juce::StringArray> pluginNames;
    };

    void updateGroupPluginTracking();
    void applyGroupPluginTracking();
    bool groupPeers (std::uint64_t source, std::uint64_t target) const;
    struct GroupAddition
    {
        std::uint64_t source, target, effect, sourceGeneration, targetGeneration;
        int slot;
        double deadline;
        juce::ValueTree settings;
        juce::String sourceUid;
    };
    std::deque<GroupAddition> groupAdditions;
    struct GroupPluginEdit
    {
        std::uint64_t source, target, expected, sourceGeneration, targetGeneration;
        int slot;
        double deadline;
        juce::String description;
        std::uint64_t expectedSource = 0; // Bypass/reorder source identity.
        std::optional<bool> bypass;
        std::optional<int> destination; // Set only for an exact-slot reorder.
    };
    struct GroupLoad
    {
        std::uint64_t source, target;
        juce::String uid;
        bool removed = false, cancelled = false;
        int removalSlot = -1;
        std::uint64_t removalGeneration = 0;
    };
    std::deque<GroupPluginEdit> groupPluginEdits;
    std::vector<std::weak_ptr<GroupLoad>> groupLoads;
    void queueGroupPluginEdit (const Channel& source, const Channel& target, int slot,
                              const juce::String& description, std::uint64_t required = 0,
                              std::optional<bool> bypass = {}, std::optional<int> destination = {},
                              std::uint64_t movedSourceEffect = 0);
    bool dispatchGroupPluginEdit();
    juce::String groupStatus;
    bool dispatchingGroupAdd = false;
    double lastGroupDispatch = 0;
    std::atomic<bool> groupTrackingDirty { false };
    std::set<std::uint64_t> groupResetIds; // protected by mutex
    static void updateName (Channel&);
    mutable std::mutex mutex;
    std::vector<Entry> entries;
    std::optional<EffectClipboard> effectClipboard;
    std::optional<EffectClipboard> pluginSettingsClipboard;
    std::uint64_t nextId = 0;
    double nextOrder = 0.0;
};
