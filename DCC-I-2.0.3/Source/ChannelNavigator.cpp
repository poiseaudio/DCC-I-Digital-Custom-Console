#include "ChannelNavigator.h"
#include "PluginHost.h"
#include <algorithm>
#include <set>
#include "Localisation.h"
#include "DCCILookAndFeel.h"
using DCCILocalisation::text;

namespace
{
class GroupTracksPanel final : public juce::Component, private juce::ListBoxModel, private juce::ChangeListener
{
public:
    GroupTracksPanel (std::vector<ChannelRegistry::Channel> channels, std::uint64_t selected)
        : rows (std::move (channels)), list ("Group members", this)
    {
        setLookAndFeel (&look); preferences->addChangeListener (this);
        group.addItem (text ("Ungrouped / remove color mark"), 1);
        for (int i = 0; i < 12; ++i) group.addItem (text ("Group") + " " + juce::String (i + 1) + " / " + text (ConsoleMath::groupNames[static_cast<std::size_t> (i)]), i + 2);
        for (const auto& c : rows) if (c.id == selected) { checked.insert (selected); group.setSelectedId (c.group + 1, juce::dontSendNotification); }
        group.onChange = [this] { list.repaint(); };
        list.setRowHeight (34); list.setOutlineThickness (0);
        apply.onClick = [this]
        {
            const int target = group.getSelectedId() - 1;
            for (const auto& row : rows)
                if (checked.contains (row.id)) ChannelRegistry::get().setGroup (row.id, target);
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        };
        all.onClick = [this] { for (const auto& row : rows) checked.insert (row.id); list.repaint(); };
        none.onClick = [this] { checked.clear(); list.repaint(); };
        for (auto* c : std::initializer_list<juce::Component*> { &group, &list, &apply, &all, &none }) addAndMakeVisible (c);
        DCCILocalisation::bindStaticText (*this); setSize (400, 420);
    }
    ~GroupTracksPanel() override { preferences->removeChangeListener (this); setLookAndFeel (nullptr); }
    void paint (juce::Graphics& g) override { g.fillAll (ConsoleTheme::panel()); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12); group.setBounds (r.removeFromTop (32)); r.removeFromTop (10);
        auto buttons = r.removeFromBottom (32); all.setBounds (buttons.removeFromLeft (72)); buttons.removeFromLeft (5);
        none.setBounds (buttons.removeFromLeft (72)); buttons.removeFromLeft (10); apply.setBounds (buttons);
        r.removeFromBottom (10); list.setBounds (r);
    }
private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        look.refreshColours(); sendLookAndFeelChange(); DCCILocalisation::bindStaticText (*this);
        group.changeItemText (1, text ("Ungrouped / remove color mark"));
        for (int i = 0; i < 12; ++i) group.changeItemText (i + 2, text ("Group") + " " + juce::String (i + 1) + " / " + text (ConsoleMath::groupNames[static_cast<std::size_t> (i)]));
        repaint();
    }
    int getNumRows() override { return static_cast<int> (rows.size()); }
    void paintListBoxItem (int index, juce::Graphics& g, int width, int height, bool) override
    {
        if (! juce::isPositiveAndBelow (index, static_cast<int> (rows.size()))) return;
        const auto& row = rows[static_cast<std::size_t> (index)];
        g.setColour (ConsoleTheme::border()); g.drawRoundedRectangle (8, 9, 15, 15, 3, 1);
        if (checked.contains (row.id))
        { g.setColour (ConsoleTheme::accent()); juce::Path tick; tick.startNewSubPath (11, 16); tick.lineTo (15, 20); tick.lineTo (21, 12); g.strokePath (tick, juce::PathStrokeType (2)); }
        if (row.group > 0) { g.setColour (juce::Colour (ConsoleMath::groupColours[static_cast<std::size_t> (row.group - 1)])); g.fillRoundedRectangle (31, 10, 4, 13, 2); }
        g.setColour (ConsoleTheme::text()); g.setFont (DCCILocalisation::readableFont (ConsoleTheme::font (12.0f), DCCILocalisation::channelName (row)));
        g.drawText (DCCILocalisation::channelName (row), 44, 0, width - 52, height, juce::Justification::centredLeft, true);
    }
    void listBoxItemClicked (int index, const juce::MouseEvent&) override
    {
        if (! juce::isPositiveAndBelow (index, static_cast<int> (rows.size()))) return;
        const auto id = rows[static_cast<std::size_t> (index)].id;
        if (checked.contains (id)) checked.erase (id); else checked.insert (id);
        list.repaint();
    }
    std::vector<ChannelRegistry::Channel> rows;
    DCCILookAndFeel look;
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    std::set<std::uint64_t> checked;
    juce::ComboBox group;
    juce::ListBox list;
    juce::TextButton apply { "Apply group" }, all { "Select all" }, none { "Clear" };
};
}

ChannelNavigator::ChannelNavigator (std::uint64_t ownId, SelectCallback callback)
    : ownerId (ownId), selectedId (ownId), onSelect (std::move (callback))
{
    heading.setText ("C H A N N E L S", juce::dontSendNotification);
    heading.setFont (ConsoleTheme::font (11.0f)); ConsoleTheme::labelStyle (heading);
    followDaw.setComponentID ("dawOrder"); followDaw.setClickingTogglesState (true);
    followDaw.setTooltip ("Follow DAW track order. Right-click a channel to move it manually.");
    followDaw.onClick = [this]
    {
        ChannelRegistry::get().setFollowHostOrder (selectedId, followDaw.getToggleState());
        refresh();
    };
    searchButton.setComponentID ("search");
    searchButton.onClick = [this] { search.setVisible (! search.isVisible()); if (! search.isVisible()) search.clear(); resized(); };
    search.setTextToShowWhenEmpty ("Search channels...", ConsoleTheme::secondary());
    search.onTextChange = [this] { refresh(); };
    groupTracks.onClick = [this] { showGroupTracks(); };
    channels.setRowHeight (41); channels.setOutlineThickness (0);
    channels.setComponentID ("channelList");
    for (auto* c : std::initializer_list<juce::Component*> { &heading, &followDaw, &searchButton, &search, &groupTracks, &channels }) addAndMakeVisible (c);
    search.setVisible (false);
    preferences->addChangeListener (this); DCCILocalisation::bindStaticText (*this);
    followDaw.getProperties().set ("DCCIKeepTooltip", true);
    ChannelRegistry::get().addChangeListener (this); startTimerHz (15); refresh(); ready = true;
}

ChannelNavigator::~ChannelNavigator() { stopTimer(); preferences->removeChangeListener (this); ChannelRegistry::get().removeChangeListener (this); }
void ChannelNavigator::paint (juce::Graphics& g)
{
    g.fillAll (ConsoleTheme::panel()); g.setColour (ConsoleTheme::border()); g.drawVerticalLine (getWidth() - 1, 0, static_cast<float> (getHeight()));
}
void ChannelNavigator::resized()
{
    auto area = getLocalBounds().reduced (14, 12); auto top = area.removeFromTop (28);
    searchButton.setBounds (top.removeFromRight (22)); top.removeFromRight (5);
    followDaw.setBounds (top.removeFromRight (108)); heading.setBounds (top);
    if (search.isVisible()) { area.removeFromTop (8); search.setBounds (area.removeFromTop (28)); }
    area.removeFromTop (10); groupTracks.setBounds (area.removeFromBottom (30)); area.removeFromBottom (12); channels.setBounds (area);
}
int ChannelNavigator::getNumRows() { return static_cast<int> (rows.size()); }
void ChannelNavigator::paintListBoxItem (int index, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (index, static_cast<int> (rows.size()))) return;
    const auto& channel = rows[static_cast<std::size_t> (index)];
    if (selected) { g.setColour (ConsoleTheme::selection()); g.fillRoundedRectangle (1, 1, static_cast<float> (width - 2), static_cast<float> (height - 2), 4); }
    if (channel.group > 0)
    { g.setColour (juce::Colour (ConsoleMath::groupColours[static_cast<std::size_t> (channel.group - 1)])); g.fillRoundedRectangle (2, 4, 5, static_cast<float> (height - 8), 2); }
    g.setColour (ConsoleTheme::secondary()); g.setFont (ConsoleTheme::font (11.5f));
    g.drawText (juce::String (index + 1).paddedLeft ('0', 2), 15, 0, 25, height, juce::Justification::centredLeft);
    g.setColour (ConsoleTheme::text()); g.setFont (DCCILocalisation::readableFont (ConsoleTheme::font (12.5f), DCCILocalisation::channelName (channel)));
    g.drawText (DCCILocalisation::channelName (channel), 46, 0, width - 150, height, juce::Justification::centredLeft, true);
    g.setColour (ConsoleTheme::secondary());
    juce::Path jump; jump.addTriangle (static_cast<float> (width - 91), 17, static_cast<float> (width - 77), 17, static_cast<float> (width - 84), 25); g.fillPath (jump);
    if (auto state = ChannelRegistry::get().controls (channel.id))
        ConsoleTheme::tinyMeter (g, { static_cast<float> (width - 66), static_cast<float> (height - 14) * .5f, 53, 14 }, *state);
}
void ChannelNavigator::listBoxItemClicked (int index, const juce::MouseEvent& event)
{
    if (! juce::isPositiveAndBelow (index, static_cast<int> (rows.size()))) return;
    const auto id = rows[static_cast<std::size_t> (index)].id;
    if (! event.mods.isPopupMenu() && event.x >= channels.getVisibleRowWidth() - 98 && event.x <= channels.getVisibleRowWidth() - 70)
    { if (onSelect) onSelect (id); showPluginMenu (id, event.getScreenPosition()); return; }
    if (event.mods.isPopupMenu())
    {
        // Use the full session, including tracks hidden by the search field.
        // Item IDs carry stable channel identities, never names or row indices.
        const auto targets = ChannelRegistry::get().orderingTargets (id);
        const auto current = std::find_if (targets.begin(), targets.end(), [id] (const auto& c) { return c.id == id; });
        juce::PopupMenu menu, before, after;
        menu.setLookAndFeel (&getLookAndFeel()); before.setLookAndFeel (&getLookAndFeel()); after.setLookAndFeel (&getLookAndFeel());
        menu.addItem (1, text ("Move channel up"), current != targets.end() && current != targets.begin());
        menu.addItem (2, text ("Move channel down"), current != targets.end() && current + 1 != targets.end());
        std::vector<std::uint64_t> targetIds;
        for (std::size_t i = 0; i < targets.size(); ++i)
        {
            const auto& row = targets[i]; targetIds.push_back (row.id);
            const auto text = juce::String (static_cast<int> (i + 1)).paddedLeft ('0', 2) + "  " + DCCILocalisation::channelName (row);
            before.addItem (static_cast<int> (3 + i * 2), text, row.id != id, row.id == id);
            after.addItem (static_cast<int> (4 + i * 2), text, row.id != id, row.id == id);
        }
        menu.addSeparator();
        menu.addSubMenu (text ("Put channel before"), before, targets.size() > 1);
        menu.addSubMenu (text ("Put channel after"), after, targets.size() > 1);
        juce::Component::SafePointer<ChannelNavigator> safe (this);
        const auto click = event.getScreenPosition();
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&channels)
            .withTargetScreenArea ({ click.x, click.y, 1, 1 }).withMinimumWidth (210), [safe, id, targetIds = std::move (targetIds)] (int result)
        {
            if (! safe) return;
            if (result == 1 || result == 2) ChannelRegistry::get().move (id, result == 1 ? -1 : 1);
            else if (result >= 3)
            {
                const auto index = static_cast<std::size_t> ((result - 3) / 2);
                if (index < targetIds.size()) ChannelRegistry::get().placeRelative (id, targetIds[index], (result - 3) % 2 != 0);
            }
        });
        return;
    }
    if (auto state = ChannelRegistry::get().controls (id)) if (state->focusTrack) state->focusTrack();
    if (onSelect) onSelect (id);
}
void ChannelNavigator::setSelectedChannel (std::uint64_t id) { selectedId = id; refresh(); }
void ChannelNavigator::refresh()
{
    const auto owner = ChannelRegistry::get().find (ownerId); if (! owner) return;
    auto next = ChannelRegistry::get().list (owner->bank);
    if (juce::JUCEApplicationBase::isStandaloneApp())
    {
        auto all = ChannelRegistry::get().all();
        const bool connected = std::any_of (all.begin(), all.end(), [] (const auto& c) { return c.remote; });
        if (connected)
        {
            next.clear();
            for (const auto& c : all) if (c.remote) next.push_back (c);
            std::sort (next.begin(), next.end(), [] (const auto& a, const auto& b)
            {
                if (a.endpoint != b.endpoint) return a.endpoint < b.endpoint;
                if (a.hostNamespaceOrder != b.hostNamespaceOrder) return a.hostNamespaceOrder.value_or (0) < b.hostNamespaceOrder.value_or (0);
                return a.hostIndex && b.hostIndex && ! a.manualOrder && ! b.manualOrder ? a.hostIndex < b.hostIndex : a.order < b.order;
            });
        }
    }
    if (search.getText().isNotEmpty()) std::erase_if (next, [this] (const auto& c) { return ! c.name.containsIgnoreCase (search.getText()); });
    const bool selectedExists = std::any_of (next.begin(), next.end(), [this] (const auto& c) { return c.id == selectedId; });
    rows = std::move (next); channels.updateContent();
    if (! selectedExists && search.getText().isEmpty() && ! rows.empty())
    { selectedId = rows.front().id; if (ready && onSelect) onSelect (selectedId); }
    for (int i = 0; i < getNumRows(); ++i) if (rows[static_cast<std::size_t> (i)].id == selectedId && channels.getSelectedRow() != i) channels.selectRow (i, true, false);
    const bool manual = std::any_of (rows.begin(), rows.end(), [] (const auto& c) { return c.manualOrder; });
    const bool available = ! rows.empty() && std::all_of (rows.begin(), rows.end(), [] (const auto& c) { return c.hostIndex.has_value(); });
    followDaw.setToggleState (available && ! manual, juce::dontSendNotification); followDaw.setEnabled (available);
    followDaw.setTooltip (text (available ? "Follow DAW track order. Right-click a channel to move it manually."
        : "DAW order unavailable: this host does not provide track positions. Right-click a channel to reorder it in DCC-I."));
    channels.repaint();
}
void ChannelNavigator::showGroupTracks()
{
    const auto selected = ChannelRegistry::get().find (selectedId); if (! selected) return;
    auto candidates = ChannelRegistry::get().list (selected->bank);
    std::erase_if (candidates, [&selected] (const auto& c)
    { return c.remote != selected->remote || c.hostNamespaceOrder != selected->hostNamespaceOrder || c.endpoint != selected->endpoint; });
    auto panel = std::make_unique<GroupTracksPanel> (std::move (candidates), selectedId);
    juce::CallOutBox::launchAsynchronously (std::move (panel), groupTracks.getScreenBounds(), nullptr);
}

void ChannelNavigator::showPluginMenu (std::uint64_t id, juce::Point<int> position, int attempts)
{
    const auto channel = ChannelRegistry::get().find (id); if (! channel) return;
    const auto host = ChannelRegistry::get().findHost (id, channel->bank); if (! host) return;
    const auto controls = ChannelRegistry::get().controls (id);
    const auto cachedNames = channel->remote ? ChannelRegistry::get().pluginMenu (id) : std::nullopt;
    if (! cachedNames && (host->isBusy() || (controls && ! controls->remoteReady.load())) && attempts < 300)
    {
        juce::Component::SafePointer<ChannelNavigator> safe (this);
        juce::Timer::callAfterDelay (100, [safe, id, position, attempts] { if (safe && safe->selectedId == id) safe->showPluginMenu (id, position, attempts + 1); });
        return;
    }
    juce::PopupMenu menu; menu.setLookAndFeel (&getLookAndFeel()); menu.addSectionHeader (text ("Jump to"));
    std::vector<std::uint64_t> ids;
    juce::StringArray names;
    if (cachedNames) names = *cachedNames;
    else for (int i = 0; i < host->getNumPlugins(); ++i) { ids.push_back (host->getPluginId (i)); names.add (host->getPluginName (i)); }
    for (int i = 0; i < names.size(); ++i) menu.addItem (i + 1, juce::String (i + 1) + "  " + names[i]);
    if (names.isEmpty()) menu.addItem (1, text ("NO PROCESSORS LOADED"), false);
    juce::Component::SafePointer<ChannelNavigator> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&channels).withTargetScreenArea ({ position.x, position.y, 1, 1 }),
        [safe, id, ids, names, cached = cachedNames.has_value()] (int choice)
        {
            if (! safe || choice <= 0 || choice > names.size()) return;
            if (cached && safe->onJumpToPluginIndex) safe->onJumpToPluginIndex (id, choice - 1, names[choice - 1]);
            else if (! cached && safe->onJumpToPlugin) safe->onJumpToPlugin (id, ids[static_cast<std::size_t> (choice - 1)]);
        });
}
