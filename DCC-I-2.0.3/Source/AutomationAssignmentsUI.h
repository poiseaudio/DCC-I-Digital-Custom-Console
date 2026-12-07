#pragma once
#include "PluginHost.h"
#include "DCCILookAndFeel.h"
#include "ConsoleTheme.h"
#include "Localisation.h"
#include "UiPreferences.h"

namespace DCCIAutomationUI
{
inline void assignParameter (PluginHost& host, std::uint64_t effect, juce::Component& anchor, std::function<void()> finished)
{
    const auto controls = host.getPluginControls (effect);
    juce::PopupMenu menu; menu.setLookAndFeel (&anchor.getLookAndFeel());
    for (int i = 0; i < static_cast<int> (controls.size()); ++i)
        menu.addItem (i + 1, controls[static_cast<std::size_t> (i)].name, controls[static_cast<std::size_t> (i)].automatable);
    if (controls.empty()) menu.addItem (1, DCCILocalisation::text ("No available parameters"), false);
    auto weak = host.weak_from_this();
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&anchor), [weak, effect, controls, finished] (int choice)
    {
        if (choice <= 0 || choice > static_cast<int> (controls.size())) return;
        if (auto h = weak.lock())
        {
            juce::String error;
            const int slot = h->firstFreeAutomationSlot();
            if (slot < 0) error = "All 128 automation slots are assigned. Clear or reassign a slot in Automation Assignments.";
            else h->assignAutomation (slot, effect, controls[static_cast<std::size_t> (choice - 1)].id, error);
            if (error.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Automation Assignments", error);
            else if (finished) finished();
        }
    });
}

class Panel final : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    explicit Panel (PluginHost& h) : host (h)
    {
        setOpaque (true);
        title.setText (DCCILocalisation::text ("Automation Assignments"), juce::dontSendNotification);
        title.setFont (ConsoleTheme::font (17));
        instructions.setText (DCCILocalisation::text ("Assign a plugin parameter, then select its DCC-I automation slot in your DAW. Assignments belong only to this track."), juce::dontSendNotification);
        instructions.setFont (DCCILocalisation::readableFont (ConsoleTheme::font (12), instructions.getText())); instructions.setMinimumHorizontalScale (.9f);
        instructions.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (title); addAndMakeVisible (instructions); addAndMakeVisible (viewport);
        viewport.setViewedComponent (&canvas, false); viewport.setScrollBarsShown (true, false);
        preferences->addChangeListener (this);
        setSize (680, 480); rebuild(); startTimerHz (5);
    }
    ~Panel() override { preferences->removeChangeListener (this); }
    void paint (juce::Graphics& g) override { g.fillAll (ConsoleTheme::background()); }
    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        title.setBounds (area.removeFromTop (30)); area.removeFromTop (8);
        instructions.setBounds (area.removeFromTop (48)); area.removeFromTop (12);
        viewport.setBounds (area);
        const int width = juce::jmax (300, viewport.getWidth() - 16);
        canvas.setSize (width, static_cast<int> (rows.size()) * 48);
        for (int i = 0; i < static_cast<int> (rows.size()); ++i)
        {
            auto bounds = juce::Rectangle<int> (0, i * 48, width, 44);
            auto& row = *rows[static_cast<std::size_t> (i)];
            row.clear.setBounds (bounds.removeFromRight (66)); bounds.removeFromRight (8);
            row.assign.setBounds (bounds.removeFromRight (100)); bounds.removeFromRight (8);
            row.label.setBounds (bounds);
        }
    }
private:
    struct Row { int slot; juce::Label label; juce::TextButton assign { "Assign..." }, clear { "Clear" }; };
    PluginHost& host;
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (auto* look = dynamic_cast<DCCILookAndFeel*> (&getLookAndFeel())) look->refreshColours();
        sendLookAndFeelChange(); signature.clear(); rebuild();
        ConsoleTheme::labelStyle (title); ConsoleTheme::labelStyle (instructions, true); repaint();
    }
    juce::Label title, instructions;
    juce::Viewport viewport;
    juce::Component canvas;
    std::vector<std::unique_ptr<Row>> rows;
    juce::String signature;
    int language = -1;
    void timerCallback() override
    {
        if (! isShowing()) return;
        juce::String next;
        for (int i = 0; i < HostedAutomationBank::capacity; ++i)
        {
            const auto binding = host.getAutomationAssignment (i);
            next += binding.instance + binding.parameter + host.getAutomationBank()->name (i)
                + (host.getAutomationBank()->slots[static_cast<std::size_t> (i)].effect.load() == 0 ? "0" : "1") + "\n";
        }
        const int currentLanguage = DCCILocalisation::currentLanguage.load();
        if (next != signature || language != currentLanguage)
        { signature = next; language = currentLanguage; rebuild(); }
        title.setText (DCCILocalisation::text ("Automation Assignments"), juce::dontSendNotification);
        instructions.setText (DCCILocalisation::text ("Assign a plugin parameter, then select its DCC-I automation slot in your DAW. Assignments belong only to this track."), juce::dontSendNotification);
        ConsoleTheme::labelStyle (title); ConsoleTheme::labelStyle (instructions, true);
    }
    void rebuild()
    {
        const auto oldY = viewport.getViewPositionY();
        rows.clear(); const int free = host.firstFreeAutomationSlot();
        for (int i = 0; i < HostedAutomationBank::capacity; ++i)
        {
            const auto binding = host.getAutomationAssignment (i);
            if (binding.instance.isEmpty() && i != free) continue;
            auto row = std::make_unique<Row>(); row->slot = i;
            const auto label = binding.instance.isEmpty() ? DCCILocalisation::text ("Unassigned") : host.getAutomationBank()->name (i);
            const bool missing = binding.instance.isNotEmpty() && host.getAutomationBank()->slots[static_cast<std::size_t> (i)].effect.load() == 0;
            row->label.setText (juce::String (i + 1).paddedLeft ('0', 3) + "  " + label + (missing ? " (unavailable)" : ""), juce::dontSendNotification);
            row->label.setTooltip (label); row->label.setFont (DCCILocalisation::readableFont (ConsoleTheme::font (13), label)); ConsoleTheme::labelStyle (row->label);
            row->assign.setButtonText (DCCILocalisation::text ("Assign..."));
            row->clear.setButtonText (DCCILocalisation::text ("Clear")); row->clear.setEnabled (binding.instance.isNotEmpty());
            row->assign.setComponentID ("assignAutomation-" + juce::String (i));
            row->clear.setComponentID ("clearAutomation-" + juce::String (i));
            row->assign.onClick = [this, i, anchor = &row->assign] { showMenu (i, *anchor); };
            row->clear.onClick = [this, i] { host.clearAutomation (i); };
            canvas.addAndMakeVisible (row->label); canvas.addAndMakeVisible (row->assign); canvas.addAndMakeVisible (row->clear);
            rows.push_back (std::move (row));
        }
        resized(); viewport.setViewPosition (0, oldY); repaint();
    }
    void showMenu (int slot, juce::Component& anchor)
    {
        juce::PopupMenu menu; menu.setLookAndFeel (&getLookAndFeel());
        struct Target { std::uint64_t effect; juce::String parameter; };
        auto targets = std::make_shared<std::vector<Target>>();
        for (int p = 0; p < host.getNumPlugins(); ++p)
        {
            juce::PopupMenu parameters; const auto id = host.getPluginId (p);
            for (const auto& control : host.getPluginControls (id))
            {
                targets->push_back ({ id, control.id });
                parameters.addItem (static_cast<int> (targets->size()), control.name, control.automatable);
            }
            menu.addSubMenu (host.getPluginName (p), parameters);
        }
        if (targets->empty()) menu.addItem (1, DCCILocalisation::text ("No available parameters"), false);
        juce::Component::SafePointer<Panel> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&anchor), [safe, targets, slot] (int choice)
        {
            if (! safe || choice <= 0 || choice > static_cast<int> (targets->size())) return;
            const auto& target = (*targets)[static_cast<std::size_t> (choice - 1)]; juce::String error;
            if (! safe->host.assignAutomation (slot, target.effect, target.parameter, error) && error.isNotEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Automation Assignments", error);
        });
    }
};
class Window final : public juce::DocumentWindow
{
public:
    Window (PluginHost& host, juce::Component& owner)
        : juce::DocumentWindow (DCCILocalisation::text ("Automation Assignments"), ConsoleTheme::background(), closeButton),
          ownerWindow (owner.getTopLevelComponent())
    {
        setLookAndFeel (&look); setUsingNativeTitleBar (true); setContentOwned (new Panel (host), true);
        setResizable (true, false); setResizeLimits (520, 320, 1400, 1200); centreWithSize (680, 480);
        juce::Desktop::getInstance().addGlobalMouseListener (this);
    }
    ~Window() override
    {
        juce::Desktop::getInstance().removeGlobalMouseListener (this);
        clearContentComponent(); setLookAndFeel (nullptr);
    }
    void present()
    {
        // DAWs may keep their editor windows at a floating native level.
        // Raise this window above that level only while it is being used.
        setAlwaysOnTop (true); setVisible (true); toFront (true);
    }
    void closeButtonPressed() override { setAlwaysOnTop (false); setVisible (false); }
    void activeWindowStatusChanged() override
    {
        juce::DocumentWindow::activeWindowStatusChanged();
        setAlwaysOnTop (isActiveWindow());
    }
    void focusGained (juce::Component::FocusChangeType) override { setAlwaysOnTop (true); }
    void focusLost (juce::Component::FocusChangeType) override { setAlwaysOnTop (hasKeyboardFocus (true)); }
    void focusOfChildComponentChanged (juce::Component::FocusChangeType type) override
    {
        juce::DocumentWindow::focusOfChildComponentChanged (type);
        setAlwaysOnTop (hasKeyboardFocus (true));
    }
private:
    void mouseDown (const juce::MouseEvent& event) override
    {
        if (! isShowing()) return;
        auto* clicked = event.originalComponent;
        if (clicked == this || isParentOf (clicked))
        {
            setAlwaysOnTop (true); toFront (true);
        }
        else if (ownerWindow != nullptr && (clicked == ownerWindow.getComponent() || ownerWindow->isParentOf (clicked)))
        {
            // A blank area of the console need not acquire keyboard focus,
            // so handle its click as well as native window activation changes.
            setAlwaysOnTop (false); ownerWindow->toFront (false);
        }
    }
    juce::Component::SafePointer<juce::Component> ownerWindow;
    DCCILookAndFeel look;
};
}
