#pragma once
#include <JuceHeader.h>
#include "HostedEditorContainer.h"
#include "DCCILookAndFeel.h"
#include "PluginBrowser.h"
#include "ChannelNavigator.h"
#include "ConsoleWidgets.h"
#include "UiPreferences.h"
#include "SettingsPage.h"
#include "ConsoleTooltipWindow.h"
#include "LoudnessWindow.h"

class DCCIAudioProcessor;
class DCCIAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                      private juce::ChangeListener,
                                      private juce::Timer,
                                      private juce::AsyncUpdater
{
public:
    explicit DCCIAudioProcessorEditor (DCCIAudioProcessor&);
    ~DCCIAudioProcessorEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void showChannel (std::uint64_t);
    void handleAsyncUpdate() override;
    void tryPendingJump();
    void updateHistoryButtons();
    void updateMasterBypassButton();
    void requestHistory (bool);
    void showSettings();
    void showLoudness();
    void updateLoudnessButton();
    void showConsole();
    void refreshLanguage();
    void updatePageVisibility();
    void copyChannel();
    void pasteChannel();
    DCCIAudioProcessor& owner;
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    DCCILookAndFeel lookAndFeel;
    juce::Label trackLabel, phaseLabel, historyStatus, connectionStatus, browserHeading;
    juce::Label loadingChain;
    juce::TextButton consoleTab { "CONSOLE" }, settingsTab { "SETTINGS" }, layoutButton { "Vertical" };
    juce::TextButton undoButton { "" }, redoButton { "" }, masterBypassButton { "" };
    juce::TextButton copyButton { "COPY CHANNEL" }, pasteButton { "PASTE REPLACE" }, browserToggle { "" };
    juce::TextButton loudnessButton { "Loudness Meter Off" };
    std::unique_ptr<DCCILoudnessWindow> loudnessWindow;
    std::shared_ptr<PluginHost> viewedHost;
    std::uint64_t viewedChannel = 0;
    ChannelNavigator navigator;
    ConsoleOutputStrip outputStrip;
    ChannelMeter inputMeter;
    std::unique_ptr<PluginBrowser> browser;
    std::unique_ptr<HostedEditorContainer> hostedEditor;
    std::unique_ptr<DCCISettingsPage> settingsPage;
    std::uint64_t pendingPluginJump = 0;
    std::optional<std::pair<int, juce::String>> pendingJumpIndex;
    bool buildingChannel = false;
    bool channelBuildTimerPending = false;
    double channelBuildNotBefore = 0;
    ConsoleTooltipWindow tooltips { *this, 600 };
    bool browserOpen = true;
    bool settingsOpen = false, initialisingSize = true;
    juce::Point<int> notifiedSize;
    double sizeChangedAt = 0;
    int displayedFormat = -1;
    int displayedGroup = -1;
    int tooltipLatency = -1;
    juce::Rectangle<int> processorHeader, browserHeader;
};
