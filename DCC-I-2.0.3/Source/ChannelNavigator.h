#pragma once
#include <JuceHeader.h>
#include "ChannelRegistry.h"
#include "ConsoleWidgets.h"
#include "UiPreferences.h"
#include <functional>

class ChannelNavigator final : public juce::Component,
                               private juce::ListBoxModel,
                               private juce::Timer,
                               private juce::ChangeListener
{
public:
    using SelectCallback = std::function<void(std::uint64_t)>;
    ChannelNavigator (std::uint64_t ownerId, SelectCallback);
    ~ChannelNavigator() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void setSelectedChannel (std::uint64_t);
    std::uint64_t getOwnerId() const noexcept { return ownerId; }
    std::function<void (std::uint64_t channel, std::uint64_t plugin)> onJumpToPlugin;
    std::function<void (std::uint64_t channel, int index, const juce::String& name)> onJumpToPluginIndex;
private:
    int getNumRows() override;
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked (int, const juce::MouseEvent&) override;
    void timerCallback() override { refresh(); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override { DCCILocalisation::bindStaticText (*this); refresh(); }
    void refresh();
    void showGroupTracks();
    void showPluginMenu (std::uint64_t channel, juce::Point<int> position, int attempts = 0);
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    const std::uint64_t ownerId;
    std::uint64_t selectedId;
    SelectCallback onSelect;
    bool ready = false;
    std::vector<ChannelRegistry::Channel> rows;
    juce::Label heading;
    juce::TextEditor search;
    juce::TextButton followDaw { "DAW ORDER" }, searchButton { "" }, groupTracks { "Group Tracks" };
    juce::ListBox channels { "DCC-I channels", this };
};
