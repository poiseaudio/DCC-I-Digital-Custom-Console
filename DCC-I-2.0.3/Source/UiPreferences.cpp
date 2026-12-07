#include "UiPreferences.h"
#include "PluginRegistry.h"
#include "ConsoleTheme.h"

DCCIUiPreferences::DCCIUiPreferences()
    : file (DCCIFiles::supportDirectory().getChildFile ("ui-preferences.xml"))
{
    lastContents = "<initial>"; reload(); startTimer (1000);
}
void DCCIUiPreferences::apply (const juce::XmlElement* xml)
{
    int nextLanguage = 0;
    bool nextHorizontal = false;
    bool nextAnalyzers = false;
    auto nextTheme = ConsoleTheme::Mode::bright;
    if (xml && xml->hasTagName ("DCCI_UI"))
    {
        const auto code = xml->getStringAttribute ("language", "en");
        for (int i = 0; i < DCCILocalisation::languageCount; ++i)
            if (code == DCCILocalisation::codes[i]) nextLanguage = i;
        nextHorizontal = xml->getBoolAttribute ("horizontal", false);
        nextAnalyzers = xml->getBoolAttribute ("liveAnalyzers", false);
        const auto savedTheme = xml->getStringAttribute ("theme", "light");
        if (savedTheme == "dark") nextTheme = ConsoleTheme::Mode::dark;
        else if (savedTheme == "gold") nextTheme = ConsoleTheme::Mode::gold;
    }
    const bool changed = languageIndex != nextLanguage || horizontalLayout != nextHorizontal || analyzerPreview != nextAnalyzers || themeMode != nextTheme;
    languageIndex = nextLanguage; horizontalLayout = nextHorizontal;
    analyzerPreview = nextAnalyzers;
    themeMode = nextTheme; ConsoleTheme::setMode (themeMode);
    if (DCCILocalisation::currentLanguage.load() != languageIndex) DCCILocalisation::setLanguage (languageIndex);
    if (changed) sendChangeMessage();
}
void DCCIUiPreferences::reload()
{
    if (file.getSize() > 16384) return;
    const auto contents = file.loadFileAsString();
    if (contents == lastContents) return;
    const auto xml = juce::parseXML (contents);
    if (contents.isNotEmpty() && (! xml || ! xml->hasTagName ("DCCI_UI"))) return;
    lastContents = contents; apply (xml.get());
}
void DCCIUiPreferences::timerCallback() { reload(); }
bool DCCIUiPreferences::write (const char* property, const juce::var& value)
{
    // Merge the latest on-disk values under a short interprocess lock so
    // changing language cannot overwrite another process's layout choice.
    juce::InterProcessLock lock ("audio.poise.dcci.ui-preferences");
    if (! lock.enter (0)) { error = "Settings are being changed in another window. Try again."; return false; }
    struct Unlock { juce::InterProcessLock& lock; ~Unlock() { lock.exit(); } } unlock { lock };
    auto xml = juce::parseXML (file);
    if (! xml || ! xml->hasTagName ("DCCI_UI")) xml = std::make_unique<juce::XmlElement> ("DCCI_UI");
    xml->setAttribute (property, value.toString());
    juce::TemporaryFile temporary (file);
    if (! file.getParentDirectory().createDirectory() || ! xml->writeTo (temporary.getFile())
        || ! temporary.overwriteTargetFileWithTemporary())
    { error = "Could not save settings. Check the settings folder's permissions."; return false; }
    error.clear(); lastContents = file.loadFileAsString(); apply (xml.get()); return true;
}
bool DCCIUiPreferences::setLanguage (int value)
{
    if (! juce::isPositiveAndBelow (value, DCCILocalisation::languageCount)) return false;
    return write ("language", DCCILocalisation::codes[value]);
}
bool DCCIUiPreferences::setHorizontal (bool value) { return write ("horizontal", value); }


bool DCCIUiPreferences::setTheme (ConsoleTheme::Mode value)
{
    switch (value)
    {
        case ConsoleTheme::Mode::dark: return write ("theme", "dark");
        case ConsoleTheme::Mode::bright: return write ("theme", "light");
        case ConsoleTheme::Mode::gold: return write ("theme", "gold");
    }
    return false;
}
