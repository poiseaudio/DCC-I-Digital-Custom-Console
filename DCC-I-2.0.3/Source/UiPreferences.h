#pragma once
#include <JuceHeader.h>
#include "Localisation.h"
#include "ConsoleTheme.h"

// One resource for all open DCC-I windows in this module. An atomic preference
// file synchronises separate AU/VST3/standalone processes without DAW edits.
class DCCIUiPreferences final : public juce::ChangeBroadcaster, private juce::Timer
{
public:
    DCCIUiPreferences();
    ~DCCIUiPreferences() override { stopTimer(); }
    int language() const noexcept { return languageIndex; }
    bool horizontal() const noexcept { return horizontalLayout; }
    bool liveAnalyzers() const noexcept { return analyzerPreview; }
    bool light() const noexcept { return themeMode == ConsoleTheme::Mode::bright; }
    ConsoleTheme::Mode theme() const noexcept { return themeMode; }
    bool setTheme (ConsoleTheme::Mode);
    bool setLanguage (int);
    bool setHorizontal (bool);
    bool setLiveAnalyzers (bool value) { return write ("liveAnalyzers", value); }
    bool setLight (bool value) { return setTheme (value ? ConsoleTheme::Mode::bright : ConsoleTheme::Mode::dark); }
    juce::String lastError() const { return error; }
    void reload();
private:
    bool write (const char* property, const juce::var& value);
    void apply (const juce::XmlElement*);
    void timerCallback() override;
    juce::File file;
    juce::String lastContents, error;
    int languageIndex = 0;
    bool horizontalLayout = false;
    bool analyzerPreview = false;
    ConsoleTheme::Mode themeMode = ConsoleTheme::Mode::bright;
};

