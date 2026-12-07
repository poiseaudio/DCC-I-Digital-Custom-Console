#include "UiBuildIdentity.h"
DCCI_UI_BUILD_IDENTITY (editor)
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "ConsoleLinkService.h"
#include "StandaloneServices.h"
#include "LinkControlsUI.h"
using DCCILocalisation::text;

DCCIAudioProcessorEditor::DCCIAudioProcessorEditor (DCCIAudioProcessor& processor)
    : AudioProcessorEditor (&processor), owner (processor), viewedHost (processor.getSharedPluginHost()),
      viewedChannel (processor.getChannelId()), navigator (processor.getChannelId(), [this] (std::uint64_t id) { showChannel (id); })
{
    loudnessButton.setComponentID ("loudnessPower");
    loudnessButton.getProperties().set ("DCCIKeepText", true);
    loudnessButton.onClick = [this]
    {
        const auto controls = ChannelRegistry::get().controls (viewedChannel);
        if (controls && controls->loudness.isOnline())
        {
            if (loudnessWindow) loudnessWindow->offline();
            else controls->setLoudnessOnline (false);
        }
        else showLoudness();
        updateLoudnessButton();
    };
    loudnessButton.setTooltip ("Turn loudness metering on or off. On opens the meter; Off stops analysis and hides its window.");
    addAndMakeVisible (loudnessButton);
    setOpaque (true); setLookAndFeel (&lookAndFeel); tooltips.setLookAndFeel (&lookAndFeel);
    setResizable (true, true); setResizeLimits (1120, 720, 4096, 2160);
    consoleTab.setComponentID ("consoleTab"); settingsTab.setComponentID ("settingsTab");
    consoleTab.onClick = [this] { showConsole(); };
    settingsTab.onClick = [this] { showSettings(); };
    layoutButton.setComponentID ("chainLayout");
    layoutButton.onClick = [this]
    { if (! preferences->setHorizontal (! preferences->horizontal())) historyStatus.setText (text (preferences->lastError()), juce::dontSendNotification); };
    undoButton.setComponentID ("undo"); redoButton.setComponentID ("redo"); masterBypassButton.setComponentID ("masterBypass");
    undoButton.onClick = [this] { requestHistory (true); }; redoButton.onClick = [this] { requestHistory (false); };
    masterBypassButton.onClick = [this] { viewedHost->setMasterBypassed (! viewedHost->isMasterBypassed()); updateMasterBypassButton(); };
    copyButton.onClick = [this] { copyChannel(); }; pasteButton.onClick = [this] { pasteChannel(); };
    copyButton.setTooltip ("Copy this channel's complete effect chain, settings and bypass states");
    pasteButton.setTooltip ("Replace the selected channel's effect chain with the copied chain");
    browserToggle.setComponentID ("browserToggle"); browserToggle.setToggleState (true, juce::dontSendNotification);
    browserToggle.setTooltip ("Open or close Plugin Browser. Loaded plugin interfaces stay open.");
    browserToggle.onClick = [this] { browserOpen = ! browserOpen; browserToggle.setToggleState (browserOpen, juce::dontSendNotification); resized(); };
    browserHeading.setText ("PLUGIN BROWSER", juce::dontSendNotification); browserHeading.setFont (ConsoleTheme::font (11.5f).withStyle ("Bold"));
    ConsoleTheme::labelStyle (browserHeading, true);
    trackLabel.setFont (ConsoleTheme::font (20.0f)); trackLabel.setEditable (false, true, false);
    trackLabel.setComponentID ("trackName");
    loadingChain.setText ("Loading effects...", juce::dontSendNotification);
    loadingChain.setComponentID ("chainLoading"); loadingChain.setFont (ConsoleTheme::font (13.0f));
    loadingChain.setInterceptsMouseClicks (false, false);
    loadingChain.setJustificationType (juce::Justification::centred); ConsoleTheme::labelStyle (loadingChain, true);
    addChildComponent (loadingChain);
    for (auto* label : { &trackLabel, &phaseLabel, &historyStatus, &connectionStatus }) label->getProperties().set ("DCCIKeepText", true);
    trackLabel.setTooltip ("Double-click to give this channel a custom DCC-I name");
    trackLabel.onTextChange = [this] { ChannelRegistry::get().setManualName (viewedChannel, trackLabel.getText()); };
    phaseLabel.setFont (ConsoleTheme::font (9.5f)); ConsoleTheme::labelStyle (phaseLabel, true);
    phaseLabel.setComponentID ("channelFormat");
    connectionStatus.setFont (ConsoleTheme::font (9.5f)); ConsoleTheme::labelStyle (connectionStatus, true);
    connectionStatus.setComponentID ("connectionStatus");
    connectionStatus.setJustificationType (juce::Justification::centredRight);
    historyStatus.setFont (ConsoleTheme::font (9.5f)); ConsoleTheme::labelStyle (historyStatus, true);
    inputMeter.setTooltip ("Input peak meter. Yellow at -6 dBFS; red clip indicator at 0 dBFS. Click to reset.");
    inputMeter.onClearClips = [this] { if (auto service = owner.getLinkService()) service->clearClips (viewedChannel); };
    outputStrip.clearClips = [this] (std::uint64_t id) { if (auto service = owner.getLinkService()) service->clearClips (id); };
    for (auto* child : std::initializer_list<juce::Component*> { &consoleTab, &settingsTab, &undoButton, &redoButton, &masterBypassButton,
            &copyButton, &pasteButton, &browserToggle, &browserHeading, &trackLabel, &phaseLabel, &connectionStatus, &historyStatus, &layoutButton, &navigator, &outputStrip, &inputMeter }) addAndMakeVisible (child);
    viewedHost->addChangeListener (this);
    browser = std::make_unique<PluginBrowser> (*viewedHost);
    hostedEditor = std::make_unique<HostedEditorContainer> (*viewedHost, viewedChannel);
    addAndMakeVisible (*browser); addAndMakeVisible (*hostedEditor);
    settingsPage = std::make_unique<DCCISettingsPage> (*preferences, owner, [this]
    {
        juce::String error; const bool ok = viewedHost->clearPluginCache (error);
        if (browser) browser->refreshCatalogue();
        return ok ? juce::String ("Cache cleared; scan to rebuild") : error;
    });
    addChildComponent (*settingsPage);
    ChannelRegistry::get().addChangeListener (this);
    for (auto* c : std::initializer_list<juce::Component*> { &undoButton, &redoButton, &masterBypassButton, &phaseLabel, &layoutButton }) c->getProperties().set ("DCCIKeepTooltip", true);
    layoutButton.getProperties().set ("DCCIKeepText", true);
    preferences->addChangeListener (this);
    navigator.onJumpToPlugin = [this] (std::uint64_t channel, std::uint64_t effect)
    { showConsole(); showChannel (channel); pendingPluginJump = effect; tryPendingJump(); };
    navigator.onJumpToPluginIndex = [this] (std::uint64_t channel, int index, const juce::String& name)
    { showConsole(); showChannel (channel); pendingJumpIndex = std::pair { index, name }; tryPendingJump(); };
    setWantsKeyboardFocus (true);
    const auto size = owner.getLastEditorSize(); notifiedSize = size; setSize (size.x, size.y); initialisingSize = false;
    refreshLanguage(); updatePageVisibility();
    showChannel (viewedChannel); timerCallback(); startTimerHz (15);
}

DCCIAudioProcessorEditor::~DCCIAudioProcessorEditor()
{
    loudnessWindow.reset();
    tooltips.detachOwner();
    cancelPendingUpdate();
    stopTimer(); preferences->removeChangeListener (this); ChannelRegistry::get().removeChangeListener (this); viewedHost->removeChangeListener (this);
    if (notifiedSize != owner.getLastEditorSize()) owner.notifyEditorSizeChanged();
    settingsPage.reset(); hostedEditor.reset(); browser.reset(); viewedHost.reset(); setLookAndFeel (nullptr);
}
void DCCIAudioProcessorEditor::showChannel (std::uint64_t id)
{
    const auto channel = ChannelRegistry::get().find (id); if (! channel) return;
    auto target = ChannelRegistry::get().findHost (id, channel->bank); if (! target) return;
    if (id != viewedChannel || target != viewedHost)
    {
        loudnessWindow.reset();
        hostedEditor.reset(); viewedHost->removeChangeListener (this);
        if (browser) browser->setHost (*target);
        viewedHost = std::move (target); viewedChannel = id; viewedHost->addChangeListener (this);
        pendingPluginJump = 0; pendingJumpIndex.reset();
        // Paint selection/chrome before third-party editor factories run. Fast
        // track clicks coalesce to the latest target without keeping extra DSP.
        channelBuildNotBefore = juce::Time::getMillisecondCounterHiRes() + 16.0;
        triggerAsyncUpdate(); updatePageVisibility(); resized();
    }
    if (! trackLabel.isBeingEdited()) trackLabel.setText (DCCILocalisation::channelName (*channel), juce::dontSendNotification);
    displayedGroup = channel->group;
    navigator.setSelectedChannel (id);
    inputMeter.setState (ChannelRegistry::get().controls (id)); outputStrip.setChannel (id);
    if (auto service = owner.getLinkService()) service->watch (id);
    updateHistoryButtons(); updateMasterBypassButton(); repaint();
}
void DCCIAudioProcessorEditor::handleAsyncUpdate()
{
    if (buildingChannel || hostedEditor) return;
    const auto defer = [this] (int delay)
    {
        if (channelBuildTimerPending) return;
        channelBuildTimerPending = true;
        juce::Component::SafePointer<DCCIAudioProcessorEditor> safe (this);
        juce::Timer::callAfterDelay (delay, [safe]
        { if (safe) { safe->channelBuildTimerPending = false; safe->triggerAsyncUpdate(); } });
    };
    // Leave a normal paint interval after selection. Opening native views
    // while a jump menu is active can also steal its focus, so wait for it.
    if (isCurrentlyBlockedByAnotherModalComponent()) { defer (30); return; }
    const auto remaining = channelBuildNotBefore - juce::Time::getMillisecondCounterHiRes();
    if (remaining > 0) { defer (juce::jmax (1, static_cast<int> (std::ceil (remaining)))); return; }
    buildingChannel = true;
    const auto target = viewedHost; const auto id = viewedChannel;
    juce::Component::SafePointer<DCCIAudioProcessorEditor> safe (this);
    auto editor = std::make_unique<HostedEditorContainer> (*target, id);
    if (! safe) return;
    buildingChannel = false;
    if (target != viewedHost || id != viewedChannel)
    { triggerAsyncUpdate(); return; }
    hostedEditor = std::move (editor); addAndMakeVisible (*hostedEditor);
    updatePageVisibility(); resized(); tryPendingJump(); repaint();
}
void DCCIAudioProcessorEditor::tryPendingJump()
{
    if (! hostedEditor) return;
    if (pendingPluginJump != 0)
    { const auto id = pendingPluginJump; pendingPluginJump = 0; hostedEditor->jumpToPlugin (id); }
    if (! pendingJumpIndex || viewedHost->isBusy()) return;
    if (const auto state = ChannelRegistry::get().controls (viewedChannel); state && ! state->remoteReady.load()) return;
    const auto [index, expected] = *pendingJumpIndex; pendingJumpIndex.reset();
    if (index >= 0 && index < viewedHost->getNumPlugins() && viewedHost->getPluginName (index) == expected)
        hostedEditor->jumpToPlugin (viewedHost->getPluginId (index));
    else historyStatus.setText (text ("Effect chain changed. Choose an effect again."), juce::dontSendNotification);
}
void DCCIAudioProcessorEditor::timerCallback()
{
    updateLoudnessButton();
    if (hostedEditor && ! settingsOpen) hostedEditor->refreshMeters();
    const auto restored = owner.getLastEditorSize();
    if (! initialisingSize && restored != juce::Point<int> { getWidth(), getHeight() })
    { initialisingSize = true; setSize (restored.x, restored.y); initialisingSize = false; notifiedSize = restored; }
    if (! initialisingSize && notifiedSize != owner.getLastEditorSize()
        && juce::Time::getMillisecondCounterHiRes() - sizeChangedAt > 400.0)
    { notifiedSize = owner.getLastEditorSize(); owner.notifyEditorSizeChanged(); }
    if (const auto samples = viewedHost->getLatencySamples(); samples != tooltipLatency)
    {
        tooltipLatency = samples;
        phaseLabel.setTooltip (DCCILocalisation::format ("Hosted latency compensation: {0} samples", juce::String (samples)));
    }
    if (const auto channel = ChannelRegistry::get().find (viewedChannel))
    {
        // The mark is painted by this parent, outside the child controls.
        // Keep its value and invalidation together for partial redraws.
        if (displayedGroup != channel->group)
        {
            displayedGroup = channel->group;
            if (! settingsOpen) repaint (processorHeader);
        }
        if (! trackLabel.isBeingEdited()) trackLabel.setText (DCCILocalisation::channelName (*channel), juce::dontSendNotification);
    }
    if (auto controls = ChannelRegistry::get().controls (viewedChannel)) if (browser) browser->setCanLoad (controls->remoteReady.load());
    const auto count = viewedHost->getNumPlugins();
    const auto state = ChannelRegistry::get().controls (viewedChannel);
    const int format = state ? state->channelFormat.load() : ChannelFormats::stereo;
    phaseLabel.setText (text (ChannelFormats::name (format)) + " / " + juce::String (count)
        + " " + text (count == 1 ? "PROCESSOR" : "PROCESSORS"), juce::dontSendNotification);
    phaseLabel.setTooltip (DCCILocalisation::format ("Hosted latency compensation: {0} samples", juce::String (tooltipLatency)) + "\n"
        + text ("Speaker order:") + " " + ChannelFormats::channelOrder (format));
    if (displayedFormat != format) { displayedFormat = format; resized(); }
    connectionStatus.setText ({}, juce::dontSendNotification);
    const bool ready = ! state || state->remoteReady.load();
    const bool waiting = ! settingsOpen && (! hostedEditor || (! ready && count == 0));
    if (loadingChain.isVisible() != waiting)
    { loadingChain.setVisible (waiting); if (waiting) loadingChain.toFront (false); }
    if (state && ! ready && state->remoteError.isNotEmpty()) historyStatus.setText (text (state->remoteError), juce::dontSendNotification);
    copyButton.setEnabled (ready && ! viewedHost->isBusy()); pasteButton.setEnabled (ready && ! viewedHost->isBusy() && ChannelRegistry::get().hasCopiedEffects());
    updateHistoryButtons(); updateMasterBypassButton();
    tryPendingJump();
}
void DCCIAudioProcessorEditor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &preferences.get()) { refreshLanguage(); return; }
    if (! ChannelRegistry::get().find (viewedChannel)) showChannel (owner.getChannelId());
    timerCallback();
}
void DCCIAudioProcessorEditor::updateHistoryButtons()
{
    undoButton.setEnabled (viewedHost->canUndo()); redoButton.setEnabled (viewedHost->canRedo());
    undoButton.setTooltip (text ("Undo") + " " + text (viewedHost->getUndoDescription()) + " (Cmd/Ctrl+Z)");
    redoButton.setTooltip (text ("Redo") + " " + text (viewedHost->getRedoDescription()) + " (Cmd/Ctrl+Shift+Z)");
}
void DCCIAudioProcessorEditor::updateMasterBypassButton()
{
    masterBypassButton.setToggleState (viewedHost->isMasterBypassed(), juce::dontSendNotification);
    masterBypassButton.setTooltip (text (viewedHost->isMasterBypassed() ? "Enable the effect chain on" : "Bypass the effect chain on") + " " + trackLabel.getText());
    masterBypassButton.setEnabled (! viewedHost->isBusy());
}
void DCCIAudioProcessorEditor::requestHistory (bool undo)
{
    if (undo ? ! viewedHost->canUndo() : ! viewedHost->canRedo()) return;
    juce::Component::SafePointer<DCCIAudioProcessorEditor> safe (this);
    auto* target = viewedHost.get();
    auto complete = [safe, target] (bool ok, const juce::String& error)
    { if (safe && safe->viewedHost.get() == target) { safe->historyStatus.setText (ok ? "" : text (error), juce::dontSendNotification); safe->timerCallback(); } };
    if (undo) viewedHost->undoAsync (std::move (complete)); else viewedHost->redoAsync (std::move (complete));
}
void DCCIAudioProcessorEditor::copyChannel()
{
    if (viewedHost->isBusy()) return;
    ChannelRegistry::get().copyEffects (viewedHost->createState(), trackLabel.getText());
    historyStatus.setText (text ("Channel copied"), juce::dontSendNotification);
}
void DCCIAudioProcessorEditor::pasteChannel()
{
    const auto state = ChannelRegistry::get().copiedEffects(); if (! state || viewedHost->isBusy()) return;
    juce::Component::SafePointer<DCCIAudioProcessorEditor> safe (this);
    auto* target = viewedHost.get();
    viewedHost->pasteEffectsAsync (state->state, [safe, target] (bool ok, const juce::String& error)
    { if (safe && safe->viewedHost.get() == target) safe->historyStatus.setText (text (ok ? "Channel replaced" : error), juce::dontSendNotification); });
}
void DCCIAudioProcessorEditor::showSettings() { settingsOpen = true; updatePageVisibility(); resized(); repaint(); }
void DCCIAudioProcessorEditor::showConsole() { settingsOpen = false; updatePageVisibility(); resized(); repaint(); }
void DCCIAudioProcessorEditor::updatePageVisibility()
{
    consoleTab.setToggleState (! settingsOpen, juce::dontSendNotification);
    settingsTab.setToggleState (settingsOpen, juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &navigator, &outputStrip, &inputMeter, &trackLabel, &phaseLabel,
            &historyStatus, &copyButton, &pasteButton, &browserHeading, &browserToggle }) c->setVisible (! settingsOpen);
    if (browser) browser->setVisible (! settingsOpen && browserOpen);
    if (hostedEditor) hostedEditor->setVisible (! settingsOpen);
    loadingChain.setVisible (! settingsOpen && ! hostedEditor);
    if (settingsPage) settingsPage->setVisible (settingsOpen);
    layoutButton.setVisible (! settingsOpen);
}
void DCCIAudioProcessorEditor::refreshLanguage()
{
    lookAndFeel.refreshColours(); sendLookAndFeelChange();
    tooltips.sendLookAndFeelChange();
    loadingChain.setColour (juce::Label::backgroundColourId, ConsoleTheme::panel());
    // This binds only DCC-I chrome; HostedEditorContainer marks each native
    // editor subtree so third-party labels are never traversed.
    DCCILocalisation::bindStaticText (*this);
    layoutButton.setButtonText (text (preferences->horizontal() ? "Horizontal" : "Vertical"));
    layoutButton.setToggleState (preferences->horizontal(), juce::dontSendNotification);
    layoutButton.setTooltip (text ("Switch the effect layout in every DCC-I window"));
    if (settingsPage) settingsPage->refreshLanguage();
    timerCallback(); repaint();
}
bool DCCIAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    for (auto* focus = juce::Component::getCurrentlyFocusedComponent(); focus && focus != this; focus = focus->getParentComponent())
        if (dynamic_cast<juce::TextEditor*> (focus)) return false;
    if (DCCIControlKeys::keyPressed (key)) return true;
    if (! key.getModifiers().isCommandDown() || key.getModifiers().isAltDown()) return false;
    if (key.getKeyCode() == 'z' || key.getKeyCode() == 'Z') { requestHistory (! key.getModifiers().isShiftDown()); return true; }
    if ((key.getKeyCode() == 'y' || key.getKeyCode() == 'Y') && ! key.getModifiers().isShiftDown()) { requestHistory (false); return true; }
    return false;
}
void DCCIAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (ConsoleTheme::background());
    g.setColour (ConsoleTheme::border()); g.drawHorizontalLine (71, 0, static_cast<float> (getWidth()));
    g.drawVerticalLine (115, 19, 54);
    // Poise Audio mark: one level line, a small square and a restrained wave.
    g.setColour (ConsoleTheme::text()); g.fillRect (32, 28, 45, 3); g.fillRect (82, 28, 3, 3);
    juce::Path wave; wave.startNewSubPath (33, 44); wave.cubicTo (49, 30, 63, 57, 84, 44);
    g.strokePath (wave, juce::PathStrokeType (2.8f));
    g.setFont (ConsoleTheme::font (24.0f)); g.drawText ("D C C - I", 143, 12, 155, 36, juce::Justification::centredLeft);
    g.setFont (ConsoleTheme::font (8.5f)); g.setColour (ConsoleTheme::secondary());
    g.drawText ("Digital Custom Console", 145, 44, 163, 13, juce::Justification::centredLeft);
    const auto channels = ChannelRegistry::get().all();
    const bool connected = ! juce::JUCEApplicationBase::isStandaloneApp() || std::any_of (channels.begin(), channels.end(), [] (const auto& c) { return c.remote; });
    g.setColour (connected ? ConsoleTheme::green() : ConsoleTheme::secondary()); g.fillEllipse (static_cast<float> (connectionStatus.getX() - 10), 33, 6, 6);
    g.setColour (ConsoleTheme::border()); g.drawVerticalLine (masterBypassButton.getX() - 8, 20, 53);
    if (settingsOpen) return;
    int number = 1;
    if (const auto channel = ChannelRegistry::get().find (viewedChannel))
    {
        const auto rows = ChannelRegistry::get().list (channel->bank);
        for (int i = 0; i < static_cast<int> (rows.size()); ++i) if (rows[static_cast<std::size_t> (i)].id == viewedChannel) number = i + 1;
        if (displayedGroup > 0)
        { g.setColour (juce::Colour (ConsoleMath::groupColours[static_cast<std::size_t> (displayedGroup - 1)])); g.fillRect (processorHeader.getX() + 15, processorHeader.getY() + 17, 3, 34); }
    }
    g.setColour (ConsoleTheme::text());
    const auto channelCaption = text ("CH");
    const juce::Font numberFont (ConsoleTheme::font (20.0f));
    const auto captionFont = DCCILocalisation::readableFont (numberFont, channelCaption);
    const int captionWidth = juce::GlyphArrangement::getStringWidthInt (captionFont, channelCaption);
    const int gap = juce::GlyphArrangement::getStringWidthInt (numberFont, " ");
    const int x = processorHeader.getX() + 33, y = processorHeader.getY() + 10;
    g.setFont (captionFont); g.drawText (channelCaption, x, y, captionWidth, 30, juce::Justification::centredLeft);
    g.setFont (numberFont); g.drawText (juce::String (number).paddedLeft ('0', 2), x + captionWidth + gap, y,
                                     juce::jmax (1, 73 - captionWidth - gap), 30, juce::Justification::centredLeft);
    g.setColour (ConsoleTheme::border()); g.drawHorizontalLine (browserHeader.getY(), static_cast<float> (browserHeader.getX()), static_cast<float> (browserHeader.getRight()));
}
void DCCIAudioProcessorEditor::resized()
{
    if (! initialisingSize)
    {
        const juce::Point<int> size { getWidth(), getHeight() };
        if (size != owner.getLastEditorSize())
        { owner.rememberEditorSize (size.x, size.y); sizeChangedAt = juce::Time::getMillisecondCounterHiRes(); }
    }
    auto area = getLocalBounds(); auto top = area.removeFromTop (72);
    if (settingsPage) settingsPage->setBounds (area);
    top.removeFromLeft (316); consoleTab.setBounds (top.removeFromLeft (115).reduced (0, 12)); top.removeFromLeft (15);
    settingsTab.setBounds (top.removeFromLeft (105).reduced (0, 12));
    layoutButton.setBounds (570, 20, 155, 32);
    loudnessButton.setBounds (738, 20, 197, 32);
    masterBypassButton.setBounds (getWidth() - 65, 14, 43, 43); redoButton.setBounds (getWidth() - 120, 18, 36, 36); undoButton.setBounds (getWidth() - 165, 18, 36, 36);
    connectionStatus.setBounds (0, 0, 0, 0);
    navigator.setBounds (area.removeFromLeft (280));
    auto bottom = area.removeFromBottom (browserOpen ? 276 : 36);
    browserHeader = bottom.removeFromTop (36);
    browserToggle.setBounds (browserHeader.getX() + 11, browserHeader.getY() + 5, 24, 25);
    browserHeading.setBounds (browserHeader.getX() + 37, browserHeader.getY() + 5, 220, 25);
    if (browser) { browser->setVisible (browserOpen && ! settingsOpen); browser->setBounds (bottom); }
    const auto controls = ChannelRegistry::get().controls (viewedChannel);
    outputStrip.setBounds (area.removeFromRight (controls && controls->numChannels() > 2 ? 174 : 116));
    processorHeader = area.removeFromTop (70);
    auto header = processorHeader.reduced (16, 13);
    pasteButton.setBounds (header.removeFromRight (116).removeFromTop (31)); header.removeFromRight (8);
    copyButton.setBounds (header.removeFromRight (112).removeFromTop (31)); header.removeFromRight (18);
    inputMeter.setBounds (header.removeFromRight (188).withHeight (42));
    trackLabel.setBounds (processorHeader.getX() + 110, processorHeader.getY() + 8, juce::jmax (90, header.getRight() - processorHeader.getX() - 119), 32);
    phaseLabel.setBounds (processorHeader.getX() + 34, processorHeader.getY() + 39, 195, 18);
    historyStatus.setBounds (processorHeader.getX() + 220, processorHeader.getY() + 44, juce::jmax (0, processorHeader.getWidth() - 250), 16);
    if (hostedEditor) hostedEditor->setBounds (area);
    loadingChain.setBounds (area);
}

void DCCIAudioProcessorEditor::showLoudness()
{
    auto controls = ChannelRegistry::get().controls (viewedChannel);
    if (! controls) return;
    if (! loudnessWindow) loudnessWindow = std::make_unique<DCCILoudnessWindow> (controls, *this, trackLabel.getText());
    loudnessWindow->present(); updateLoudnessButton();
}
void DCCIAudioProcessorEditor::updateLoudnessButton()
{
    const auto controls = ChannelRegistry::get().controls (viewedChannel);
    const bool on = controls && controls->loudness.isOnline();
    loudnessButton.setButtonText (text (on ? "Loudness Meter On" : "Loudness Meter Off"));
    loudnessButton.setToggleState (on, juce::dontSendNotification);
}
