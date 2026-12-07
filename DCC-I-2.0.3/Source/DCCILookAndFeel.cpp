#include "DCCILookAndFeel.h"
#include "ConsoleWidgets.h"
#include "Localisation.h"

namespace
{
bool nativeText (const juce::Component& component)
{
    for (auto* item = &component; item != nullptr; item = item->getParentComponent())
        if (static_cast<bool> (item->getProperties()["DCCINativeText"])) return true;
    return false;
}
juce::Font languageFont (juce::Font font)
{
    return DCCILocalisation::currentLanguage.load() >= 4
        ? DCCILocalisation::readableFont (font, DCCILocalisation::text ("Temporarily Bypass Group Link"))
        : font;
}
juce::TextLayout tooltipLayout (const juce::String& text, juce::Colour colour, juce::TypefaceMetricsKind metrics)
{
    juce::AttributedString content;
    content.setWordWrap (juce::AttributedString::WordWrap::byChar);
    content.setJustification (juce::Justification::centred);
    content.append (text, DCCILocalisation::readableFont (ConsoleTheme::font (13.0f, juce::Font::bold).withMetricsKind (metrics), text), colour);
    juce::TextLayout layout; layout.createLayoutWithBalancedLineLengths (content, 400.0f);
    return layout;
}
}

juce::Font DCCILookAndFeel::getLabelFont (juce::Label& label)
{
    auto font = juce::LookAndFeel_V4::getLabelFont (label);
    if (nativeText (label)) return font;
    font.setTypefaceName (ConsoleTheme::fontFamily());
    return DCCILocalisation::readableFont (font, label.getText());
}
juce::Font DCCILookAndFeel::getComboBoxFont (juce::ComboBox& box)
{ return nativeText (box) ? juce::LookAndFeel_V4::getComboBoxFont (box) : DCCILocalisation::readableFont (ConsoleTheme::font (12.0f), box.getText().isEmpty() ? box.getTextWhenNothingSelected() : box.getText()); }
juce::Font DCCILookAndFeel::getTextButtonFont (juce::TextButton& button, int height)
{ return nativeText (button) ? juce::LookAndFeel_V4::getTextButtonFont (button, height) : DCCILocalisation::readableFont (ConsoleTheme::font (11.0f), button.getButtonText()); }
void DCCILookAndFeel::drawComboBoxTextWhenNothingSelected (juce::Graphics& g, juce::ComboBox& box, juce::Label& label)
{
    if (nativeText (box)) { juce::LookAndFeel_V4::drawComboBoxTextWhenNothingSelected (g, box, label); return; }
    g.setFont (getComboBoxFont (box));
    g.setColour ((ConsoleTheme::isLight() ? ConsoleTheme::text() : ConsoleTheme::secondary()).withMultipliedAlpha (box.isEnabled() ? 1.0f : .32f));
    g.drawFittedText (box.getTextWhenNothingSelected(), getLabelBorderSize (label).subtractedFrom (label.getLocalBounds()), label.getJustificationType(), 1);
}
juce::Label* DCCILookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* label = juce::LookAndFeel_V4::createSliderTextBox (slider);
    if (! nativeText (slider))
    {
        label->getProperties().set ("DCCIKeepText", true);
        label->setFont (ConsoleTheme::font (12.0f));
    }
    return label;
}
juce::Font DCCILookAndFeel::getPopupMenuFont() { return languageFont (ConsoleTheme::font (13.0f)); }
juce::Font DCCILookAndFeel::getAlertWindowTitleFont() { return languageFont (ConsoleTheme::font (20.0f)); }
juce::Font DCCILookAndFeel::getAlertWindowMessageFont() { return languageFont (ConsoleTheme::font (13.0f)); }
juce::Font DCCILookAndFeel::getAlertWindowFont() { return languageFont (ConsoleTheme::font (13.0f)); }
juce::Rectangle<int> DCCILookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> position, juce::Rectangle<int> parent)
{
    const auto layout = tooltipLayout (text, juce::Colours::black, getDefaultMetricsKind());
    const auto width = juce::roundToInt (layout.getWidth() + 14), height = juce::roundToInt (layout.getHeight() + 6);
    return juce::Rectangle<int> (position.x > parent.getCentreX() ? position.x - width - 12 : position.x + 24,
                                position.y > parent.getCentreY() ? position.y - height - 6 : position.y + 6, width, height).constrainedWithin (parent);
}
void DCCILookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    g.fillAll (findColour (juce::TooltipWindow::backgroundColourId));
   #if ! JUCE_MAC
    g.setColour (findColour (juce::TooltipWindow::outlineColourId)); g.drawRect (0, 0, width, height);
   #endif
    tooltipLayout (text, findColour (juce::TooltipWindow::textColourId), getDefaultMetricsKind()).draw (g, { 0, 0, static_cast<float> (width), static_cast<float> (height) });
}

DCCILookAndFeel::DCCILookAndFeel()
{ refreshColours(); }
void DCCILookAndFeel::refreshColours()
{
    setColourScheme (ConsoleTheme::isLight() ? getLightColourScheme() : getDarkColourScheme());
    setColour (juce::ResizableWindow::backgroundColourId, ConsoleTheme::background());
    setColour (juce::Label::textColourId, ConsoleTheme::text());
    setColour (juce::TextEditor::backgroundColourId, ConsoleTheme::surface());
    setColour (juce::TextEditor::textColourId, ConsoleTheme::text());
    setColour (juce::TextEditor::highlightColourId, ConsoleTheme::selection());
    setColour (juce::TextEditor::highlightedTextColourId, ConsoleTheme::text());
    setColour (juce::TextEditor::outlineColourId, ConsoleTheme::border());
    setColour (juce::TextEditor::focusedOutlineColourId, ConsoleTheme::accent());
    setColour (juce::ListBox::backgroundColourId, ConsoleTheme::panel());
    setColour (juce::ComboBox::backgroundColourId, ConsoleTheme::surface());
    setColour (juce::ComboBox::textColourId, ConsoleTheme::text());
    setColour (juce::ComboBox::arrowColourId, ConsoleTheme::text());
    setColour (juce::ComboBox::outlineColourId, ConsoleTheme::border());
    setColour (juce::PopupMenu::backgroundColourId, ConsoleTheme::panel());
    setColour (juce::PopupMenu::textColourId, ConsoleTheme::text());
    setColour (juce::PopupMenu::highlightedBackgroundColourId, ConsoleTheme::selection());
    setColour (juce::PopupMenu::highlightedTextColourId, ConsoleTheme::text());
    setColour (juce::ScrollBar::thumbColourId, ConsoleTheme::scrollThumb());
    setColour (juce::TextButton::textColourOffId, ConsoleTheme::text());
    setColour (juce::TextButton::textColourOnId, ConsoleTheme::accentText());
    setColour (juce::TextButton::buttonOnColourId, ConsoleTheme::activeSurface());
    setColour (juce::Slider::textBoxTextColourId, ConsoleTheme::text());
    setColour (juce::Slider::textBoxBackgroundColourId, ConsoleTheme::surface());
    setColour (juce::Slider::textBoxOutlineColourId, ConsoleTheme::border());
    setColour (juce::Slider::thumbColourId, ConsoleTheme::accent());
    setColour (juce::Slider::trackColourId, ConsoleTheme::accent());
    setColour (juce::Slider::backgroundColourId, ConsoleTheme::track());
    setColour (juce::TooltipWindow::backgroundColourId, ConsoleTheme::surface());
    setColour (juce::TooltipWindow::textColourId, ConsoleTheme::text());
    setColour (juce::TooltipWindow::outlineColourId, ConsoleTheme::border());
    setColour (juce::ProgressBar::backgroundColourId, ConsoleTheme::track());
    setColour (juce::ProgressBar::foregroundColourId, ConsoleTheme::accent());
    setColour (juce::CaretComponent::caretColourId, ConsoleTheme::accentText());
    setColour (juce::ToggleButton::textColourId, ConsoleTheme::text());
    setColour (juce::ToggleButton::tickColourId, ConsoleTheme::accent());
    setColour (juce::AlertWindow::backgroundColourId, ConsoleTheme::panel());
    setColour (juce::AlertWindow::textColourId, ConsoleTheme::text());
    setColour (juce::AlertWindow::outlineColourId, ConsoleTheme::border());
}

void DCCILookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool over, bool down)
{
    auto r = button.getLocalBounds().toFloat().reduced (.5f);
    const auto id = button.getComponentID();
    if (id == "consoleTab" || id == "settingsTab" || id == "undo" || id == "redo" || (id == "power" || id == "masterBypass") || id == "search" || id == "browserToggle") return;
    auto colour = button.getToggleState() ? button.findColour (juce::TextButton::buttonOnColourId) : ConsoleTheme::surface();
    auto edge = button.getToggleState() ? ConsoleTheme::accent() : ConsoleTheme::border();
    if (button.getToggleState() && id == "loudnessPower") colour = ConsoleTheme::accent();
    if (button.getToggleState() && (id == "solo" || id == "groupLinkBypass")) { colour = ConsoleTheme::yellow().withAlpha (.16f); edge = ConsoleTheme::yellow(); }
    if (button.getToggleState() && id == "mute") { colour = ConsoleTheme::red().withAlpha (.16f); edge = ConsoleTheme::red(); }
    if (over) colour = ConsoleTheme::isLight() ? colour.darker (.03f) : colour.brighter (.12f);
    if (down) colour = colour.darker (.15f);
    g.setColour (colour); g.fillRoundedRectangle (r, 4);
    g.setColour (edge.withMultipliedAlpha (button.isEnabled() ? 1.0f : .35f)); g.drawRoundedRectangle (r, 4, 1);
}

void DCCILookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    const auto id = button.getComponentID(); auto r = button.getLocalBounds().toFloat();
    auto colour = button.getToggleState() ? ConsoleTheme::accentText() : ConsoleTheme::text();
    if (button.getToggleState() && id == "loudnessPower") colour = juce::Colour (0xff11171c);
    if (button.getToggleState() && id == "solo") colour = ConsoleTheme::warningText();
    if (button.getToggleState() && id == "mute") colour = ConsoleTheme::isLight() ? ConsoleTheme::text() : ConsoleTheme::red();
    g.setColour (colour.withMultipliedAlpha (button.isEnabled() ? 1.0f : .32f));
    const auto cx = r.getCentreX(), cy = r.getCentreY();
    if (id == "languageSection")
    {
        juce::Path arrow;
        const auto x = r.getRight() - 20.0f;
        if (button.getToggleState()) arrow.addTriangle (x - 5, cy - 3, x + 5, cy - 3, x, cy + 4);
        else arrow.addTriangle (x - 3, cy - 5, x - 3, cy + 5, x + 4, cy);
        g.fillPath (arrow);
    }
    if (id == "effectUp" || id == "effectDown" || id == "effectLeft" || id == "effectRight")
    {
        juce::Path arrow;
        if (id == "effectUp") arrow.addTriangle (cx, cy - 5, cx - 6, cy + 4, cx + 6, cy + 4);
        else if (id == "effectDown") arrow.addTriangle (cx, cy + 5, cx - 6, cy - 4, cx + 6, cy - 4);
        else if (id == "effectLeft") arrow.addTriangle (cx - 5, cy, cx + 4, cy - 6, cx + 4, cy + 6);
        else arrow.addTriangle (cx + 5, cy, cx - 4, cy - 6, cx - 4, cy + 6);
        g.fillPath (arrow); return;
    }
    if (id.endsWith ("SlopePrevious") || id.endsWith ("SlopeNext"))
    {
        // Vector triangles retain their shape at Windows fractional scaling;
        // no font glyph or native child window is needed for these controls.
        juce::Path arrow;
        if (id.endsWith ("SlopePrevious")) arrow.addTriangle (cx - 4, cy, cx + 3, cy - 5, cx + 3, cy + 5);
        else arrow.addTriangle (cx + 4, cy, cx - 3, cy - 5, cx - 3, cy + 5);
        g.fillPath (arrow); return;
    }
    if (id.startsWith ("effectSettings-"))
    {
        juce::Path gear;
        for (int i = 0; i < 32; ++i)
        {
            const float angle = static_cast<float> (i) * juce::MathConstants<float>::twoPi / 32.0f;
            const float radius = i % 4 == 1 || i % 4 == 2 ? 10.0f : 7.5f;
            const auto x = cx + std::sin (angle) * radius, y = cy + std::cos (angle) * radius;
            if (i == 0) gear.startNewSubPath (x, y); else gear.lineTo (x, y);
        }
        gear.closeSubPath(); gear.addEllipse (cx - 3.5f, cy - 3.5f, 7, 7); gear.setUsingNonZeroWinding (false);
        g.fillPath (gear); return;
    }
    if (id == "groupLinkBypass")
    {
        // Inset the complete symbol and preserve clear space around both parts.
        if (button.getToggleState()) g.setColour (ConsoleTheme::yellow().withMultipliedAlpha (button.isEnabled() ? 1.0f : .32f));
        juce::Path links;
        links.startNewSubPath (-2, -5); links.lineTo (-6, -5);
        links.cubicTo (-13, -5, -13, 5, -6, 5); links.lineTo (-2, 5);
        links.startNewSubPath (2, -5); links.lineTo (6, -5);
        links.cubicTo (13, -5, 13, 5, 6, 5); links.lineTo (2, 5);
        links.startNewSubPath (-5, 0); links.lineTo (5, 0);
        links.applyTransform (juce::AffineTransform::scale (.44f).translated (cx - 2.8f, cy + .8f));
        g.strokePath (links, juce::PathStrokeType (1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        constexpr float pauseX = 4.7f, pauseY = -3.4f, pauseSize = 4.4f;
        g.drawEllipse (cx + pauseX - pauseSize * .5f, cy + pauseY - pauseSize * .5f, pauseSize, pauseSize, .95f);
        g.drawLine (cx + pauseX - .8f, cy + pauseY - 1.0f, cx + pauseX - .8f, cy + pauseY + 1.0f, .85f);
        g.drawLine (cx + pauseX + .8f, cy + pauseY - 1.0f, cx + pauseX + .8f, cy + pauseY + 1.0f, .85f);
        return;
    }
    if (id == "chainLink")
    {
        juce::Path links;
        links.startNewSubPath (cx - 2, cy - 5); links.lineTo (cx - 6, cy - 5);
        links.cubicTo (cx - 13, cy - 5, cx - 13, cy + 5, cx - 6, cy + 5); links.lineTo (cx - 2, cy + 5);
        links.startNewSubPath (cx + 2, cy - 5); links.lineTo (cx + 6, cy - 5);
        links.cubicTo (cx + 13, cy - 5, cx + 13, cy + 5, cx + 6, cy + 5); links.lineTo (cx + 2, cy + 5);
        links.startNewSubPath (cx - 5, cy); links.lineTo (cx + 5, cy);
        g.strokePath (links, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); return;
    }
    if ((id == "power" || id == "masterBypass"))
    {
        // This symbol represents processing power: bypass dims the icon in
        // both themes, but the button remains enabled so it can restore DSP.
        g.setColour (ConsoleTheme::text().withMultipliedAlpha (button.getToggleState() || ! button.isEnabled() ? .32f : 1.0f));
        juce::Path ring; ring.addCentredArc (cx, cy, 10, 10, 0, .45f, juce::MathConstants<float>::twoPi - .45f, true);
        g.strokePath (ring, juce::PathStrokeType (1.6f)); g.drawLine (cx, cy - 13, cx, cy - 2, 1.6f); return;
    }
    if (id == "undo" || id == "redo")
    {
        const float direction = id == "undo" ? 1.0f : -1.0f;
        // The shaft starts at the arrowhead tip; mirror the complete icon for Redo.
        const auto tipX = cx - direction * 9, tipY = cy - 5;
        juce::Path p; p.startNewSubPath (tipX, tipY); p.lineTo (cx + direction * 2, tipY);
        p.cubicTo (cx + direction * 6.5f, tipY, cx + direction * 10, cy - 1.5f, cx + direction * 10, cy + 3);
        p.cubicTo (cx + direction * 10, cy + 7.5f, cx + direction * 6.5f, cy + 11, cx + direction * 2, cy + 11);
        p.lineTo (cx - direction * 3, cy + 11);
        p.startNewSubPath (cx - direction * 3, cy - 11); p.lineTo (tipX, tipY); p.lineTo (cx - direction * 3, cy + 1);
        g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); return;
    }
    if (id == "search") { g.drawEllipse (cx - 7, cy - 7, 10, 10, 1.2f); g.drawLine (cx + 1, cy + 1, cx + 6, cy + 6, 1.2f); return; }
    if (id == "browserToggle")
    {
        juce::Path p;
        if (button.getToggleState()) p.addTriangle (cx - 4, cy - 2, cx + 4, cy - 2, cx, cy + 4);
        else p.addTriangle (cx - 2, cy - 4, cx - 2, cy + 4, cx + 4, cy);
        g.fillPath (p); return;
    }
    if (id == "dawOrder")
    {
        const auto opacity = button.isEnabled() ? 1.0f : .32f;
        const auto label = DCCILocalisation::text ("DAW ORDER");
        g.setFont (DCCILocalisation::readableFont (ConsoleTheme::font (9.5f), label));
        g.drawFittedText (label, juce::Rectangle<int> (6, 0, button.getWidth() - 38, button.getHeight()), juce::Justification::centred, 1);
        const juce::Rectangle<float> track (r.getRight() - 30, cy - 7, 24, 14);
        g.setColour ((button.getToggleState() ? ConsoleTheme::accent().withAlpha (.45f) : ConsoleTheme::border()).withMultipliedAlpha (opacity));
        g.fillRoundedRectangle (track, 7);
        g.setColour (ConsoleTheme::text().withMultipliedAlpha (opacity));
        g.fillEllipse (button.getToggleState() ? track.getRight() - 12 : track.getX() + 2, track.getY() + 2, 10, 10); return;
    }
    juce::Font font (ConsoleTheme::font (id == "consoleTab" || id == "settingsTab" ? 10.0f : id == "solo" || id == "mute" ? 14.0f : 11.0f));
    if (! nativeText (button)) font = DCCILocalisation::readableFont (font, button.getButtonText());
    g.setFont (font);
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (5, 2), juce::Justification::centred, 1);
    if ((id == "consoleTab" || id == "settingsTab") && button.getToggleState())
    { g.setColour (ConsoleTheme::accent()); g.fillRect (12, button.getHeight() - 4, button.getWidth() - 24, 2); }
}

juce::Slider::SliderLayout DCCILookAndFeel::getSliderLayout (juce::Slider& slider)
{
    if (slider.getComponentID() == "outputFader")
    {
        juce::Slider::SliderLayout l;
        // Reserve the full half-cap plus clearance at each end of its travel.
        l.sliderBounds = slider.getLocalBounds().reduced (0, ConsoleTheme::faderEndPadding);
        return l;
    }
    if (static_cast<bool> (slider.getProperties()["DCCIControlSlider"]))
    {
        juce::Slider::SliderLayout layout;
        auto area = slider.getLocalBounds();
        layout.textBoxBounds = area.removeFromRight (slider.getTextBoxWidth()).reduced (0, 4);
        area.removeFromRight (12); layout.sliderBounds = area.reduced (5, 4);
        return layout;
    }
    return LookAndFeel_V4::getSliderLayout (slider);
}
void DCCILookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float minimum, float maximum, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (static_cast<bool> (slider.getProperties()["DCCIControlSlider"]) && style == juce::Slider::LinearHorizontal)
    {
        const auto cy = static_cast<float> (y) + static_cast<float> (height) * .5f;
        const auto start = static_cast<float> (x), end = static_cast<float> (x + width);
        g.setColour (ConsoleTheme::track()); g.fillRoundedRectangle (start, cy - 2, end - start, 4, 2);
        g.setColour (ConsoleTheme::accent()); g.fillRoundedRectangle (start, cy - 2, juce::jmax (0.0f, position - start), 4, 2);
        const juce::Rectangle<float> cap (position - 5, cy - 10, 10, 20);
        g.setColour (ConsoleTheme::text().withAlpha (.10f)); g.fillRoundedRectangle (cap.translated (1, 2), 2);
        g.setGradientFill (juce::ColourGradient (ConsoleTheme::choose (0xffd0d6dc, 0xffffffff), cap.getX(), cap.getY(),
            ConsoleTheme::choose (0xff838f9c, 0xffd4e1ea), cap.getRight(), cap.getBottom(), false));
        g.fillRoundedRectangle (cap, 2);
        g.setColour (ConsoleTheme::choose (0xffd5dce4, 0xff97afc1)); g.drawRoundedRectangle (cap, 2, 1);
        g.setColour (ConsoleTheme::choose (0xff3b4653, 0xff657e91)); g.drawVerticalLine (juce::roundToInt (position), cy - 6, cy + 6);
        g.setColour (ConsoleTheme::choose (0xfff4f5f6, 0xffffffff)); g.drawVerticalLine (juce::roundToInt (position) + 1, cy - 6, cy + 6);
        return;
    }
    if (slider.getComponentID() != "outputFader")
    { LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, position, minimum, maximum, style, slider); return; }
    const float centre = static_cast<float> (x) + static_cast<float> (width) * .5f;
    g.setColour (ConsoleTheme::track()); g.fillRoundedRectangle (centre - 2, static_cast<float> (y), 4, static_cast<float> (height), 2);
    const float capHeight = static_cast<float> (ConsoleTheme::faderCapHeight);
    const juce::Rectangle<float> cap (centre - 13, position - capHeight * .5f, 26, capHeight);
    // Keep the gold silhouette, with the darker frame and light contact shadow
    // of the smaller console sliders. The face stays gently shaded, not faceted.
    const auto shape = [] (juce::Rectangle<float> r, float bevel)
    {
        juce::Path path;
        path.startNewSubPath (r.getX() + bevel, r.getY()); path.lineTo (r.getRight() - bevel, r.getY());
        path.lineTo (r.getRight(), r.getY() + bevel); path.lineTo (r.getRight(), r.getBottom() - bevel);
        path.lineTo (r.getRight() - bevel, r.getBottom()); path.lineTo (r.getX() + bevel, r.getBottom());
        path.lineTo (r.getX(), r.getBottom() - bevel); path.lineTo (r.getX(), r.getY() + bevel); path.closeSubPath();
        return path;
    };
    auto outer = shape (cap, 3.5f);
    g.setColour (juce::Colour (0x10000000)); g.fillPath (shape (cap.expanded (.4f).translated (1, 2), 3.9f));
    g.setColour (juce::Colour (0x24000000)); g.fillPath (shape (cap.translated (.5f, 1), 3.5f));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffb89552), cap.getX(), cap.getY(),
        juce::Colour (0xffa88548), cap.getRight(), cap.getBottom(), false));
    g.fillPath (outer);
    g.setColour (juce::Colour (0xff6f5834)); g.strokePath (outer, juce::PathStrokeType (1.0f));
    g.setColour (juce::Colour (0x55dfc18b));
    g.strokePath (shape (cap.reduced (.9f), 3.1f), juce::PathStrokeType (.6f));
    const auto marker = juce::Rectangle<float> (centre - 10, position - 1.15f, 20, 2.3f);
    g.setColour (juce::Colour (0xff6e5732)); g.fillRoundedRectangle (marker.expanded (.4f), .8f);
    const bool lit = static_cast<bool> (slider.getProperties()["trimIlluminated"]);
    g.setColour (juce::Colour (lit ? 0xfffbf4e8 : 0xffaa9672)); g.fillRoundedRectangle (marker, .7f);

}
void DCCILookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float start, float end, juce::Slider& slider)
{
    auto r = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y), static_cast<float> (width), static_cast<float> (height)).reduced (8);
    const float radius = juce::jmin (r.getWidth(), r.getHeight()) * .5f;
    const auto centre = r.getCentre();
    g.setColour (ConsoleTheme::border()); g.drawEllipse (r, 3);
    if (slider.getComponentID() == "pan")
    {
        const auto arc = [&] (float from, float to)
        {
            juce::Path path;
            path.addCentredArc (centre.getX(), centre.getY(), r.getWidth() * .5f, r.getHeight() * .5f,
                                0, from, to, true);
            g.strokePath (path, juce::PathStrokeType (3, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        g.setColour (ConsoleTheme::accent().withAlpha (.24f)); arc (start, end);
        const auto middle = (start + end) * .5f, angle = start + position * (end - start);
        g.setColour (ConsoleTheme::accent());
        arc (juce::jmin (middle, angle) - .025f, juce::jmax (middle, angle) + .025f);
    }
    auto inner = r.reduced (5); g.setColour (ConsoleTheme::rotaryFace()); g.fillEllipse (inner); g.setColour (ConsoleTheme::secondary()); g.drawEllipse (inner, 1);
    const float angle = start + position * (end - start);
    g.setColour (ConsoleTheme::text()); g.drawLine (centre.getX() + std::sin (angle) * (radius - 13), centre.getY() - std::cos (angle) * (radius - 13),
        centre.getX() + std::sin (angle) * (radius - 4), centre.getY() - std::cos (angle) * (radius - 4), 1.5f);
}
