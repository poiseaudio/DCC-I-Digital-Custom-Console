#include "LinkControlsUI.h"
#include "DCCILookAndFeel.h"
#include "ConsoleWidgets.h"
#include "UiPreferences.h"
using DCCILocalisation::text;

namespace
{
class LinkControlsPanel final : public juce::Component, private juce::ChangeListener
{
public:
    LinkControlsPanel (std::weak_ptr<PluginHost> h, std::uint64_t effect, int index)
        : host (std::move (h)), id (effect), slot (index)
    {
        setLookAndFeel (&look); setOpaque (true);
        heading.setText (text ("Link Controls") + "  " + juce::String (slot + 1), juce::dontSendNotification);
        heading.setFont (ConsoleTheme::font (22.f));
        explanation.setText (text ("Move Lead to move Follow by the same proportion of its range. Moving Follow leaves Lead unchanged."), juce::dontSendNotification);
        explanation.setFont (ConsoleTheme::font (13.f)); ConsoleTheme::labelStyle (explanation, true);
        leadLabel.setText (text ("Assign Lead"), juce::dontSendNotification); followLabel.setText (text ("Assign Follow"), juce::dontSendNotification);
        directionLabel.setText (text ("Direction"), juce::dontSendNotification);
        for (auto* label : { &leadLabel, &followLabel, &directionLabel }) label->setFont (ConsoleTheme::font (12.f));
        lead.setTextWhenNothingSelected (text ("Assign Lead")); follow.setTextWhenNothingSelected (text ("Assign Follow"));
        lead.setComponentID ("assignLead"); follow.setComponentID ("assignFollow"); direction.setComponentID ("linkDirection");
        direction.addItem (text ("Same direction"), 1); direction.addItem (text ("Opposite direction"), 2);
        if (auto owner = host.lock())
        {
            controls = owner->getPluginControls (id); auto value = owner->getControlLink (id, slot);
            for (int i = 0; i < static_cast<int> (controls.size()); ++i)
            {
                const auto label = juce::String (i + 1) + "  " + controls[static_cast<std::size_t> (i)].name;
                lead.addItem (label, i + 1); follow.addItem (label, i + 1);
                if (controls[static_cast<std::size_t> (i)].id.toStdString() == value.lead) lead.setSelectedId (i + 1, juce::dontSendNotification);
                if (controls[static_cast<std::size_t> (i)].id.toStdString() == value.follow) follow.setSelectedId (i + 1, juce::dontSendNotification);
            }
            direction.setSelectedId (value.opposite ? 2 : 1, juce::dontSendNotification);
        }
        lead.onChange = [this] { apply(); }; follow.onChange = [this] { apply(); }; direction.onChange = [this] { apply(); };
        close.setButtonText (text ("Done")); close.onClick = [this] { if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState (0); };
        for (auto* component : std::initializer_list<juce::Component*> { &heading, &explanation, &leadLabel, &followLabel, &directionLabel, &lead, &follow, &direction, &status, &close }) addAndMakeVisible (component);
        preferences->addChangeListener (this);
        refreshLanguage(); setSize (680, 370);
    }
    ~LinkControlsPanel() override { preferences->removeChangeListener (this); setLookAndFeel (nullptr); }
    void paint (juce::Graphics& g) override { g.fillAll (ConsoleTheme::background()); }
    void resized() override
    {
        auto area = getLocalBounds().reduced (20); heading.setBounds (area.removeFromTop (32));
        explanation.setBounds (area.removeFromTop (72));
        auto row = area.removeFromTop (38); leadLabel.setBounds (row.removeFromLeft (180)); lead.setBounds (row);
        area.removeFromTop (8); row = area.removeFromTop (38); followLabel.setBounds (row.removeFromLeft (180)); follow.setBounds (row);
        area.removeFromTop (8); row = area.removeFromTop (38); directionLabel.setBounds (row.removeFromLeft (180)); direction.setBounds (row);
        close.setBounds (area.removeFromBottom (32).removeFromRight (100)); status.setBounds (area);
    }
private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refreshLanguage(); }
    void refreshLanguage()
    {
        look.refreshColours(); sendLookAndFeelChange();
        DCCILocalisation::bindStaticText (*this);
        heading.setText (text ("Link Controls") + "  " + juce::String (slot + 1), juce::dontSendNotification);
        explanation.setText (text ("Move Lead to move Follow by the same proportion of its range. Moving Follow leaves Lead unchanged."), juce::dontSendNotification);
        leadLabel.setText (text ("Assign Lead"), juce::dontSendNotification); followLabel.setText (text ("Assign Follow"), juce::dontSendNotification);
        directionLabel.setText (text ("Direction"), juce::dontSendNotification);
        lead.setTextWhenNothingSelected (text ("Assign Lead")); follow.setTextWhenNothingSelected (text ("Assign Follow"));
        direction.changeItemText (1, text ("Same direction")); direction.changeItemText (2, text ("Opposite direction"));
        status.setText (text (statusMessage), juce::dontSendNotification); close.setButtonText (text ("Done"));
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->setName (text ("Link Controls"));
        repaint();
    }
    void apply()
    {
        if (auto owner = host.lock())
        {
            auto value = owner->getControlLink (id, slot);
            const auto old = value;
            value.lead = lead.getSelectedId() > 0 ? controls[static_cast<std::size_t> (lead.getSelectedId() - 1)].id.toStdString() : "";
            value.follow = follow.getSelectedId() > 0 ? controls[static_cast<std::size_t> (follow.getSelectedId() - 1)].id.toStdString() : "";
            value.opposite = direction.getSelectedId() == 2;
            if (! value.lead.empty() && ! value.follow.empty() && (old.lead.empty() || old.follow.empty())) value.enabled = true;
            juce::String error;
            if (! owner->setControlLink (id, slot, value, error))
            {
                const auto select = [this] (juce::ComboBox& box, const std::string& key)
                {
                    int selected = 0;
                    for (int i = 0; i < static_cast<int> (controls.size()); ++i)
                        if (controls[static_cast<std::size_t> (i)].id.toStdString() == key) selected = i + 1;
                    box.setSelectedId (selected, juce::dontSendNotification);
                };
                select (lead, old.lead); select (follow, old.follow);
                direction.setSelectedId (old.opposite ? 2 : 1, juce::dontSendNotification);
            }
            statusMessage = error;
        }
        else statusMessage = "This plugin is no longer in the channel.";
        status.setText (text (statusMessage), juce::dontSendNotification);
    }
    DCCILookAndFeel look;
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    juce::String statusMessage;
    std::weak_ptr<PluginHost> host;
    std::uint64_t id;
    int slot;
    std::vector<PluginHost::PluginControl> controls;
    juce::Label heading, explanation, leadLabel, followLabel, directionLabel, status;
    juce::ComboBox lead, follow, direction;
    juce::TextButton close;
};
}

bool DCCIControlKeys::keyPressed (const juce::KeyPress& key)
{
    if (key.getModifiers().isAnyModifierKeyDown() || key.getKeyCode() < '1' || key.getKeyCode() > '4') return false;
    for (auto* focus = juce::Component::getCurrentlyFocusedComponent(); focus; focus = focus->getParentComponent())
        if (dynamic_cast<juce::TextEditor*> (focus) || dynamic_cast<juce::ComboBox*> (focus)) return false;
    if (auto host = target().host.lock(); host && ! host->isBusy())
    {
        if (! host->containsPlugin (target().effect)) { target() = {}; return false; }
        const int slot = key.getKeyCode() - '1'; auto value = host->getControlLink (target().effect, slot);
        if (value.lead.empty() || value.follow.empty()) showEditor (*host, target().effect, slot);
        else { juce::String error; host->toggleControlLink (target().effect, slot, error); }
        return true;
    }
    return false;
}

std::unique_ptr<juce::Component> DCCIControlKeys::createPanel (PluginHost& host, std::uint64_t effect, int slot)
{
    if (! host.containsPlugin (effect) || host.isBusy() || ! juce::isPositiveAndBelow (slot, 4)) return {};
    return std::make_unique<LinkControlsPanel> (host.weak_from_this(), effect, slot);
}

void DCCIControlKeys::showEditor (PluginHost& host, std::uint64_t effect, int slot)
{
    if (! host.containsPlugin (effect) || host.isBusy()) return;
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (createPanel (host, effect, slot).release());
    options.dialogTitle = text ("Link Controls"); options.dialogBackgroundColour = ConsoleTheme::background();
    options.escapeKeyTriggersCloseButton = true; options.useNativeTitleBar = true; options.resizable = false;
    options.launchAsync();
}

void DCCIControlLinkButton::clicked()
{
    if (juce::Time::getMillisecondCounterHiRes() >= suppressClickUntil) startTimer (juce::MouseEvent::getDoubleClickTimeout());
}
void DCCIControlLinkButton::mouseDoubleClick (const juce::MouseEvent&)
{
    stopTimer(); suppressClickUntil = juce::Time::getMillisecondCounterHiRes() + 100;
    if (edit) edit();
}
void DCCIControlLinkButton::mouseDown (const juce::MouseEvent& event)
{
    if (! event.mods.isPopupMenu()) { juce::TextButton::mouseDown (event); return; }
    stopTimer(); juce::PopupMenu menu; menu.addItem (1, DCCILocalisation::text ("Clear"));
    juce::Component::SafePointer<DCCIControlLinkButton> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int chosen) { if (safe && chosen == 1 && safe->clear) safe->clear(); });
}
