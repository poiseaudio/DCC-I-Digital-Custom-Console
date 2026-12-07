#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#include "../Source/PluginRegistry.h"
#include "ConsoleTestEffect.h"
#include <iostream>
#include <stdexcept>

namespace
{
void check (bool ok, const char* reason) { if (! ok) throw std::runtime_error (reason); }
void pump (int ms = 70) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
juce::Component* find (juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id) return &root;
    for (auto* child : root.getChildren()) if (auto* result = find (*child, id)) return result;
    return nullptr;
}
template <typename T> T& control (juce::Component& root, const juce::String& id)
{ auto* result = dynamic_cast<T*> (find (root, id)); check (result != nullptr, "UI control exists"); return *result; }
juce::Label& valueLabel (juce::Component& control)
{
    for (auto* child : control.getChildren()) if (auto* label = dynamic_cast<juce::Label*> (child)) return *label;
    throw std::runtime_error ("Control value label missing");
}
void load (PluginHost& host)
{
    ConsoleTestFixture::GainEffect temporary; juce::PluginDescription description; temporary.fillInPluginDescription (description);
    bool done = false, ok = false; host.addPluginAsync (description, [&] (bool value, const juce::String&) { done = true; ok = value; });
    for (int i = 0; ! done && i < 400; ++i) pump (5);
    check (done && ok, "Fixture effect loads");
}
juce::Image render (juce::Component& view, const char* filename, float scale = 1.0f)
{
    juce::Image image (juce::Image::ARGB, juce::roundToInt (view.getWidth() * scale), juce::roundToInt (view.getHeight() * scale), true);
    juce::Graphics graphics (image); graphics.addTransform (juce::AffineTransform::scale (scale)); view.paintEntireComponent (graphics, true);
    if (const auto* destination = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
    {
        const auto directory = juce::File (destination); directory.createDirectory();
        auto stream = directory.getChildFile (filename).createOutputStream();
        check (stream && stream->setPosition (0) && stream->truncate().wasOk(), "Preview output opens");
        check (juce::PNGImageFormat().writeImageToStream (image, *stream), "Preview renders");
    }
    return image;
}
int iconAlpha (juce::TextButton& button)
{
    juce::Image image (juce::Image::ARGB, button.getWidth(), button.getHeight(), true);
    juce::Graphics graphics (image); button.paintEntireComponent (graphics, true);
    int alpha = 0;
    for (int y = 0; y < image.getHeight(); ++y) for (int x = 0; x < image.getWidth(); ++x)
        alpha = juce::jmax (alpha, static_cast<int> (image.getPixelAt (x, y).getAlpha()));
    return alpha;
}
struct Dirty final : juce::AudioProcessorListener
{
    int count = 0;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++count; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& change) override { if (change.nonParameterStateChanged) ++count; }
};
juce::MouseEvent click (juce::Component& target)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), { 30, 20 }, {}, 0, 0, 0, 0, 0,
        &target, &target, now, { 30, 20 }, now, 1, false };
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-UIRefinement", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
    try
    {
        juce::SharedResourcePointer<DCCIUiPreferences> preferences;
        check (preferences->theme() == ConsoleTheme::Mode::bright && ConsoleTheme::isLight(), "Fresh preferences default to Bright before any editor opens");
        check (preferences->setLanguage (1) && preferences->light(), "Saving a different preference preserves the Bright default");
        const auto prefsFile = DCCIFiles::supportDirectory().getChildFile ("ui-preferences.xml");
        prefsFile.replaceWithText ("<DCCI_UI language=\"en\" horizontal=\"1\"/>"); preferences->reload();
        check (preferences->light() && preferences->horizontal(), "Existing preferences without a theme adopt Bright without losing layout");
        prefsFile.replaceWithText ("<DCCI_UI theme=\"dark\"/>"); preferences->reload();
        check (preferences->theme() == ConsoleTheme::Mode::dark, "Previously saved Dark remains Dark on update");
        prefsFile.replaceWithText ("<DCCI_UI theme=\"light\"/>"); preferences->reload();
        check (preferences->light(), "Previously saved Light is retained as Bright");
        check (! preferences->setTheme (static_cast<ConsoleTheme::Mode> (99)) && preferences->light(), "Unknown theme input cannot change the saved selection");
        check (preferences->setLanguage (0) && preferences->setHorizontal (false) && preferences->setLight (false), "Initial preferences save");
        DCCIAudioProcessor a, b;
        a.prepareToPlay (48000, 512); b.prepareToPlay (48000, 512);
        for (auto* processor : { &a, &b }) processor->getPluginHost().getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
        load (a.getPluginHost()); load (b.getPluginHost());
        {
            // Exercise the real callback with a parent that reapplies exactly
            // the same bounds, without a later host refresh masking the bug.
            const auto savedTheme = ConsoleTheme::mode();
            for (auto theme : { ConsoleTheme::Mode::dark, ConsoleTheme::Mode::bright, ConsoleTheme::Mode::gold })
            {
                ConsoleTheme::setMode (theme);
                DCCILookAndFeel look;
                PreSpacePanel card (a.getPluginHost()); card.setLookAndFeel (&look);
                card.setSize (960, card.preferredHeight());
                int parentLayouts = 0;
                card.sizeChanged = [&] { ++parentLayouts; card.setSize (960, card.preferredHeight()); };
                const int initialHeight = card.getHeight();
                for (const auto* prefix : { "highpass", "lowpass" })
                {
                    auto& toggle = control<juce::TextButton> (card, juce::String (prefix) + "FineToggle");
                    auto& hz = control<juce::Slider> (card, juce::String (prefix) + "FineFrequency");
                    auto& slope = control<juce::Slider> (card, juce::String (prefix) + "FineSlope");
                    check (! hz.isVisible() && ! slope.isVisible(), "Filter fine controls start collapsed");
                    toggle.setToggleState (true, juce::dontSendNotification); toggle.onClick();
                    check (hz.isVisible() && slope.isVisible() && hz.getHeight() > 0 && slope.getHeight() > 0,
                        "A filter fine click reveals frequency and slope synchronously at unchanged bounds");
                    check (card.getHeight() == initialHeight && card.getLocalBounds().contains (hz.getBounds())
                        && card.getLocalBounds().contains (slope.getBounds()), "Fine controls fit without resizing the card");
                    toggle.setToggleState (false, juce::dontSendNotification); toggle.onClick();
                    check (! hz.isVisible() && ! slope.isVisible(), "A second fine click collapses both controls immediately");
                    toggle.setToggleState (true, juce::dontSendNotification); toggle.onClick();
                }
                check (parentLayouts == 6, "Fine toggles continue notifying the wrapping layout");
                const auto* filename = theme == ConsoleTheme::Mode::gold ? "DCC-I-1.0.3-filter-fine-gold.png"
                    : theme == ConsoleTheme::Mode::bright ? "DCC-I-1.0.3-filter-fine-bright.png" : "DCC-I-1.0.3-filter-fine-dark.png";
                render (card, filename); card.setLookAndFeel (nullptr);
            }
            ConsoleTheme::setMode (savedTheme);
        }

        ChannelRegistry::get().setManualName (a.getChannelId(), "Track A"); ChannelRegistry::get().setManualName (b.getChannelId(), "Track B");
        std::unique_ptr<juce::AudioProcessorEditor> editor (a.createEditor()); editor->setSize (1440, 960); pump (600);
        const auto* native = a.getPluginHost().getNumPlugins() ? control<juce::TextButton> (*editor, "effectBypass").getParentComponent() : nullptr;
        check (native, "Hosted interface present");
        juce::AudioProcessorEditor* nativeEditor = nullptr;
        for (auto* child : native->getChildren()) if (auto* view = dynamic_cast<juce::AudioProcessorEditor*> (child)) nativeEditor = view;
        check (nativeEditor, "Native editor component exists");
        const auto originalNativeSize = juce::Point<int> { nativeEditor->getWidth(), nativeEditor->getHeight() };
        const auto initialEditors = ConsoleTestFixture::GainEffect::editorsCreated.load();
        auto& layout = control<juce::ComboBox> (*editor, "chainLayoutOverride");
        layout.setSelectedId (3, juce::sendNotificationSync); pump(); DCCILocalisation::bindStaticText (*editor);
        check (layout.getSelectedId() == 3 && layout.getText() == "Horizontal" && valueLabel (layout).getText() == "Horizontal",
               "Layout label updates on the same track without reselection");
        layout.setSelectedId (2, juce::sendNotificationSync); pump();
        check (valueLabel (layout).getText() == "Vertical", "Visible layout label follows the selected override");
        check (control<juce::ComboBox> (*editor, "jumpToPlugin").getTextWhenNothingSelected() == "Jump to", "Jump caption uses short wording");
        control<juce::TextButton> (*editor, "preSpaceToggle").onClick(); pump();
        check (control<juce::TextButton> (*editor, "deesserEnable").getButtonText() == "DeEsser", "DeEsser spelling matches the console");
        auto& frequency = control<juce::Slider> (*editor, "deesserFrequency");
        auto& threshold = control<juce::Slider> (*editor, "deesserThreshold");
        frequency.onDragStart(); frequency.setValue (7234, juce::sendNotificationSync);
        DCCILocalisation::bindStaticText (*editor); pump();
        check (valueLabel (frequency).getText().getIntValue() == 7234 && a.getPluginHost().getPreSpaceSettings().frequency == 7234,
               "Visible frequency and DSP value both update during a drag");
        frequency.onDragEnd(); threshold.setValue (-18.6, juce::sendNotificationSync); pump(); DCCILocalisation::bindStaticText (*editor);
        check (std::abs (valueLabel (threshold).getText().getFloatValue() + 18.6f) < .01f, "Threshold readout stays live after appearance refresh");
        for (int i = 0; i < 9; ++i) check (control<juce::TextButton> (*editor, "highpassPreset-" + juce::String (i)).isVisible(), "Every HPF preset is a visible button");
        for (int i = 0; i < 12; ++i) check (control<juce::TextButton> (*editor, "lowpassPreset-" + juce::String (i)).isVisible(), "Every LPF preset is a visible button");
        control<juce::TextButton> (*editor, "highpassPreset-3").onClick();
        control<juce::TextButton> (*editor, "lowpassPreset-2").onClick(); pump();
        check (a.getPluginHost().getPreSpaceSettings().hpFrequency == 200 && a.getPluginHost().getPreSpaceSettings().lpFrequency == 18000,
               "Frequency buttons select the intended frequencies");
        check (control<juce::TextButton> (*editor, "highpassPreset-3").getToggleState()
            && ! control<juce::TextButton> (*editor, "highpassPreset-0").getToggleState(), "Selected frequency is highlighted exclusively");
        auto& fine = control<juce::Slider> (*editor, "highpassFineFrequency"); fine.setValue (217, juce::sendNotificationSync); pump();
        check (valueLabel (fine).getText().getIntValue() == 217, "Fine frequency readout is live too");
        auto& hpOrder = control<juce::ComboBox> (*editor, "highpassSlopePreset");
        auto& lpOrder = control<juce::ComboBox> (*editor, "lowpassSlopePreset");
        auto& hpPrevious = control<juce::TextButton> (*editor, "highpassSlopePrevious");
        auto& hpNext = control<juce::TextButton> (*editor, "highpassSlopeNext");
        auto& lpPrevious = control<juce::TextButton> (*editor, "lowpassSlopePrevious");
        auto& lpNext = control<juce::TextButton> (*editor, "lowpassSlopeNext");
        control<juce::Slider> (*editor, "highpassFineSlope").setValue (14.3, juce::sendNotificationSync); pump();
        const auto beforeSlopeStep = a.getPluginHost().getPreSpaceSettings();
        hpNext.onClick(); DCCILocalisation::bindStaticText (*editor);
        const auto afterSlopeStep = a.getPluginHost().getPreSpaceSettings();
        check (hpOrder.getSelectedId() == 3 && valueLabel (hpOrder).getText() == "24 dB/Oct"
            && afterSlopeStep.hpSlope == 24 && afterSlopeStep.hpFrequency == 217 && afterSlopeStep.lpSlope == beforeSlopeStep.lpSlope,
            "Slope arrows immediately update the dropdown and nominal slope without changing frequencies or the other filter");
        const auto replay = [&] (bool undo)
        {
            bool done = false, ok = false;
            const auto callback = [&] (bool success, const juce::String&) { done = true; ok = success; };
            if (undo) a.getPluginHost().undoAsync (callback); else a.getPluginHost().redoAsync (callback);
            for (int i = 0; ! done && i < 200; ++i) pump (5);
            check (done && ok, "Slope arrow history completes"); pump();
        };
        replay (true); check (a.getPluginHost().getPreSpaceSettings() == beforeSlopeStep, "One Undo restores the complete fine slope before an arrow edit");
        replay (false); check (a.getPluginHost().getPreSpaceSettings() == afterSlopeStep, "One Redo restores the slope arrow edit");
        hpNext.onClick(); check (! hpNext.isEnabled() && hpOrder.getSelectedId() == 4, "Upper slope endpoint disables its forward arrow immediately");
        hpNext.onClick(); check (hpOrder.getSelectedId() == 4, "Slope stepping does not wrap past 48 dB/Oct");
        for (int i = 0; i < 3; ++i) hpPrevious.onClick();
        check (! hpPrevious.isEnabled() && hpNext.isEnabled() && hpOrder.getSelectedId() == 1, "Lower slope endpoint disables its back arrow");
        hpPrevious.onClick(); check (hpOrder.getSelectedId() == 1, "Slope stepping does not wrap below 6 dB/Oct");
        lpOrder.setSelectedId (4, juce::sendNotificationSync);
        check (! lpNext.isEnabled() && lpPrevious.isEnabled(), "Dropdown edits also update arrow availability immediately");
        lpPrevious.onClick();
        check (lpOrder.getSelectedId() == 3 && a.getPluginHost().getPreSpaceSettings().lpSlope == 24
            && hpOrder.getSelectedId() == 1 && a.getPluginHost().getPreSpaceSettings().lpFrequency == 18000,
            "LPF arrows change only the LPF slope");
        hpOrder.setSelectedId (2, juce::sendNotificationSync); lpOrder.setSelectedId (2, juce::sendNotificationSync); pump();
        check (ConsoleTestFixture::GainEffect::editorsCreated.load() == initialEditors, "Control edits keep native interfaces intact");
        auto& panel = control<PreSpacePanel> (*editor, "preSpacePanel");
        auto& reductionMeter = control<DCCIGainReductionMeter> (*editor, "deesserGainReduction");
        const auto originalPreSpace = a.getPluginHost().getPreSpaceSettings();
        auto reducing = originalPreSpace; reducing.deesser = true; reducing.threshold = -30;
        a.getPluginHost().setPreSpaceSettings (reducing); pump();
        juce::AudioBuffer<float> audio (2, 128); juce::MidiBuffer midi;
        for (int block = 0; block < 128; ++block)
        {
            for (int sample = 0; sample < 128; ++sample)
                for (int channel = 0; channel < 2; ++channel)
                    audio.setSample (channel, sample, .5f * std::sin (juce::MathConstants<float>::twoPi * 10000.0f * static_cast<float> (block * 128 + sample) / 48000.0f));
            a.processBlock (audio, midi);
        }
        pump (150); panel.refreshMeter(); // Offscreen fixtures have no showing native peer.
        check (reductionMeter.getReduction() > 3 && std::abs (reductionMeter.getReduction() - a.getPluginHost().getDeesserReduction()) < .02f,
            "The GR display reads actual DeEsser gain reduction");
        check (a.getLatencySamples() == 0, "Gain-reduction metering introduces no buffering latency");
        const auto meterRevision = a.getPluginHost().getStateRevision();
        const auto meterHistory = a.getPluginHost().getUndoDescription();
        for (int i = 0; i < 20; ++i) panel.refreshMeter(); pump (150);
        check (a.getPluginHost().getStateRevision() == meterRevision && a.getPluginHost().getUndoDescription() == meterHistory,
            "Meter polling does not create history actions or saved-state revisions");
        render (*editor, "DCC-I-1.0.3-deesser-gr-dark.png");
        reductionMeter.setReduction (42.7f); check (reductionMeter.getReduction() > 42, "Numeric GR is not capped by the 24 dB bar scale"); panel.refreshMeter();
        a.getPluginHost().setMasterBypassed (true); pump (150);
        check (reductionMeter.getReduction() == 0, "Master bypass clears GR without waiting for an audio callback");
        a.getPluginHost().setMasterBypassed (false); pump (150);
        render (*editor, "DCC-I-1.0.3-prespace-dark-refined.png");
        control<juce::TextButton> (*editor, "settingsTab").onClick();
        Dirty dirty; a.addListener (&dirty); pump (400); dirty.count = 0;
        control<juce::TextButton> (*editor, "themeLight").onClick(); pump (250);
        check (preferences->light() && ConsoleTheme::isLight() && dirty.count == 0, "Light theme applies without dirtying the DAW project");
        check (editor->getLookAndFeel().findColour (juce::ComboBox::textColourId) == ConsoleTheme::text(), "Light theme updates inherited control colors");
        check (ConsoleTheme::text() == juce::Colours::black && ConsoleTheme::secondary() == juce::Colours::black
            && editor->getLookAndFeel().findColour (juce::Slider::textBoxTextColourId) == juce::Colours::black
            && editor->getLookAndFeel().findColour (juce::PopupMenu::textColourId) == juce::Colours::black
            && editor->getLookAndFeel().findColour (juce::TextButton::textColourOnId) == juce::Colours::black,
            "Light theme uses black text in values, menus and selected buttons");
        auto& darkChoice = control<juce::TextButton> (*editor, "themeDark");
        auto& brightChoice = control<juce::TextButton> (*editor, "themeLight");
        auto& goldChoice = control<juce::TextButton> (*editor, "themeGold");
        check (brightChoice.getButtonText() == "Bright" && goldChoice.getButtonText() == "Gold"
            && darkChoice.getRight() < brightChoice.getX() && brightChoice.getRight() < goldChoice.getX(),
            "Theme choices read Dark, Bright, Gold in left-to-right order");
        auto settings = render (*editor, "DCC-I-1.0.3-settings-light.png");
        check (settings.getPixelAt (4, 4) == juce::Colours::white, "Light theme actually renders a white console surface");
        control<juce::TextButton> (*editor, "consoleTab").onClick(); pump();
        for (auto* slider : { &frequency, &threshold })
        {
            // Model a value box retaining the previous explicit colour even
            // though its parent LookAndFeel already uses the Light palette.
            auto& label = valueLabel (*slider);
            label.setColour (juce::Label::textColourId, juce::Colours::white);
            label.setColour (juce::Label::textWhenEditingColourId, juce::Colours::white);
            label.setColour (juce::TextEditor::textColourId, juce::Colours::white);
        }
        panel.refresh();
        const auto checkValueColours = [&] (juce::Component& root, juce::Colour expected)
        {
            for (const auto* id : { "deesserFrequency", "deesserThreshold", "highpassFineFrequency", "lowpassFineFrequency", "highpassFineSlope", "lowpassFineSlope", "deesserFineRatio", "deesserFineKnee" })
            {
                auto& label = valueLabel (control<juce::Slider> (root, id));
                check (label.findColour (juce::Label::textColourId) == expected
                    && label.findColour (juce::Label::textWhenEditingColourId) == expected, "Actual value Label colors follow the theme, including cached boxes");
                {
                    label.showEditor(); auto* textEditor = label.getCurrentTextEditor();
                    check (textEditor && textEditor->findColour (juce::TextEditor::textColourId) == expected
                        && textEditor->findColour (juce::TextEditor::highlightedTextColourId) == expected,
                        "Typed and selected numeric text also has the correct contrast");
                    label.hideEditor (true);
                }
            }
        };
        checkValueColours (*editor, juce::Colours::black);
        { PreSpacePanel cold (a.getPluginHost()); cold.setLookAndFeel (&editor->getLookAndFeel()); cold.refresh(); checkValueColours (cold, juce::Colours::black); cold.setLookAndFeel (nullptr); }
        dirty.count = 0;
        control<juce::TextButton> (*editor, "themeGold").onClick(); pump (250);
        check (preferences->theme() == ConsoleTheme::Mode::gold && ConsoleTheme::isGold() && ! ConsoleTheme::isLight()
            && dirty.count == 0, "Gold applies globally without modifying project audio/state");
        check (! darkChoice.getToggleState() && ! brightChoice.getToggleState() && goldChoice.getToggleState(),
            "Gold has its own mutually exclusive selected state");
        checkValueColours (*editor, ConsoleTheme::text());
        const auto luminance = [] (juce::Colour c)
        {
            const auto linear = [] (float v) { return v <= .04045f ? v / 12.92f : std::pow ((v + .055f) / 1.055f, 2.4f); };
            return .2126f * linear (c.getFloatRed()) + .7152f * linear (c.getFloatGreen()) + .0722f * linear (c.getFloatBlue());
        };
        for (auto bg : { ConsoleTheme::background(), ConsoleTheme::surface(), ConsoleTheme::selection() })
            for (auto fg : { ConsoleTheme::text(), ConsoleTheme::secondary(), ConsoleTheme::accentText() })
                check ((luminance (fg) + .05f) / (luminance (bg) + .05f) >= 4.5f, "Gold normal, secondary and selected text retain readable contrast");
        check (editor->getLookAndFeel().findColour (juce::PopupMenu::textColourId) == ConsoleTheme::text()
            && editor->getLookAndFeel().findColour (juce::TextEditor::textColourId) == ConsoleTheme::text(),
            "Gold menus and editable text use the active palette");
        render (*editor, "DCC-I-1.0.3-prespace-gold.png");
        control<juce::TextButton> (*editor, "settingsTab").onClick(); pump();
        render (*editor, "DCC-I-1.0.3-settings-gold.png");
        { DCCIUiPreferences persisted; check (persisted.theme() == ConsoleTheme::Mode::gold, "Gold persists for a separate preference owner"); }
        preferences->setLanguage (5); pump(); render (*editor, "DCC-I-1.0.3-settings-gold-chinese.png");
        preferences->setLanguage (0); preferences->setLight (true); pump();
        control<juce::TextButton> (*editor, "consoleTab").onClick(); pump();
        checkValueColours (*editor, juce::Colours::black);
        render (*editor, "DCC-I-1.0.3-deesser-gr-light.png");
        a.getPluginHost().setPreSpaceSettings (originalPreSpace); pump (150);
        check (reductionMeter.getReduction() == 0, "Disabling DeEsser clears the GR display immediately");
        render (*editor, "DCC-I-1.0.3-prespace-light.png");
        for (auto theme : { ConsoleTheme::Mode::dark, ConsoleTheme::Mode::gold, ConsoleTheme::Mode::bright })
        {
            const bool light = theme == ConsoleTheme::Mode::bright;
            preferences->setTheme (theme); pump();
            auto& power = control<juce::TextButton> (*editor, "masterBypass");
            check (! power.getToggleState() && power.isEnabled(), "Processing power starts enabled and remains clickable");
            const auto activeAlpha = iconAlpha (power);
            power.onClick(); pump();
            check (a.getPluginHost().isMasterBypassed() && power.getToggleState() && power.isEnabled(),
                "Global bypass changes DSP state while remaining available to restore the chain");
            const auto bypassedAlpha = iconAlpha (power);
            check (bypassedAlpha > activeAlpha / 4 && bypassedAlpha < activeAlpha / 2,
                "Bypassed power dims like an inactive icon in both Dark and Light themes");
            render (*editor, theme == ConsoleTheme::Mode::gold ? "DCC-I-1.0.3-master-bypassed-gold.png" : light ? "DCC-I-1.0.3-master-bypassed-light.png" : "DCC-I-1.0.3-master-bypassed-dark.png");
            power.onClick(); pump();
            check (! a.getPluginHost().isMasterBypassed() && iconAlpha (power) == activeAlpha,
                "Clicking the dimmed power button restores processing and normal contrast");
        }
        // Every visible control must fit at the smallest supported window,
        // including both fine sections and the fixed-width horizontal card.
        for (const auto* id : { "highpassFineToggle", "lowpassFineToggle", "deesserFineToggle" })
        { auto& fineToggle = control<juce::TextButton> (*editor, id); fineToggle.setToggleState (true, juce::dontSendNotification); fineToggle.onClick(); }
        for (auto theme : { ConsoleTheme::Mode::dark, ConsoleTheme::Mode::gold, ConsoleTheme::Mode::bright })
        {
          const bool light = theme == ConsoleTheme::Mode::bright;
          preferences->setTheme (theme); pump();
          checkValueColours (*editor, light ? juce::Colours::black : ConsoleTheme::text());
          for (int mode : { 2, 3 })
            for (const auto size : { juce::Point<int> { 1120, 720 }, { 1440, 960 }, { 2000, 1100 } })
            {
                layout.setSelectedId (mode, juce::sendNotificationSync); editor->setSize (size.x, size.y); pump();
                auto& panel = *find (*editor, "preSpacePanel");
                for (auto* child : panel.getChildren()) if (child->isVisible())
                    check (! child->getBounds().isEmpty() && panel.getLocalBounds().contains (child->getBounds()), "Pre-Space controls stay inside their frame at every tested size/layout");
                for (const auto* prefix : { "highpass", "lowpass" })
                {
                    const auto id = juce::String (prefix);
                    const auto previous = find (panel, id + "SlopePrevious")->getBounds();
                    const auto selected = find (panel, id + "SlopePreset")->getBounds();
                    const auto next = find (panel, id + "SlopeNext")->getBounds();
                    check (previous.getY() == selected.getY() && next.getY() == selected.getY()
                        && previous.getRight() + 4 == selected.getX() && selected.getRight() + 4 == next.getX()
                        && selected.getWidth() >= 120, "Slope arrows and value retain separate, readable bounds at minimum size");
                }
                auto& effectFrame = *control<juce::TextButton> (*editor, "effectBypass").getParentComponent();
                for (auto* child : effectFrame.getChildren()) if (dynamic_cast<juce::Button*> (child) && child->isVisible())
                    check (effectFrame.getLocalBounds().contains (child->getBounds()), "Wrapper buttons remain inside the frame");
                check (nativeEditor->getWidth() == originalNativeSize.x && nativeEditor->getHeight() == originalNativeSize.y
                    && effectFrame.getLocalBounds().contains (nativeEditor->getBounds()), "Native editor keeps its full dimensions inside the wrapper");
                if (theme == ConsoleTheme::Mode::gold && size.x == 1120)
                {
                    render (*editor, mode == 2 ? "DCC-I-1.0.3-minimum-gold-vertical.png" : "DCC-I-1.0.3-minimum-gold-horizontal.png");
                    if (mode == 3) render (panel, "DCC-I-1.0.3-slopes-gold-150.png", 1.5f);
                }
                if (light && size.x == 1120) render (*editor, mode == 2 ? "DCC-I-1.0.3-minimum-light-vertical.png" : "DCC-I-1.0.3-minimum-light-horizontal.png");
                if (mode == 3 && size.x == 1120 && theme != ConsoleTheme::Mode::gold)
                {
                    render (panel, light ? "DCC-I-1.0.3-slopes-light-125.png" : "DCC-I-1.0.3-slopes-dark-125.png", 1.25f);
                    render (panel, light ? "DCC-I-1.0.3-slopes-light-150.png" : "DCC-I-1.0.3-slopes-dark-150.png", 1.5f);
                    render (panel, light ? "DCC-I-1.0.3-slopes-light-200.png" : "DCC-I-1.0.3-slopes-dark-200.png", 2.0f);
                }
            }
        }
        editor->setSize (1440, 960); layout.setSelectedId (2, juce::sendNotificationSync); pump();
        {
            juce::Component owner, foreign; juce::TextButton foreignButton { "Foreign" }; foreign.addAndMakeVisible (foreignButton);
            ConsoleTooltipWindow tips (owner);
            check (tips.getParentComponent() == nullptr && ! owner.isParentOf (&tips), "Console tooltips use an independent surface above native plugin views");
            foreignButton.setTooltip ("Another window's tip");
            check (tips.getTipFor (foreignButton).isEmpty(), "Floating tooltip lookup stays scoped to its console");
            const juce::Rectangle<int> screen { 0, 0, 1920, 1080 };
            const juce::String message ("Use keyboard 1-4 for this effect. Only one effect can be armed at a time. Text entry is excluded.");
            for (const auto point : { juce::Point<int> { 1, 1 }, { 1918, 1 }, { 1, 1078 }, { 1918, 1078 } })
                check (screen.contains (editor->getLookAndFeel().getTooltipBounds (message, point, screen)), "Wrapped tooltips fit within every tested screen edge");
            tips.detachOwner();
        }
        DCCIUiPreferences external; check (external.light(), "Theme persists for a separate preference owner");
        check (external.setLight (false), "External dark preference saves"); preferences->reload(); pump();
        check (! preferences->light() && ! ConsoleTheme::isLight(), "Theme changes synchronize across preference owners");
        check (ConsoleTestFixture::GainEffect::editorsCreated.load() == initialEditors, "Theme changes preserve native editors");
        preferences->setLanguage (0); preferences->setLight (true); editor->setSize (1120, 720); pump();
        auto& combo = control<juce::ComboBox> (*editor, "chainLayoutOverride");
        auto& button = control<juce::TextButton> (*editor, "filtersEnable");
        const auto comboHeight = editor->getLookAndFeel().getComboBoxFont (combo).getHeight();
        const auto buttonHeight = editor->getLookAndFeel().getTextButtonFont (button, button.getHeight()).getHeight();
        const auto numberHeight = editor->getLookAndFeel().getLabelFont (valueLabel (frequency)).getHeight();
        const auto textStyleFlags = editor->getLookAndFeel().getComboBoxFont (combo).getStyleFlags();
        for (int language = 0; language < DCCILocalisation::languageCount; ++language)
        {
            preferences->setLanguage (language); pump();
            const auto comboFont = editor->getLookAndFeel().getComboBoxFont (combo);
            const auto buttonFont = editor->getLookAndFeel().getTextButtonFont (button, button.getHeight());
            const auto numberFont = editor->getLookAndFeel().getLabelFont (valueLabel (frequency));
            check (comboFont.getTypefaceName().isNotEmpty() && buttonFont.getTypefaceName() == comboFont.getTypefaceName()
                && numberFont.getTypefaceName() == ConsoleTheme::fontFamily(), "Localized labels use a suitable family while numeric values retain the brand family");
            const bool chinese = language == 5 || language == 6;
            const float expectedScale = chinese ? 1.12f : 1.0f;
            check (std::abs (comboFont.getHeight() - comboHeight * expectedScale) < .001f
                && std::abs (buttonFont.getHeight() - buttonHeight * expectedScale) < .001f
                && numberFont.getHeight() == numberHeight && comboFont.getStyleFlags() == textStyleFlags
                && buttonFont.getStyleFlags() == textStyleFlags,
                "Chinese text is twelve percent larger while numeric values and role weights stay stable");
            if (language == 4)
            {
               #if JUCE_MAC
                const auto* expectedStyle = "W4";
               #elif JUCE_WINDOWS
                const auto* expectedStyle = "Semibold";
               #else
                const auto* expectedStyle = "Medium";
               #endif
                check (comboFont.getTypefaceStyle() == expectedStyle && buttonFont.getTypefaceStyle() == expectedStyle,
                    "Japanese text uses a slightly heavier regular style without becoming bold");
            }
            const auto popupFont = editor->getLookAndFeel().getPopupMenuFont();
            const auto expectedPopupFont = DCCILocalisation::readableFont (ConsoleTheme::font (13.0f),
                DCCILocalisation::text ("Temporarily Bypass Group Link"));
            check (popupFont.getHeight() == expectedPopupFont.getHeight() && popupFont.getTypefaceName() == expectedPopupFont.getTypefaceName()
                && popupFont.getTypefaceStyle() == expectedPopupFont.getTypefaceStyle(),
                "Popup menus use the active language's native font, visual size and weight");
            const auto name = juce::String ("DCC-I-2.0.2-minimum-") + DCCILocalisation::codes[language] + "-light.png";
            render (*editor, name.toRawUTF8());
        }
        preferences->setLanguage (0); preferences->setLight (false); editor->setSize (1440, 960); pump(); a.removeListener (&dirty);
        auto* browserFilter = find (*editor, "manufacturerFilter");
        auto& tracks = control<juce::ListBox> (*editor, "channelList");
        const auto beforeSwitch = ConsoleTestFixture::GainEffect::editorsCreated.load();
        tracks.getModel()->listBoxItemClicked (1, click (tracks));
        check (control<juce::Label> (*editor, "trackName").getText() == "Track B", "Track selection updates before native factories run");
        check (find (*editor, "manufacturerFilter") == browserFilter && ConsoleTestFixture::GainEffect::editorsCreated.load() == beforeSwitch,
            "Track selection reuses the browser and defers native factories");
        tracks.getModel()->listBoxItemClicked (0, click (tracks)); tracks.getModel()->listBoxItemClicked (1, click (tracks));
        juce::Component openMenu; openMenu.enterModalState (false); pump (100);
        check (ConsoleTestFixture::GainEffect::editorsCreated.load() == beforeSwitch, "Native factories wait while a popup is open");
        openMenu.exitModalState (0); pump (200);
        check (ConsoleTestFixture::GainEffect::editorsCreated.load() == beforeSwitch + 1 && control<juce::Label> (*editor, "trackName").getText() == "Track B",
            "Rapid track requests build only the final chain");
        check (! control<juce::Label> (*editor, "chainLoading").isVisible() && find (*editor, "jumpToPlugin"), "The selected chain automatically shows its interface");
        editor.reset(); a.getPluginHost().shutdown(); b.getPluginHost().shutdown(); pump (300);
        root.deleteRecursively();
        std::cout << "Live readouts, same-track layout labels, preset grids, console fonts, persistent Dark/Bright/Gold themes and coalesced track switching passed.\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; root.deleteRecursively(); return 1; }
}
