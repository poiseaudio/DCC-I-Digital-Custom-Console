#pragma once
#include <JuceHeader.h>
#include "ChannelRegistry.h"
#include "PluginHost.h"
#include "LiveAudioPreview.h"
#include "UiPreferences.h"
#include <map>
#include <set>

// Local, per-user discovery and atomic command/snapshot files. The audio
// thread never reads or writes files. Native editors in the control app belong
// to its mirror instances; audio processing stays on the original DAW tracks.
class ConsoleLinkService final : private juce::Timer,
                                 public std::enable_shared_from_this<ConsoleLinkService>
{
public:
    static std::shared_ptr<ConsoleLinkService> acquire (bool standalone);
    ~ConsoleLinkService() override;
    void watch (std::uint64_t channel, bool force = false);
    void clearClips (std::uint64_t channel);
    void setConnected (bool);
    bool isConnected() const noexcept { return connected; }
    juce::String status() const { return statusText; }
    static juce::File rootDirectory();

private:
    explicit ConsoleLinkService (bool standalone);
    void timerCallback() override;
    void publish();
    void receiveCommands();
    void discover();
    void send (const ChannelRegistry::Channel&, const juce::ValueTree&);
    void dropRemotes();
    struct Remote
    {
        std::uint64_t id = 0;
        std::shared_ptr<PluginHost> host;
        std::shared_ptr<LiveAudioPreview> preview;
        std::vector<std::shared_ptr<LiveAudioPreview>> retiringPreviews;
        juce::String previewFile;
        double previewRate = 0;
        int previewFormat = -1;
        std::shared_ptr<ConsoleState> controls;
        juce::String endpoint, key;
        std::uint64_t stateVersion = 0, lastLocalRevision = 0;
        int group = 0;
        unsigned links = 0;
        bool groupLinkBypassed = false;
        bool watched = false, syncing = false, syncFinished = false, loaded = false;
        double unviewedSince = 0;
        double localEditUntil = 0, groupEditUntil = 0, controlEditUntil = 0, linkEditUntil = 0;
        unsigned pendingControls = 0;
        std::array<float, 5> requestedControls {};
        std::optional<bool> requestedLink;
        juce::String manualName;
        double order = 0, metadataEditUntil = 0;
        bool manualOrder = false;
        juce::ValueTree lastParameters;
    };
    struct Export
    {
        std::uint64_t lastRevision = ~std::uint64_t { 0 }, version = 0;
        std::uint64_t menuRevision = ~std::uint64_t { 0 };
        juce::StringArray pluginNames;
        double lastSave = 0;
    };
    const bool standalone;
    bool connected = true;
    const juce::String sessionId = juce::Uuid().toString();
    juce::File directory;
    std::map<juce::String, Remote> remotes;
    std::map<std::uint64_t, Export> exports;
    std::set<std::uint64_t> watchedChannels, remoteLoudness;
    std::map<std::uint64_t, juce::String> watchOwners;
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    bool lastAnalyzers = false;
    juce::String statusText;
    unsigned idleTicks = 0;
    std::uint64_t commandSerial = 0;
};
