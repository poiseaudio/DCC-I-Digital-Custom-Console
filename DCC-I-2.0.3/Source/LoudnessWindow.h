#pragma once
#include "ConsoleState.h"
#include "DCCILookAndFeel.h"
#include "Localisation.h"
#include "UiPreferences.h"

class DCCILoudnessWindow final : public juce::DocumentWindow
{
public:
    DCCILoudnessWindow (std::shared_ptr<ConsoleState> controls, juce::Component& owner, const juce::String& channelName)
        : juce::DocumentWindow (DCCILocalisation::text ("Loudness") + " - " + channelName,
              ConsoleTheme::background(), closeButton), state (std::move (controls)), ownerWindow (owner.getTopLevelComponent())
    {
        setComponentID ("loudnessWindow"); setLookAndFeel (&look); setUsingNativeTitleBar (true);
        setContentOwned (new Panel (state), true); setResizable (false, false);
        const auto centre = owner.getScreenBounds().getCentre();
        setBounds (centre.x - 180, centre.y - 140, 360, 280);
        juce::Desktop::getInstance().addGlobalMouseListener (this);
    }
    ~DCCILoudnessWindow() override
    {
        juce::Desktop::getInstance().removeGlobalMouseListener (this);
        state->setLoudnessOnline (false); clearContentComponent(); setLookAndFeel (nullptr);
    }
    void present()
    {
        state->setLoudnessOnline (true);
        // Floating DAW editors can occupy a higher native level. Raise this
        // meter while it is used, and relinquish that level on a console click.
        hadFocus = false; setVisible (true); setAlwaysOnTop (true); toFront (true); setAlwaysOnTop (true);
    }
    void offline()
    {
        state->setLoudnessOnline (false); setAlwaysOnTop (false); setVisible (false);
    }
    void closeButtonPressed() override { offline(); }
    void activeWindowStatusChanged() override
    {
        juce::DocumentWindow::activeWindowStatusChanged();
        if (isActiveWindow()) { hadFocus = true; setAlwaysOnTop (true); }
        else if (hadFocus) setAlwaysOnTop (false);
    }
    void focusGained (juce::Component::FocusChangeType) override { hadFocus = true; setAlwaysOnTop (true); }
    void focusLost (juce::Component::FocusChangeType) override { if (hadFocus) setAlwaysOnTop (hasKeyboardFocus (true)); }
    void focusOfChildComponentChanged (juce::Component::FocusChangeType type) override
    {
        juce::DocumentWindow::focusOfChildComponentChanged (type);
        if (hasKeyboardFocus (true)) { hadFocus = true; setAlwaysOnTop (true); }
        else if (hadFocus) setAlwaysOnTop (false);
    }
private:
    class Panel final : public juce::Component, private juce::Timer, private juce::ChangeListener
    {
    public:
        explicit Panel (std::shared_ptr<ConsoleState> controls) : state (std::move (controls))
        {
            setOpaque (true); reset.setComponentID ("loudnessReset");
            reset.onClick = [this] { state->resetLoudness(); repaint(); };
            addAndMakeVisible (reset); preferences->addChangeListener (this); setSize (360, 250);
            changeListenerCallback (nullptr); startTimerHz (10);
        }
        ~Panel() override { stopTimer(); preferences->removeChangeListener (this); }
        void resized() override { reset.setBounds (getWidth() - 92, getHeight() - 34, 78, 24); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (ConsoleTheme::background()); const auto s = state->loudness.read();
            const auto number = [] (double n) { return n > -99 && std::isfinite (n) ? juce::String (n, 1) : juce::String ("--"); };
            const auto draw = [&] (juce::Rectangle<int> box, const juce::String& label, const juce::String& value, const juce::String& unit, bool large = false)
            {
                g.setColour (ConsoleTheme::surface()); g.fillRoundedRectangle (box.toFloat(), 5);
                box = box.reduced (10, 5); g.setFont (ConsoleTheme::font (10.5f)); g.setColour (ConsoleTheme::secondary());
                g.drawText (label, box.removeFromTop (15), juce::Justification::centredLeft);
                auto line = box.removeFromTop (large ? 43 : 27); auto units = line.removeFromRight (box.getWidth() < 130 ? 26 : 45);
                g.setFont (ConsoleTheme::font (large ? 36.0f : box.getWidth() < 130 ? 20.0f : 23.0f)); g.setColour (ConsoleTheme::text());
                g.drawText (value, line, juce::Justification::centredLeft);
                g.setFont (ConsoleTheme::font (box.getWidth() < 130 ? 8.5f : 10.5f)); g.setColour (ConsoleTheme::secondary()); g.drawText (unit, units, juce::Justification::centredRight);
            };
            auto area = getLocalBounds().reduced (14, 10);
            auto row = area.removeFromTop (76); draw (row, "LUFS-I", number (s.integrated), "LUFS", true); area.removeFromTop (7);
            row = area.removeFromTop (51); auto left = row.removeFromLeft ((row.getWidth() - 7) / 2); row.removeFromLeft (7);
            draw (left, "LUFS-S", number (s.shortTerm), "LUFS"); draw (row, "LUFS-M", number (s.momentary), "LUFS"); area.removeFromTop (7);
            row = area.removeFromTop (48); const int third = (row.getWidth() - 14) / 3;
            left = row.removeFromLeft (third); row.removeFromLeft (7); draw (left, "TRUE PEAK MAX", number (s.truePeak), "dBTP");
            left = row.removeFromLeft (third); row.removeFromLeft (7); draw (left, "LRA", s.rangeReady ? juce::String (s.range, 1) : "--", "LU");
            draw (row, "RMS-M", number (s.rms), "dBFS");
            g.setColour (ConsoleTheme::secondary()); g.setFont (ConsoleTheme::font (10.5f));
            g.drawText ("Peak " + number (s.samplePeak) + " dBFS  /  " + juce::String (s.seconds, 1) + " s", 14, getHeight() - 32, 236, 24, juce::Justification::centredLeft);
        }
    private:
        void timerCallback() override { if (isShowing()) repaint(); }
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            reset.setButtonText (DCCILocalisation::text ("Reset"));
            if (auto* look = dynamic_cast<DCCILookAndFeel*> (&getLookAndFeel())) look->refreshColours();
            sendLookAndFeelChange(); repaint();
        }
        std::shared_ptr<ConsoleState> state;
        juce::SharedResourcePointer<DCCIUiPreferences> preferences;
        juce::TextButton reset { "Reset" };
    };
    void mouseDown (const juce::MouseEvent& event) override
    {
        if (! isShowing()) return;
        auto* clicked = event.originalComponent;
        if (clicked == this || isParentOf (clicked)) { setAlwaysOnTop (true); toFront (true); }
        else if (ownerWindow && (clicked == ownerWindow.getComponent() || ownerWindow->isParentOf (clicked)))
        { setAlwaysOnTop (false); ownerWindow->toFront (false); }
    }
    std::shared_ptr<ConsoleState> state;
    juce::Component::SafePointer<juce::Component> ownerWindow;
    DCCILookAndFeel look;
    bool hadFocus = false;
};
