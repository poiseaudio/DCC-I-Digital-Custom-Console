#include "UiBuildIdentity.h"
DCCI_UI_BUILD_IDENTITY (settings)
#include "SettingsPage.h"
#include "PluginProcessor.h"
#include "ConsoleWidgets.h"
#include "ConsoleLinkService.h"
#include "StandaloneServices.h"
#include "LogicBridge/BridgeSetup.h"

using DCCILocalisation::text;
void DCCISettingsPage::Canvas::paint (juce::Graphics& g) { g.fillAll (ConsoleTheme::background()); }
DCCISettingsPage::DCCISettingsPage (DCCIUiPreferences& p, DCCIAudioProcessor& processor, std::function<juce::String()> clear)
    : preferences (p), owner (processor), standalone (juce::JUCEApplicationBase::isStandaloneApp())
{
    setOpaque (true); canvas.setOpaque (true);
    viewport.setViewedComponent (&canvas, false); viewport.setScrollBarsShown (true, false); addAndMakeVisible (viewport);
    title.setText ("Settings", juce::dontSendNotification); title.setFont (ConsoleTheme::font (28.0f));
    cacheTitle.setText ("Plugin cache", juce::dontSendNotification); languageDescription.setText ("Language changes apply to every DCC-I window.", juce::dontSendNotification);
    cacheDescription.setText ("Clear cached scan results. Installed plugins and loaded effects are kept.", juce::dontSendNotification);
    for (auto* heading : { &cacheTitle, &applicationTitle, &themeTitle }) heading->setFont (ConsoleTheme::font (16.0f).withStyle ("Bold"));
    for (auto* description : { &cacheDescription, &languageDescription, &themeDescription, &status })
    { description->setFont (ConsoleTheme::font (12.0f)); ConsoleTheme::labelStyle (*description, true); }
    applicationTitle.setText ("Application", juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &title, &cacheTitle, &cacheDescription, &clearCache, &languages, &languageDescription, &status }) canvas.addAndMakeVisible (c);
    clearCache.setComponentID ("clearPluginCache");
    clearCache.onClick = [this, clear = std::move (clear)] { showStatus (clear()); };
    themeTitle.setText ("Theme", juce::dontSendNotification);
    themeDescription.setText ("Theme changes apply to every DCC-I window.", juce::dontSendNotification);
    darkTheme.setComponentID ("themeDark"); lightTheme.setComponentID ("themeLight"); goldTheme.setComponentID ("themeGold");
    darkTheme.onClick = [this] { if (! preferences.setLight (false)) showStatus (preferences.lastError()); };
    lightTheme.onClick = [this] { if (! preferences.setLight (true)) showStatus (preferences.lastError()); };
    goldTheme.onClick = [this] { if (! preferences.setTheme (ConsoleTheme::Mode::gold)) showStatus (preferences.lastError()); };
    for (auto* component : std::initializer_list<juce::Component*> { &themeTitle, &themeDescription, &darkTheme, &lightTheme, &goldTheme }) canvas.addAndMakeVisible (component);
    languages.setComponentID ("languageSection");
    languages.onClick = [this] { languagesExpanded = ! languagesExpanded; languages.setToggleState (languagesExpanded, juce::dontSendNotification); resized(); };
    for (int i = 0; i < DCCILocalisation::languageCount; ++i)
    {
        auto& button = languageButtons[static_cast<std::size_t> (i)];
        button.setButtonText (juce::String::fromUTF8 (DCCILocalisation::nativeNames[i]));
        button.setComponentID ("language-" + juce::String (DCCILocalisation::codes[i]));
        button.getProperties().set ("DCCIKeepText", true);
        button.onClick = [this, i] { if (! preferences.setLanguage (i)) showStatus (preferences.lastError()); };
        canvas.addChildComponent (button);
    }
    if (standalone)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &applicationTitle, &audio, &monitoring, &connection, &formatLabel, &formats, &save, &load }) canvas.addAndMakeVisible (c);
        canvas.addAndMakeVisible (analyzers); canvas.addAndMakeVisible (analyzerDescription);
        analyzers.setComponentID ("livePluginAnalyzers");
        analyzerDescription.setText ("Runs an additional processing copy of the selected DAW chain. Enable only when live plugin meters or spectra are needed.", juce::dontSendNotification);
        analyzerDescription.setFont (ConsoleTheme::font (12.f)); ConsoleTheme::labelStyle (analyzerDescription, true);
        analyzers.onClick = [this] { if (! preferences.setLiveAnalyzers (! preferences.liveAnalyzers())) showStatus (preferences.lastError()); };
        audio.onClick = [] { if (StandaloneServices::audioSettings) StandaloneServices::audioSettings(); };
        monitoring.onClick = [] { if (StandaloneServices::inputMonitoring) StandaloneServices::inputMonitoring (! (StandaloneServices::isMonitoring && StandaloneServices::isMonitoring())); };
        connection.onClick = [this] { if (auto service = owner.getLinkService()) service->setConnected (! service->isConnected()); };
        save.onClick = [] { if (StandaloneServices::saveSession) StandaloneServices::saveSession(); };
        load.onClick = [] { if (StandaloneServices::loadSession) StandaloneServices::loadSession(); };
        formatLabel.setText ("Standalone channel layout", juce::dontSendNotification);
        for (std::size_t i = 0; i < ChannelFormats::names.size(); ++i) formats.addItem (ChannelFormats::name (static_cast<int> (i)), static_cast<int> (i + 1));
        formats.onChange = [this]
        { if (StandaloneServices::setChannelFormat) showStatus (StandaloneServices::setChannelFormat (formats.getSelectedId() - 1)); };
    }
    bridgeTitle.setText ("DAW Links", juce::dontSendNotification);
    bridgeTitle.setFont (ConsoleTheme::font (16).withStyle ("Bold"));
    bridgeDescription.setText ("Set up Logic Pro or Ableton Live track order and navigation. Output trim stays independent.", juce::dontSendNotification);
    bridgeDescription.setFont (ConsoleTheme::font (12)); ConsoleTheme::labelStyle (bridgeDescription, true);
    bridges.setComponentID ("openDawLinks");
    bridges.onClick = [this] { const auto message = DCCIBridgeSetup::openCompanion(); if (message.isNotEmpty()) showStatus (message); };
    for (auto* c : std::initializer_list<juce::Component*> { &bridgeTitle, &bridgeDescription, &bridges }) canvas.addChildComponent (c);
    preferences.addChangeListener (this); refreshLanguage(); startTimer (500);
}
DCCISettingsPage::~DCCISettingsPage() { stopTimer(); preferences.removeChangeListener (this); viewport.setViewedComponent (nullptr, false); }
void DCCISettingsPage::showStatus (const juce::String& value) { status.setText (text (value), juce::dontSendNotification); }
void DCCISettingsPage::refreshLanguage()
{
    DCCILocalisation::bindStaticText (canvas);
    if (standalone)
    {
        const int selected = owner.getConsoleState()->channelFormat.load() + 1;
        formats.clear (juce::dontSendNotification);
        for (std::size_t i = 0; i < ChannelFormats::names.size(); ++i)
            formats.addItem (text (ChannelFormats::name (static_cast<int> (i))), static_cast<int> (i + 1));
        formats.setSelectedId (selected, juce::dontSendNotification);
    }
    for (int i = 0; i < DCCILocalisation::languageCount; ++i) languageButtons[static_cast<std::size_t> (i)].setToggleState (i == preferences.language(), juce::dontSendNotification);
    languages.setButtonText (text ("Languages") + "  /  " + juce::String::fromUTF8 (DCCILocalisation::nativeNames[preferences.language()]));
    timerCallback(); resized(); repaint();
}
void DCCISettingsPage::timerCallback()
{
    const bool showBridge = standalone || owner.isLogicHost() || owner.isLiveHost();
    if (bridgeVisible != showBridge)
    {
        bridgeVisible = showBridge;
        for (auto* c : std::initializer_list<juce::Component*> { &bridgeTitle, &bridgeDescription, &bridges }) c->setVisible (showBridge);
        resized();
    }
    clearCache.setEnabled (! owner.getPluginHost().isScanning());
    darkTheme.setToggleState (preferences.theme() == ConsoleTheme::Mode::dark, juce::dontSendNotification);
    lightTheme.setToggleState (preferences.light(), juce::dontSendNotification);
    goldTheme.setToggleState (preferences.theme() == ConsoleTheme::Mode::gold, juce::dontSendNotification);
    if (! standalone) return;
    analyzers.setToggleState (preferences.liveAnalyzers(), juce::dontSendNotification);
    monitoring.setToggleState (StandaloneServices::isMonitoring && StandaloneServices::isMonitoring(), juce::dontSendNotification);
    if (auto service = owner.getLinkService()) connection.setToggleState (service->isConnected(), juce::dontSendNotification);
    formats.setSelectedId (owner.getConsoleState()->channelFormat.load() + 1, juce::dontSendNotification);
}
void DCCISettingsPage::paint (juce::Graphics& g) { g.fillAll (ConsoleTheme::background()); }
void DCCISettingsPage::resized()
{
    viewport.setBounds (getLocalBounds());
    // The visible area is limited by the previous canvas size. Use the page
    // bounds so an initially small canvas can expand with the window.
    const auto width = juce::jmax (600, getWidth() - viewport.getScrollBarThickness());
    const auto left = juce::jmax (32, (width - 820) / 2), content = juce::jmin (820, width - 64);
    int y = 28;
    title.setBounds (left, y, content, 42); y += 72;
    cacheTitle.setBounds (left, y, content, 26); y += 32;
    cacheDescription.setBounds (left, y, content, 32); y += 42;
    clearCache.setBounds (left, y, juce::jmin (360, content), 38); y += 72;
    themeTitle.setBounds (left, y, content, 26); y += 32;
    themeDescription.setBounds (left, y, content, 28); y += 36;
    const int themeWidth = (content - 24) / 3;
    darkTheme.setBounds (left, y, themeWidth, 38);
    lightTheme.setBounds (left + themeWidth + 12, y, themeWidth, 38);
    goldTheme.setBounds (left + 2 * (themeWidth + 12), y, content - 2 * (themeWidth + 12), 38); y += 70;
    languages.setBounds (left, y, content, 40); y += 48;
    languageDescription.setBounds (left, y, content, 28); y += 38;
    for (auto& button : languageButtons)
    {
        button.setVisible (languagesExpanded);
        if (languagesExpanded) { button.setBounds (left + 12, y, content - 24, 34); y += 42; }
    }
    if (standalone)
    {
        y += 24; applicationTitle.setBounds (left, y, content, 26); y += 42;
        analyzers.setBounds (left, y, content, 38); y += 44;
        analyzerDescription.setBounds (left, y, content, 48); y += 62;
        audio.setBounds (left, y, content, 38); y += 50;
        monitoring.setBounds (left, y, (content - 12) / 2, 38);
        connection.setBounds (left + (content + 12) / 2, y, (content - 12) / 2, 38); y += 54;
        formatLabel.setBounds (left, y, (content - 12) / 2, 32);
        formats.setBounds (left + (content + 12) / 2, y, (content - 12) / 2, 32); y += 48;
        save.setBounds (left, y, (content - 12) / 2, 38); load.setBounds (left + (content + 12) / 2, y, (content - 12) / 2, 38); y += 52;
    }
    if (bridgeVisible)
    {
        y += 24; bridgeTitle.setBounds (left, y, content, 26); y += 34;
        bridgeDescription.setBounds (left, y, content, 56); y += 68;
        bridges.setBounds (left, y, juce::jmin (360, content), 40); y += 52;
    }
    status.setBounds (left, y + 12, content, 52);
    canvas.setSize (width, juce::jmax (viewport.getHeight(), y + 108));
}

