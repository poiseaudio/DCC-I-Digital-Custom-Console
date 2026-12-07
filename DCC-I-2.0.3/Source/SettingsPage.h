#pragma once
#include <JuceHeader.h>
#include "UiPreferences.h"

class DCCIAudioProcessor;
class DCCISettingsPage final : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    DCCISettingsPage (DCCIUiPreferences&, DCCIAudioProcessor&, std::function<juce::String()> clearCache);
    ~DCCISettingsPage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refreshLanguage();
private:
    class Canvas final : public juce::Component
    { public: void paint (juce::Graphics&) override; } canvas;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refreshLanguage(); }
    void timerCallback() override;
    void showStatus (const juce::String&);
    DCCIUiPreferences& preferences;
    DCCIAudioProcessor& owner;
    juce::Viewport viewport;
    juce::Label title, cacheTitle, cacheDescription, languageDescription, applicationTitle, status;
    juce::TextButton clearCache { "Clear plugin cache" }, languages { "Languages" };
    juce::Label themeTitle, themeDescription;
    juce::TextButton darkTheme { "Dark" }, lightTheme { "Bright" }, goldTheme { "Gold" };
    std::array<juce::TextButton, DCCILocalisation::languageCount> languageButtons;
    juce::TextButton audio { "Audio / MIDI devices, sample rate and buffer size" }, monitoring { "Input monitoring" }, connection { "Connect to DAW channels" };
    juce::TextButton save { "Save standalone chain..." }, load { "Load standalone chain..." };
    juce::Label formatLabel;
    juce::ComboBox formats;
    juce::TextButton analyzers { "Live DAW plugin analyzers" };
    juce::Label analyzerDescription;
    juce::Label bridgeTitle, bridgeDescription;
    juce::TextButton bridges { "Open DAW Links" };
    bool bridgeVisible = false;
    bool languagesExpanded = false;
    const bool standalone;
};

