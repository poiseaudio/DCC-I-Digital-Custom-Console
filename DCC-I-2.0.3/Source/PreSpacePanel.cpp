#include "UiBuildIdentity.h"
DCCI_UI_BUILD_IDENTITY (prespace)
#include "PreSpacePanel.h"
#include "ConsoleWidgets.h"
using DCCILocalisation::text;

namespace
{
bool fineModifier (const juce::ModifierKeys& modifiers)
{
   #if JUCE_MAC
    return modifiers.isCommandDown();
   #else
    return modifiers.isCtrlDown();
   #endif
}
void range (juce::Slider& slider, const PreSpaceFX::FineRange& values, double step, double current)
{
    slider.setRange (values.minimum, values.maximum, step);
    slider.setSkewFactor (1);
    if (values.centre > values.minimum && values.centre < values.maximum) slider.setSkewFactorFromMidPoint (values.centre);
    slider.setValue (current, juce::dontSendNotification);
}
juce::String ratioText (double strength)
{
    const auto value = PreSpaceFX::ratioFromStrength (strength);
    return value == 0 ? juce::String ("INF:1") : juce::String (value, value < 100 ? 3 : 1) + ":1";
}
}

DCCIFineSlider::DCCIFineSlider()
{
    setSliderStyle (juce::Slider::LinearHorizontal); setTextBoxStyle (juce::Slider::TextBoxRight, false, 88, 28);
    getProperties().set ("DCCIControlSlider", true);
    setScrollWheelEnabled (true);
    refreshValueColours();
}
void DCCIFineSlider::lookAndFeelChanged()
{
    juce::Slider::lookAndFeelChanged();
    refreshValueColours();
}
void DCCIFineSlider::refreshValueColours()
{
    // JUCE copies slider colours onto the value Label and its text editor.
    // Refresh those explicit copies as well as the inherited palette, even
    // when a platform/theme notification arrives after the box was created.
    for (auto* child : getChildren()) if (auto* label = dynamic_cast<juce::Label*> (child))
    {
        label->setColour (juce::Label::textColourId, ConsoleTheme::text());
        label->setColour (juce::Label::textWhenEditingColourId, ConsoleTheme::text());
        label->setColour (juce::Label::backgroundColourId, ConsoleTheme::surface());
        label->setColour (juce::Label::backgroundWhenEditingColourId, ConsoleTheme::surface());
        label->setColour (juce::Label::outlineColourId, ConsoleTheme::border());
        label->setColour (juce::Label::outlineWhenEditingColourId, ConsoleTheme::accent());
        label->setColour (juce::TextEditor::textColourId, ConsoleTheme::text());
        label->setColour (juce::TextEditor::backgroundColourId, ConsoleTheme::surface());
        label->setColour (juce::TextEditor::highlightColourId, ConsoleTheme::selection());
        label->setColour (juce::TextEditor::highlightedTextColourId, ConsoleTheme::text());
        if (auto* editor = label->getCurrentTextEditor())
        {
            if (editor->findColour (juce::TextEditor::textColourId) != ConsoleTheme::text())
            { editor->setColour (juce::TextEditor::textColourId, ConsoleTheme::text()); editor->applyColourToAllText (ConsoleTheme::text()); }
            editor->setColour (juce::TextEditor::backgroundColourId, ConsoleTheme::surface());
            editor->setColour (juce::TextEditor::highlightColourId, ConsoleTheme::selection());
            editor->setColour (juce::TextEditor::highlightedTextColourId, ConsoleTheme::text());
        }
    }
}
void DCCIFineSlider::mouseDown (const juce::MouseEvent& event)
{
    fine = fineModifier (event.mods) && event.position.x < getWidth() - getTextBoxWidth();
    startValue = getValue();
    if (fine) { if (onDragStart) onDragStart(); } else juce::Slider::mouseDown (event);
}
void DCCIFineSlider::mouseDrag (const juce::MouseEvent& event)
{
    if (fine) setValue (startValue + (event.getDistanceFromDragStartX() - event.getDistanceFromDragStartY()) * (getMaximum() - getMinimum()) / 12000.0);
    else juce::Slider::mouseDrag (event);
}
void DCCIFineSlider::mouseUp (const juce::MouseEvent& event)
{
    if (fine) { fine = false; if (onDragEnd) onDragEnd(); } else juce::Slider::mouseUp (event);
}
void DCCIFineSlider::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (fineModifier (event.mods))
    {
        const float delta = wheel.deltaY != 0 ? wheel.deltaY : wheel.deltaX;
        const auto step = getInterval() > 0 ? getInterval() : (getMaximum() - getMinimum()) / 10000.0;
        if (delta != 0) setValue (getValue() + (delta > 0 ? 1 : -1) * step);
    }
    else juce::Slider::mouseWheelMove (event, wheel);
}

DCCIGainReductionMeter::DCCIGainReductionMeter()
{
    setComponentID ("deesserGainReduction"); setInterceptsMouseClicks (true, false);
    setTooltip ("DeEsser gain reduction in dB. The bar shows 0-24 dB; the numeric value continues above 24 dB.");
}
void DCCIGainReductionMeter::setReduction (float value)
{
    const auto next = std::isfinite (value) ? juce::jmax (0.0f, value) : 0.0f;
    if (std::abs (next - reduction) < .01f && (next != 0 || reduction == 0)) return;
    reduction = next; repaint();
}
void DCCIGainReductionMeter::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds(); const auto width = static_cast<float> (getWidth());
    g.fillAll (ConsoleTheme::panel());
    g.setColour (ConsoleTheme::text()); g.setFont (ConsoleTheme::font (11.0f));
    g.drawText ("GR", bounds.withHeight (16), juce::Justification::centredLeft);
    g.drawText (juce::String (reduction, 1) + " dB", bounds.withHeight (16), juce::Justification::centredRight);
    const juce::Rectangle<float> bar (0, 18, width, 7);
    g.setColour (ConsoleTheme::meterWell()); g.fillRoundedRectangle (bar, 2);
    if (reduction > 0)
    { g.setColour (ConsoleTheme::accent()); g.fillRoundedRectangle (bar.withWidth (width * juce::jlimit (0.0f, 1.0f, reduction / 24.0f)), 2); }
    g.setColour (ConsoleTheme::secondary()); g.setFont (ConsoleTheme::font (9.0f));
    for (int db : { 0, 6, 12, 18, 24 })
    {
        const auto x = juce::roundToInt (width * static_cast<float> (db) / 24.0f);
        g.drawVerticalLine (juce::jlimit (0, getWidth() - 1, x), 26, 28);
        const auto labelWidth = db == 24 ? 24 : 20;
        g.drawText (db == 24 ? "24+" : juce::String (db),
            juce::Rectangle<int> (juce::jlimit (0, getWidth() - labelWidth, x - labelWidth / 2), 29, labelWidth, 11), juce::Justification::centred);
    }
}

PreSpacePanel::PreSpacePanel (PluginHost& h) : host (h)
{
    setOpaque (true); setComponentID ("preSpacePanel");
    frequencyLabel.setText ("Frequency", juce::dontSendNotification); thresholdLabel.setText ("Threshold", juce::dontSendNotification);
    hpLabel.setText ("HPF", juce::dontSendNotification); lpLabel.setText ("LPF", juce::dontSendNotification);
    ratioFineLabel.setText ("Ratio", juce::dontSendNotification); kneeLabel.setText ("Knee", juce::dontSendNotification);
    ratioLabel.getProperties().set ("DCCIKeepText", true);
    for (auto* label : { &frequencyLabel, &thresholdLabel, &hpLabel, &lpLabel, &ratioLabel, &ratioFineLabel, &kneeLabel }) label->setFont (ConsoleTheme::font (12.0f));
    frequency.setRange (2000, 16000, 1); frequency.setTextValueSuffix (" Hz"); frequency.setSkewFactorFromMidPoint (5000);
    frequency.setNumDecimalPlacesToDisplay (0); threshold.setNumDecimalPlacesToDisplay (1);
    threshold.setRange (-96, 0, .1); threshold.setTextValueSuffix (" dB");
    ratioFine.setRange (.5, 1, 0); ratioFine.textFromValueFunction = ratioText;
    ratioFine.valueFromTextFunction = [] (const juce::String& value)
    { return value.containsIgnoreCase ("inf") || value.contains (juce::String::fromUTF8 ("∞")) ? 1.0 : PreSpaceFX::ratioStrength (juce::jlimit (2.0, 10000.0, value.getDoubleValue())); };
    kneeFine.setRange (.5, 6, 0); kneeFine.setNumDecimalPlacesToDisplay (3); kneeFine.setTextValueSuffix (" dB");
    frequency.setComponentID ("deesserFrequency"); threshold.setComponentID ("deesserThreshold");
    deesserOn.setComponentID ("deesserEnable"); filtersOn.setComponentID ("filtersEnable");
    hpFine.setComponentID ("highpassFineToggle"); lpFine.setComponentID ("lowpassFineToggle");
    deesserFine.setComponentID ("deesserFineToggle"); ratioFine.setComponentID ("deesserFineRatio"); kneeFine.setComponentID ("deesserFineKnee");
    hpOrder.setComponentID ("highpassSlopePreset"); lpOrder.setComponentID ("lowpassSlopePreset");
    hpSlopePrevious.setComponentID ("highpassSlopePrevious"); hpSlopeNext.setComponentID ("highpassSlopeNext");
    lpSlopePrevious.setComponentID ("lowpassSlopePrevious"); lpSlopeNext.setComponentID ("lowpassSlopeNext");
    hpFrequency.setComponentID ("highpassFineFrequency"); lpFrequency.setComponentID ("lowpassFineFrequency");
    hpSlope.setComponentID ("highpassFineSlope"); lpSlope.setComponentID ("lowpassFineSlope");
    deesserOn.onClick = [this] { auto s = host.getPreSpaceSettings(); s.deesser = ! s.deesser; host.setPreSpaceSettings (s); refresh(); };
    filtersOn.onClick = [this] { auto s = host.getPreSpaceSettings(); s.filters = ! s.filters; host.setPreSpaceSettings (s); refresh(); };
    for (auto* button : { &hpFine, &lpFine, &deesserFine })
    {
        button->setClickingTogglesState (true);
        button->onClick = [this]
        {
            if (sizeChanged) sizeChanged();
            // Filter fine controls do not change preferredHeight(). A parent
            // relayout may therefore leave our bounds unchanged and skip JUCE's
            // resized callback. Always apply the new visibility immediately.
            resized();
        };
    }
    const auto presets = [this] (auto& buttons, const auto& values, bool highpass)
    {
        for (int i = 0; i < static_cast<int> (buttons.size()); ++i)
        {
            auto& button = buttons[static_cast<std::size_t> (i)];
            const auto hz = values[static_cast<std::size_t> (i)];
            const auto label = i == 0 ? text ("Off") : hz >= 1000 ? juce::String (static_cast<int> (hz / 1000)) + "k" : juce::String (static_cast<int> (hz));
            button.setButtonText (label);
            button.setComponentID (juce::String (highpass ? "highpassPreset-" : "lowpassPreset-") + juce::String (i));
            button.getProperties().set ("DCCIKeepText", true);
            button.setRadioGroupId (highpass ? 9101 : 9102); button.setClickingTogglesState (true);
            button.onClick = [this, highpass, i] { selectPreset (highpass, i); };
            addAndMakeVisible (button);
        }
    };
    presets (hpButtons, PreSpaceFX::hpPresets, true); presets (lpButtons, PreSpaceFX::lpPresets, false);
    for (int i = 0; i < static_cast<int> (ratioButtons.size()); ++i)
    {
        auto& button = ratioButtons[static_cast<std::size_t> (i)];
        const auto value = PreSpaceFX::ratios[static_cast<std::size_t> (i)];
        button.setButtonText (value == 0 ? "INF:1" : juce::String (static_cast<int> (value)) + ":1");
        button.getProperties().set ("DCCIKeepText", true);
        button.setComponentID ("deesserRatio-" + juce::String (i));
        button.setRadioGroupId (9103); button.setClickingTogglesState (true);
        button.setTooltip ("Choose a ratio. Its rounded knee becomes softer at higher ratios. Fine tune adjusts both controls.");
        button.onClick = [this, i] { selectRatio (i); }; addAndMakeVisible (button);
    }
    for (int i = 0; i < 4; ++i)
    { hpOrder.addItem (juce::String (static_cast<int> (PreSpaceFX::slopes[static_cast<std::size_t> (i)])) + " dB/Oct", i + 1); lpOrder.addItem (hpOrder.getItemText (i), i + 1); }
    hpOrder.onChange = [this] { configureFine (true, false, true); apply(); refreshSlopeButtons(); };
    lpOrder.onChange = [this] { configureFine (false, false, true); apply(); refreshSlopeButtons(); };
    hpSlopePrevious.onClick = [this] { stepSlope (true, -1); }; hpSlopeNext.onClick = [this] { stepSlope (true, 1); };
    lpSlopePrevious.onClick = [this] { stepSlope (false, -1); }; lpSlopeNext.onClick = [this] { stepSlope (false, 1); };
    for (auto* button : { &hpSlopePrevious, &lpSlopePrevious }) button->setTooltip ("Lower slope");
    for (auto* button : { &hpSlopeNext, &lpSlopeNext }) button->setTooltip ("Higher slope");
    for (auto* slider : { &frequency, &threshold, &hpFrequency, &lpFrequency, &hpSlope, &lpSlope, &ratioFine, &kneeFine })
    {
        slider->setTooltip ("Drag to adjust. Hold Cmd on Mac or Ctrl on Windows for fine adjustment. Values can also be typed.");
        slider->onDragStart = [this] { beginGesture(); };
        slider->onDragEnd = [this] { endGesture(); };
        slider->onValueChange = [this] { apply (! dragging); };
        addAndMakeVisible (*slider);
    }
    ratioFine.onValueChange = [this]
    {
        if (updating) return;
        const auto reference = dragging ? gestureStart : host.getPreSpaceSettings();
        const auto next = PreSpaceFX::ratioFromStrength (ratioFine.getValue());
        // Fine ratio movement follows the default knee progression while
        // retaining the user's knee offset. A preset resets the pair.
        kneeFine.setValue (juce::jlimit (.5, 6.0, static_cast<double> (reference.knee)
            + PreSpaceFX::defaultKnee (next) - PreSpaceFX::defaultKnee (reference.ratio)), juce::dontSendNotification);
        apply (! dragging); refreshRatioButtons();
    };
    for (auto* slider : { &hpFrequency, &lpFrequency }) { slider->setTextValueSuffix (" Hz"); slider->setNumDecimalPlacesToDisplay (0); }
    for (auto* slider : { &hpSlope, &lpSlope }) { slider->setTextValueSuffix (" dB/Oct"); slider->setNumDecimalPlacesToDisplay (1); }
    for (auto* component : std::initializer_list<juce::Component*> { &deesserOn, &filtersOn, &frequencyLabel, &thresholdLabel, &hpLabel, &lpLabel, &hpOrder, &lpOrder, &hpFine, &lpFine,
                                                                  &hpSlopePrevious, &hpSlopeNext, &lpSlopePrevious, &lpSlopeNext, &gainReduction,
                                                                  &ratioLabel, &ratioFineLabel, &kneeLabel, &deesserFine }) addAndMakeVisible (component);
    DCCILocalisation::bindStaticText (*this); refresh();
}

void PreSpacePanel::beginGesture() { gestureStart = host.getPreSpaceSettings(); dragging = host.beginConsoleGesture(); }
void PreSpacePanel::endGesture()
{
    if (! dragging) return;
    dragging = false; const auto after = host.getPreSpaceSettings();
    const auto before = gestureStart; const auto weak = host.weak_from_this();
    if (before == after) { host.finishConsoleGesture(); return; }
    host.finishConsoleGesture ([weak, before, after] (bool undo, juce::String& error)
    {
        if (auto h = weak.lock()) { h->setPreSpaceSettings (undo ? before : after, false); return true; }
        error = "Channel closed."; return false;
    }, "Change Pre-Space FX");
}

void PreSpacePanel::configureFine (bool highpass, bool resetFrequency, bool resetSlope)
{
    if (updating) return;
    const juce::ScopedValueSetter<bool> guard (updating, true);
    auto& order = highpass ? hpOrder : lpOrder;
    auto& hz = highpass ? hpFrequency : lpFrequency; auto& slope = highpass ? hpSlope : lpSlope;
    const auto s = host.getPreSpaceSettings();
    const int selected = highpass ? hpPreset : lpPreset, slopeIndex = juce::jmax (0, order.getSelectedId() - 1);
    if (selected > 0)
    {
        const auto r = highpass ? PreSpaceFX::fineRange (PreSpaceFX::hpPresets, selected) : PreSpaceFX::fineRange (PreSpaceFX::lpPresets, selected);
        range (hz, r, 1, resetFrequency ? r.centre : highpass ? s.hpFrequency : s.lpFrequency);
    }
    else
        range (hz, highpass ? PreSpaceFX::FineRange { 100, 100, 1000 } : PreSpaceFX::FineRange { 3000, 20000, 20000 }, 1, highpass ? s.hpFrequency : s.lpFrequency);
    const auto r = PreSpaceFX::fineRange (PreSpaceFX::slopes, slopeIndex, .1f);
    range (slope, r, .1, resetSlope ? r.centre : highpass ? s.hpSlope : s.lpSlope);
}

void PreSpacePanel::selectPreset (bool highpass, int selected)
{
    (highpass ? hpPreset : lpPreset) = selected;
    configureFine (highpass, true, false);
    apply(); refresh();
}

void PreSpacePanel::stepSlope (bool highpass, int direction)
{
    auto& order = highpass ? hpOrder : lpOrder;
    const auto selected = juce::jlimit (1, order.getNumItems(), order.getSelectedId() + direction);
    // Use exactly the dropdown's edit path: one history action, reset the
    // slope's fine value, and leave both frequency and the other filter alone.
    if (selected != order.getSelectedId()) order.setSelectedId (selected, juce::sendNotificationSync);
}

void PreSpacePanel::refreshSlopeButtons()
{
    hpSlopePrevious.setEnabled (hpOrder.getSelectedId() > 1); hpSlopeNext.setEnabled (hpOrder.getSelectedId() < hpOrder.getNumItems());
    lpSlopePrevious.setEnabled (lpOrder.getSelectedId() > 1); lpSlopeNext.setEnabled (lpOrder.getSelectedId() < lpOrder.getNumItems());
}

void PreSpacePanel::selectRatio (int index)
{
    if (updating) return;
    auto settings = host.getPreSpaceSettings();
    settings.ratio = PreSpaceFX::ratios[static_cast<std::size_t> (index)];
    settings.knee = PreSpaceFX::knees[static_cast<std::size_t> (index)];
    host.setPreSpaceSettings (settings); refresh();
}

void PreSpacePanel::refreshRatioButtons()
{
    const auto value = PreSpaceFX::ratioFromStrength (ratioFine.getValue());
    bool exactPreset = false;
    for (std::size_t i = 0; i < ratioButtons.size(); ++i)
    {
        const bool selected = std::abs (value - PreSpaceFX::ratios[i]) < 1e-5f;
        exactPreset = exactPreset || selected; ratioButtons[i].setToggleState (selected, juce::dontSendNotification);
    }
    ratioLabel.setText (exactPreset ? text ("Ratio") : DCCILocalisation::format ("Ratio: {0}", ratioText (ratioFine.getValue())), juce::dontSendNotification);
}

void PreSpacePanel::apply (bool record)
{
    if (updating) return;
    auto s = host.getPreSpaceSettings();
    s.frequency = static_cast<float> (frequency.getValue()); s.threshold = static_cast<float> (threshold.getValue());
    s.ratio = PreSpaceFX::ratioFromStrength (ratioFine.getValue()); s.knee = static_cast<float> (kneeFine.getValue());
    s.hpPreset = hpPreset; s.lpPreset = lpPreset;
    s.hpFrequency = static_cast<float> (hpFrequency.getValue()); s.lpFrequency = static_cast<float> (lpFrequency.getValue());
    s.hpOrder = juce::jmax (0, hpOrder.getSelectedId() - 1); s.lpOrder = juce::jmax (0, lpOrder.getSelectedId() - 1);
    s.hpSlope = static_cast<float> (hpSlope.getValue()); s.lpSlope = static_cast<float> (lpSlope.getValue());
    host.setPreSpaceSettings (s, record);
}

void PreSpacePanel::refresh()
{
    for (auto* slider : { &frequency, &threshold, &hpFrequency, &lpFrequency, &hpSlope, &lpSlope, &ratioFine, &kneeFine }) slider->refreshValueColours();
    refreshMeter();
    if (dragging) return;
    const auto s = host.getPreSpaceSettings();
    hpButtons[0].setButtonText (text ("Off")); lpButtons[0].setButtonText (text ("Off"));
    updating = true;
    deesserOn.setToggleState (s.deesser, juce::dontSendNotification); filtersOn.setToggleState (s.filters, juce::dontSendNotification);
    frequency.setValue (s.frequency, juce::dontSendNotification); threshold.setValue (s.threshold, juce::dontSendNotification);
    ratioFine.setValue (PreSpaceFX::ratioStrength (s.ratio), juce::dontSendNotification); kneeFine.setValue (s.knee, juce::dontSendNotification);
    hpPreset = s.hpPreset; lpPreset = s.lpPreset;
    for (int i = 0; i < static_cast<int> (hpButtons.size()); ++i) hpButtons[static_cast<std::size_t> (i)].setToggleState (i == hpPreset, juce::dontSendNotification);
    for (int i = 0; i < static_cast<int> (lpButtons.size()); ++i) lpButtons[static_cast<std::size_t> (i)].setToggleState (i == lpPreset, juce::dontSendNotification);
    hpOrder.setSelectedId (s.hpOrder + 1, juce::dontSendNotification); lpOrder.setSelectedId (s.lpOrder + 1, juce::dontSendNotification);
    updating = false; configureFine (true, false, false); configureFine (false, false, false); refreshSlopeButtons(); refreshRatioButtons(); resized();
}

void PreSpacePanel::refreshMeter() { gainReduction.setReduction (host.getDeesserReduction()); }

void PreSpacePanel::paint (juce::Graphics& g)
{
    g.fillAll (ConsoleTheme::panel()); g.setColour (ConsoleTheme::border()); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1), 7, 1);
    g.drawVerticalLine (getWidth() / 3, 12, static_cast<float> (getHeight() - 12));
}
void PreSpacePanel::resized()
{
    auto area = getLocalBounds().reduced (12); const int firstWidth = getWidth() / 3 - 24;
    auto deess = area.removeFromLeft (firstWidth); area.removeFromLeft (24);
    deesserOn.setBounds (deess.removeFromTop (28)); deess.removeFromTop (6);
    frequencyLabel.setBounds (deess.removeFromTop (22)); frequency.setBounds (deess.removeFromTop (36));
    deess.removeFromTop (6); thresholdLabel.setBounds (deess.removeFromTop (22)); threshold.setBounds (deess.removeFromTop (36));
    deess.removeFromTop (6); ratioLabel.setBounds (deess.removeFromTop (22));
    const auto grid = deess.removeFromTop (56); const auto cell = (grid.getWidth() - 8) / 3;
    for (int i = 0; i < static_cast<int> (ratioButtons.size()); ++i)
    {
        const auto col = i % 3;
        ratioButtons[static_cast<std::size_t> (i)].setBounds (grid.getX() + col * (cell + 4), grid.getY() + (i / 3) * 30,
            col == 2 ? grid.getWidth() - 2 * (cell + 4) : cell, 26);
    }
    deess.removeFromTop (6); deesserFine.setBounds (deess.removeFromTop (26));
    const bool showFine = deesserFine.getToggleState();
    for (auto* component : std::initializer_list<juce::Component*> { &ratioFineLabel, &ratioFine, &kneeLabel, &kneeFine }) component->setVisible (showFine);
    if (showFine)
    {
        deess.removeFromTop (6); ratioFineLabel.setBounds (deess.removeFromTop (22)); ratioFine.setBounds (deess.removeFromTop (32));
        deess.removeFromTop (6); kneeLabel.setBounds (deess.removeFromTop (22)); kneeFine.setBounds (deess.removeFromTop (32));
    }
    deess.removeFromTop (6); gainReduction.setBounds (deess.removeFromTop (40));
    filtersOn.setBounds (area.removeFromTop (28)); area.removeFromTop (4);
    const int w = (area.getWidth() - 12) / 2; auto left = area.removeFromLeft (w); area.removeFromLeft (12); auto right = area;
    const auto filter = [] (juce::Rectangle<int> box, juce::Label& label, auto& buttons, int columns, int selected, juce::ComboBox& order,
                           juce::TextButton& previous, juce::TextButton& next, juce::TextButton& fine, juce::Slider& frequency, juce::Slider& slope)
    {
        label.setBounds (box.removeFromTop (22));
        auto grid = box.removeFromTop (86);
        const int cell = (grid.getWidth() - (columns - 1) * 4) / columns;
        for (int i = 0; i < static_cast<int> (buttons.size()); ++i)
        {
            const int col = i % columns;
            buttons[static_cast<std::size_t> (i)].setBounds (grid.getX() + col * (cell + 4), grid.getY() + (i / columns) * 30,
                col == columns - 1 ? grid.getWidth() - col * (cell + 4) : cell, 26);
        }
        box.removeFromTop (8);
        auto slopeRow = box.removeFromTop (28);
        previous.setBounds (slopeRow.removeFromLeft (28)); slopeRow.removeFromLeft (4);
        next.setBounds (slopeRow.removeFromRight (28)); slopeRow.removeFromRight (4); order.setBounds (slopeRow);
        box.removeFromTop (6); fine.setBounds (box.removeFromTop (26));
        frequency.setVisible (fine.getToggleState()); slope.setVisible (fine.getToggleState());
        if (fine.getToggleState()) { box.removeFromTop (8); frequency.setBounds (box.removeFromTop (32)); box.removeFromTop (6); slope.setBounds (box.removeFromTop (32)); }
        frequency.setEnabled (selected > 0);
    };
    filter (left, hpLabel, hpButtons, 3, hpPreset, hpOrder, hpSlopePrevious, hpSlopeNext, hpFine, hpFrequency, hpSlope);
    filter (right, lpLabel, lpButtons, 4, lpPreset, lpOrder, lpSlopePrevious, lpSlopeNext, lpFine, lpFrequency, lpSlope);
}
