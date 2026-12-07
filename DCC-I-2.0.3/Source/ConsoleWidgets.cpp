#include "ConsoleWidgets.h"
#include "ChannelRegistry.h"
#include "PluginHost.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include "Localisation.h"
using DCCILocalisation::text;

ConsoleOutputStrip::ConsoleOutputStrip()
{
    trimLabel.setText ("TRIM", juce::dontSendNotification);
    trimLabel.setJustificationType (juce::Justification::centred);
    trimLabel.setFont (ConsoleTheme::font (11.0f));
    trimLabel.setComponentID ("outputTrimLabel");
    solo.setComponentID ("solo"); mute.setComponentID ("mute");
    solo.setTooltip ("Solo this channel; group members follow when Solo is enabled in Link group");
    mute.setTooltip ("Mute this channel; group members follow when Mute is enabled in Link group");
    solo.onClick = [this] { if (state) ChannelRegistry::get().setControl (channelId, ConsoleMath::solo, state->displayed (ConsoleMath::solo) < .5f ? 1.0f : 0.0f); };
    mute.onClick = [this] { if (state) ChannelRegistry::get().setControl (channelId, ConsoleMath::mute, state->displayed (ConsoleMath::mute) < .5f ? 1.0f : 0.0f); };
    groupLink.setComponentID ("groupLink");
    groupLink.setTooltip ("Choose which controls are linked across this channel's DCC-I group");
    groupLink.onClick = [this] { showGroupLinks(); };
    groupLinkBypass.setComponentID ("groupLinkBypass");
    groupLinkBypass.setTooltip ("Temporarily Bypass Group Link\nSuspend this channel's group links without changing their settings.");
    groupLinkBypass.onClick = [this]
    {
        if (const auto channel = ChannelRegistry::get().find (channelId))
        {
            ChannelRegistry::get().setGroupLinkBypassed (channelId, ! channel->groupLinkBypassed);
            timerCallback();
        }
    };
    fader.setComponentID ("outputFader");
    fader.onDragStart = [this] { beginOutputGesture(); };
    fader.onDragEnd = [this] { finishOutputGesture(); };
    fader.onValueChange = [this] { changeOutput(); };
    pan.setComponentID ("pan"); pan.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    pan.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0); pan.setRange (-1, 1, .001); pan.setDoubleClickReturnValue (true, 0);
    pan.setTooltip ("Stereo Balance. Double-click to reset.");
    pan.onValueChange = [this] { if (state && ! refreshing) ChannelRegistry::get().setControl (channelId, ConsoleMath::pan, static_cast<float> (pan.getValue())); };
    pan.onDragStart = [this] { beginNativeGesture (ConsoleMath::pan, nativePanGestures); };
    pan.onDragEnd = [this] { finishNativeGesture (ConsoleMath::pan, nativePanGestures); };
    level.setJustificationType (juce::Justification::centred); level.setFont (ConsoleTheme::font (13.0f));
    panLabel.setJustificationType (juce::Justification::centred); panLabel.setFont (ConsoleTheme::font (9.0f));
    ConsoleTheme::labelStyle (panLabel, true);
    for (auto* child : std::initializer_list<juce::Component*> { &trimLabel, &solo, &mute, &groupLink, &groupLinkBypass, &fader, &meter, &pan, &level, &panLabel }) addAndMakeVisible (child);
    meter.setTooltip ("Post-fader output peak meter. Red above 0 dBFS; click to clear the clip latch.");
    meter.onClearClips = [this] { if (clearClips) clearClips (channelId); };
    for (auto* c : std::initializer_list<juce::Component*> { &pan, &fader }) c->getProperties().set ("DCCIKeepTooltip", true);
    for (auto* c : { &panLabel, &level }) c->getProperties().set ("DCCIKeepText", true);
    DCCILocalisation::bindStaticText (*this); startTimerHz (30);
}

ConsoleOutputStrip::~ConsoleOutputStrip()
{
    finishOutputGesture();
    finishNativeGesture (ConsoleMath::pan, nativePanGestures);
}

void ConsoleOutputStrip::beginNativeGesture (unsigned control, std::vector<std::weak_ptr<ConsoleState>>& edits)
{
    if (! edits.empty() || ! state || ! state->linked.load() || ! state->nativeFader.load()) return;
    const auto source = ChannelRegistry::get().find (channelId);
    if (! source) return;
    const auto flag = control == ConsoleMath::nativeOutput ? ConsoleMath::output : control;
    const bool grouped = source->group > 0 && ! source->groupLinkBypassed && (source->linkMask & flag) != 0;
    for (const auto& row : ChannelRegistry::get().list (source->bank))
    {
        if (row.id != channelId && (! grouped || row.groupLinkBypassed || row.group != source->group
            || row.hostNamespaceOrder != source->hostNamespaceOrder || row.endpoint != source->endpoint)) continue;
        if (auto controls = ChannelRegistry::get().controls (row.id); controls && controls->linked.load() && controls->nativeFader.load() && controls->gesture)
        { controls->gesture (control, true); edits.push_back (controls); }
    }
}
void ConsoleOutputStrip::finishNativeGesture (unsigned control, std::vector<std::weak_ptr<ConsoleState>>& edits)
{
    for (auto& weak : std::exchange (edits, {})) if (auto controls = weak.lock()) if (controls->gesture) controls->gesture (control, false);
}

void ConsoleOutputStrip::beginOutputGesture()
{
    if (state && state->linked.load() && state->nativeFader.load())
    { beginNativeGesture (ConsoleMath::nativeOutput, nativeOutputGestures); return; }
    if (! outputGestureHost.expired() || ! state || state->linked.load()) return;
    auto& registry = ChannelRegistry::get();
    const auto source = registry.find (channelId);
    if (! source) return;
    auto host = registry.findHost (channelId, source->bank);
    if (! host || ! host->beginConsoleGesture()) return;
    outputGestureHost = host;
    const bool grouped = source->group > 0 && ! source->groupLinkBypassed && (source->linkMask & ConsoleMath::output) != 0;
    for (const auto& channel : registry.list (source->bank))
    {
        if (channel.id != channelId && (! grouped || channel.groupLinkBypassed || channel.group != source->group
            || channel.hostNamespaceOrder != source->hostNamespaceOrder || channel.endpoint != source->endpoint)) continue;
        if (auto controls = registry.controls (channel.id); controls && ! controls->linked.load())
            outputEdits.push_back ({ channel.id, controls, controls->outputDb.load(), controls->outputDb.load() });
    }
}

void ConsoleOutputStrip::changeOutput()
{
    if (! state || refreshing) return;
    // Keyboard/accessibility setters do not always send JUCE drag callbacks.
    const bool discrete = outputGestureHost.expired() && nativeOutputGestures.empty();
    if (discrete) beginOutputGesture();
    ChannelRegistry::get().setControl (channelId, state->linked.load() && state->nativeFader.load() ? ConsoleMath::nativeOutput : ConsoleMath::output, static_cast<float> (fader.getValue()));
    if (discrete) finishOutputGesture();
}

void ConsoleOutputStrip::finishOutputGesture()
{
    finishNativeGesture (ConsoleMath::nativeOutput, nativeOutputGestures);
    auto host = outputGestureHost.lock();
    outputGestureHost.reset();
    auto edits = std::exchange (outputEdits, {});
    if (! host) return;
    for (auto& edit : edits)
        if (auto controls = edit.controls.lock()) edit.after = controls->outputDb.load();
    std::erase_if (edits, [] (const auto& edit) { return std::abs (edit.before - edit.after) < 1.0e-6f; });
    if (edits.empty()) { host->finishConsoleGesture(); return; }
    host->finishConsoleGesture ([edits = std::move (edits)] (bool undo, juce::String& error)
    {
        auto& registry = ChannelRegistry::get();
        // Check every surviving target before applying any value. A later DAW
        // link must never turn a DCC-I Undo into a mixer command.
        for (const auto& edit : edits)
            if (auto controls = edit.controls.lock(); controls && registry.controls (edit.id) == controls)
                if (controls->linked.load())
                { error = "Unlink the affected channels before undoing or redoing this fader edit."; return false; }
        for (const auto& edit : edits)
            if (auto controls = edit.controls.lock(); controls && registry.controls (edit.id) == controls)
            {
                const float value = undo ? edit.before : edit.after;
                // Restore each captured value directly; reapplying a group
                // delta would move its peers twice and lose clamped balances.
                if (controls->change) controls->change (ConsoleMath::output, value);
                else controls->setLocal (ConsoleMath::output, value);
            }
        registry.sendChangeMessage();
        return true;
    });
}

void ConsoleOutputStrip::setChannel (std::uint64_t id)
{
    finishOutputGesture();
    finishNativeGesture (ConsoleMath::pan, nativePanGestures);
    channelId = id; state = ChannelRegistry::get().controls (id); meter.setState (state); timerCallback();
}

void ConsoleOutputStrip::timerCallback()
{
    if (! state) return;
    const juce::ScopedValueSetter<bool> guard (refreshing, true);
    const bool native = false;
    if (paintedNativeScale != native) { paintedNativeScale = native; repaint(); }
    const auto capabilities = state->dawCapabilities.load();
    fader.useNativeScale (native, state->dawDefaultPosition.load());
    const auto linkText = text ("Link group");
    if (groupLink.getButtonText() != linkText) groupLink.setButtonText (linkText);
    const auto status = ChannelRegistry::get().groupPluginStatus();
    const auto linkTip = text ("Choose which controls are linked across this channel's DCC-I group")
        + (status.isNotEmpty() ? "\n" + text (status) : juce::String());
    if (groupLink.getTooltip() != linkTip) groupLink.setTooltip (linkTip);
    const auto bypassTip = text ("Temporarily Bypass Group Link") + "\n"
        + text ("Suspend this channel's group links without changing their settings.");
    if (groupLinkBypass.getTooltip() != bypassTip) groupLinkBypass.setTooltip (bypassTip);
    if (! fader.isMouseButtonDown()) fader.setValue (state->displayed (native ? ConsoleMath::nativeOutput : ConsoleMath::output), juce::dontSendNotification);
    if (! pan.isMouseButtonDown()) pan.setValue (state->displayed (ConsoleMath::pan), juce::dontSendNotification);
    const auto db = native ? state->dawDb.load() : static_cast<float> (fader.getValue());
    level.setText (db <= (native ? -100.0f : -60.0f) ? juce::String ("-inf dB") : juce::String (db, 1) + " dB", juce::dontSendNotification);
    fader.setEnabled (! native || (state->bridgeAvailable.load() && (capabilities & 1u) != 0));
    fader.setTooltip (text ("Output Trim. Double-click to reset."));
    const bool illuminated = ! state->mute.load() && ! state->soloBlocked.load();
    if (static_cast<bool> (fader.getProperties()["trimIlluminated"]) != illuminated)
    { fader.getProperties().set ("trimIlluminated", illuminated); fader.repaint(); }
    ConsoleTheme::labelStyle (trimLabel, true);
    const auto p = static_cast<float> (pan.getValue());
    panLabel.setText (std::abs (p) < .005f ? text ("CENTRE") : juce::String (static_cast<int> (std::abs (p) * 100)) + (p < 0 ? " L" : " R"), juce::dontSendNotification);
    pan.setEnabled ((state->numChannels() > 1 || state->linked.load()) && (! native || (state->bridgeAvailable.load() && (capabilities & 2u) != 0)));
    pan.setTooltip (text ("Stereo Balance. Double-click to reset."));
    solo.setToggleState (state->displayed (ConsoleMath::solo) > .5f, juce::dontSendNotification);
    mute.setToggleState (state->displayed (ConsoleMath::mute) > .5f, juce::dontSendNotification);
    solo.setEnabled (! native || (state->bridgeAvailable.load() && (capabilities & 4u) != 0));
    mute.setEnabled (! native || (state->bridgeAvailable.load() && (capabilities & 8u) != 0));
    if (const auto c = ChannelRegistry::get().find (channelId))
    {
        groupLink.setEnabled (c->group > 0);
        groupLink.setToggleState (c->linkMask != 0 && ! c->groupLinkBypassed, juce::dontSendNotification);
        groupLinkBypass.setEnabled (c->group > 0 && c->linkMask != 0);
        groupLinkBypass.setToggleState (c->groupLinkBypassed, juce::dontSendNotification);
    }
}

void ConsoleOutputStrip::paint (juce::Graphics& g)
{
    g.fillAll (ConsoleTheme::panel());
    g.setColour (ConsoleTheme::border()); g.drawVerticalLine (0, 0, static_cast<float> (getHeight()));
    g.setFont (ConsoleTheme::font (10.0f));
    const float endPadding = static_cast<float> (ConsoleTheme::faderEndPadding);
    const float y = static_cast<float> (faderArea.getY()) + endPadding;
    const float h = static_cast<float> (faderArea.getHeight()) - 2.0f * endPadding;
    const bool native = false;
    if (native)
        for (const float percentage : { 100.0f, 75.0f, 50.0f, 25.0f, 0.0f })
        {
            const auto position = y + (1 - percentage / 100) * h;
            g.setColour (ConsoleTheme::secondary());
            g.drawText (juce::String (static_cast<int> (percentage)) + "%", 2, static_cast<int> (position) - 7, 32, 14, juce::Justification::centredRight);
            g.setColour (ConsoleTheme::border()); g.drawHorizontalLine (static_cast<int> (position), 34.0f, 38.0f);
        }
    else for (const float db : { 12.0f, 6.0f, 0.0f, -6.0f, -12.0f, -24.0f, -36.0f, -60.0f })
    {
        const float position = y + (1.0f - ConsoleMath::position (db)) * h;
        g.setColour (ConsoleTheme::secondary());
        g.drawText ((db > 0 ? "+" : "") + juce::String (static_cast<int> (db)), 5, static_cast<int> (position) - 7, 27, 14, juce::Justification::centredRight);
        g.setColour (ConsoleTheme::border()); g.drawHorizontalLine (static_cast<int> (position), 33.0f, 38.0f);
    }
}

void ConsoleOutputStrip::resized()
{
    auto area = getLocalBounds().reduced (10, 10);
    trimLabel.setBounds (area.removeFromTop (30)); area.removeFromTop (8);
    pan.setBounds ((getWidth() - 60) / 2, area.getY(), 60, 58); area.removeFromTop (58);
    panLabel.setBounds (area.removeFromTop (16));
    level.setBounds (area.removeFromTop (24)); area.removeFromTop (4);
    auto bottom = area.removeFromBottom (64);
    auto switches = bottom.removeFromTop (29);
    solo.setBounds (switches.removeFromLeft ((switches.getWidth() - 5) / 2)); switches.removeFromLeft (5); mute.setBounds (switches);
    bottom.removeFromTop (6);
    auto links = bottom.removeFromTop (27);
    const int available = juce::jmax (0, links.getWidth() - 4);
    groupLink.setBounds (links.removeFromLeft (juce::roundToInt (available * .75)));
    links.removeFromLeft (4); groupLinkBypass.setBounds (links);
    faderArea = area;
    fader.setBounds (38, area.getY(), 32, area.getHeight());
    // Slider thumb travel and output meter share exactly the same ruler.
    meter.setBounds (75, area.getY(), getWidth() - 91,
        juce::jmax (1, area.getHeight() - ConsoleTheme::faderEndPadding
            + (state && state->numChannels() > 2 ? 12 : 0)));
}

void ConsoleOutputStrip::showGroupLinks()
{
    const auto channel = ChannelRegistry::get().find (channelId);
    if (! channel || channel->group == 0) return;
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    menu.addSectionHeader (text ("GROUP") + " " + juce::String (channel->group) + " / " + text (ConsoleMath::groupNames[static_cast<std::size_t> (channel->group - 1)]));
    menu.addItem (1, text ("Output trims (relative)"), true, (channel->linkMask & ConsoleMath::output) != 0);
    menu.addItem (2, text ("Pan (relative)"), true, (channel->linkMask & ConsoleMath::pan) != 0);
    menu.addItem (3, text ("Solo"), true, (channel->linkMask & ConsoleMath::solo) != 0);
    menu.addItem (4, text ("Mute"), true, (channel->linkMask & ConsoleMath::mute) != 0);
    menu.addItem (7, text ("Plugin insertion, reordering, removal, bypass and parameters"), true, (channel->linkMask & ConsoleMath::plugins) != 0);
    menu.addSeparator(); menu.addItem (5, text ("Link all controls")); menu.addItem (6, text ("Unlink all controls"));
    juce::Component::SafePointer<ConsoleOutputStrip> safe (this);
    const auto id = channelId;
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&groupLink), [safe, id] (int choice)
    {
        if (! safe || choice == 0) return;
        if (const auto current = ChannelRegistry::get().find (id))
        {
            const unsigned controlFlags[] { 0, ConsoleMath::output, ConsoleMath::pan, ConsoleMath::solo, ConsoleMath::mute };
            const unsigned mask = choice == 5 ? ConsoleMath::allControls : choice == 6 ? 0 : current->linkMask ^ (choice == 7 ? ConsoleMath::plugins : controlFlags[choice]);
            ChannelRegistry::get().setGroupLinks (id, mask);
        }
    });
}
