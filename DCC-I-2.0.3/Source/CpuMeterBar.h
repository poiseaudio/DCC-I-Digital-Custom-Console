#pragma once
#include "PluginCpuMeter.h"
#include "ConsoleTheme.h"
#include "Localisation.h"

class DCCICpuBar final : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setVertical (bool next)
    {
        if (vertical == next) return;
        vertical = next; getProperties().set ("DCCIVerticalMeter", next); repaint();
    }
    void update (DCCICpu::Snapshot next)
    {
        const bool changed = value.active != next.active || DCCICpu::band (value.average) != DCCICpu::band (next.average) || std::abs (value.average - next.average) >= .02;
        value = next; if (changed) repaint();
    }
    juce::String getTooltip() override
    {
        return value.active ? juce::String ("CPU: ") + juce::String (value.average, 2) + "% ("
            + DCCILocalisation::text (DCCICpu::label (value.average)) + ")\n"
            + "Current " + juce::String (value.current, 2) + "% / sampled peak " + juce::String (value.peak, 2)
            + "%\n" + juce::String (value.equivalents(), 2) + " x normal plugin (fixed 2% reference).\n"
            + "Processing-call time / audio-block time; one in eight blocks sampled.\n"
            + "Green <1%, green-yellow <3%, yellow <7%, orange <15%, red 15%+."
            : DCCILocalisation::text ("CPU inactive");
    }

    void paint (juce::Graphics& g) override
    {
        if (vertical)
        {
            auto track = getLocalBounds().toFloat().reduced (0, 3);
            track = track.withSizeKeepingCentre (4, track.getHeight());
            g.setColour (ConsoleTheme::track()); g.fillRoundedRectangle (track, 2);
            if (value.active)
            {
                constexpr juce::uint32 colours[] { 0xff52bd7a, 0xffa8c65c, 0xffdfbd48, 0xffdc8d42, 0xffd65c60 };
                const auto fraction = static_cast<float> (juce::jlimit (0.0, 1.0, value.average / DCCICpu::barMaximumPercent));
                g.setColour (juce::Colour (colours[DCCICpu::band (value.average)]));
                g.fillRoundedRectangle (track.withTrimmedTop (track.getHeight() * (1 - fraction)), 2);
            }
            g.setColour (ConsoleTheme::secondary().withAlpha (.65f));
            const auto reference = track.getBottom() - track.getHeight() * static_cast<float> (DCCICpu::normalReferencePercent / DCCICpu::barMaximumPercent);
            g.drawLine (track.getX() - 2, reference, track.getRight() + 2, reference, 1);
            return; // Full values remain available in the existing tooltip.
        }
        auto area = getLocalBounds().toFloat();
        auto caption = area.removeFromRight (140); area.removeFromRight (10);
        auto track = area.withSizeKeepingCentre (area.getWidth(), 4);
        g.setColour (ConsoleTheme::track()); g.fillRoundedRectangle (track, 2);
        if (value.active)
        {
            constexpr juce::uint32 colours[] { 0xff52bd7a, 0xffa8c65c, 0xffdfbd48, 0xffdc8d42, 0xffd65c60 };
            g.setColour (juce::Colour (colours[DCCICpu::band (value.average)]));
            g.fillRoundedRectangle (track.withWidth (track.getWidth() * static_cast<float> (juce::jlimit (0.0, 1.0, value.average / DCCICpu::barMaximumPercent))), 2);
        }
        g.setColour (ConsoleTheme::secondary().withAlpha (.65f));
        const auto reference = track.getX() + track.getWidth() * static_cast<float> (DCCICpu::normalReferencePercent / DCCICpu::barMaximumPercent);
        g.drawLine (reference, track.getY() - 2, reference, track.getBottom() + 2, 1);
        g.setColour (ConsoleTheme::secondary()); g.setFont (ConsoleTheme::font (10.5f));
        g.drawText (value.active ? "CPU " + juce::String (value.average, 1) + "%  /  " + juce::String (value.equivalents(), 1) + "x"
                                : "CPU --", caption, juce::Justification::centredRight);
    }
private:
    DCCICpu::Snapshot value;
    bool vertical = false;
};
