#pragma once
#include <JuceHeader.h>
#include "ConsoleState.h"
#include "Localisation.h"
#include "ConsoleTheme.h"
#include <limits>

class PluginHost;

namespace ConsoleTheme
{
inline constexpr int faderCapHeight = 38;
inline constexpr int faderEndPadding = faderCapHeight / 2 + 4;
inline juce::Colour meterColour (float db)
{
    if (db > 0.0f) return red();
    if (db >= -6.0f) return yellow();
    return green().interpolatedWith (yellow(), juce::jlimit (0.0f, 1.0f, (db + 12.0f) / 6.0f));
}
inline void meterBar (juce::Graphics& g, juce::Rectangle<float> bounds, float amplitude, bool vertical, float maxDb)
{
    g.setColour (meterWell()); g.fillRect (bounds);
    const float db = ConsoleMath::decibels (amplitude);
    if (amplitude <= 0.0f || db <= ConsoleMath::floorDb) return;
    const float length = vertical ? bounds.getHeight() : bounds.getWidth();
    const float filled = ConsoleMath::position (db, maxDb) * length;
    // One solid bar: no segmented LED gaps. Colour is determined by its dB
    // position, never by a percentage of the current signal's peak.
    for (int pixel = 0; pixel < static_cast<int> (std::ceil (filled)); ++pixel)
    {
        const float fraction = static_cast<float> (pixel) / juce::jmax (1.0f, length);
        g.setColour (meterColour (ConsoleMath::dbAtPosition (fraction, maxDb)));
        if (vertical) g.fillRect (bounds.getX(), bounds.getBottom() - static_cast<float> (pixel) - 1.0f, bounds.getWidth(), 1.0f);
        else g.fillRect (bounds.getX() + static_cast<float> (pixel), bounds.getY(), 1.0f, bounds.getHeight());
    }
}
inline void tinyMeter (juce::Graphics& g, juce::Rectangle<float> bounds, const ConsoleState& state)
{
    const int lanes = juce::jmin (2, state.numChannels());
    const float lane = (bounds.getHeight() - static_cast<float> (lanes - 1)) / static_cast<float> (lanes);
    for (int i = 0; i < lanes; ++i)
    {
        float peak = state.outputLevel[static_cast<std::size_t> (i)].load();
        // Surround thumbnails show the maximum across every speaker. The full
        // input/output meters retain separate lanes for each channel.
        if (state.numChannels() > 2)
            for (int channel = i; channel < state.numChannels(); channel += lanes)
                peak = juce::jmax (peak, state.outputLevel[static_cast<std::size_t> (channel)].load());
        meterBar (g, { bounds.getX(), bounds.getY() + static_cast<float> (i) * (lane + 1.0f), bounds.getWidth(), lane }, peak, false, 12);
    }
    if (state.isClipping (true))
    { g.setColour (red()); g.fillRect (bounds.getRight() + 3.0f, bounds.getY(), 3.0f, bounds.getHeight()); }
}
}

class ChannelMeter final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    ChannelMeter (bool isVertical = false, bool isOutput = false) : vertical (isVertical), output (isOutput) { startTimerHz (30); }
    void setState (std::shared_ptr<ConsoleState> s) { state = std::move (s); repaint(); }
    std::function<void()> onClearClips;
    void mouseDown (const juce::MouseEvent&) override
    { if (state) state->clearClips(); if (onClearClips) onClearClips(); repaint(); }
    void paint (juce::Graphics& g) override
    {
        if (! state) return;
        const auto& peaks = output ? state->outputLevel : state->inputLevel;
        const auto& clips = output ? state->outputClip : state->inputClip;
        auto bounds = getLocalBounds().toFloat();
        const int count = state->numChannels();
        if (vertical || count > 2)
        {
            const bool numbered = count > 2;
            auto bars = bounds.reduced (2.0f, 0.0f);
            bars.removeFromTop (vertical && output ? static_cast<float> (ConsoleTheme::faderEndPadding) : 14.0f);
            if (numbered) bars.removeFromBottom (12.0f);
            const float gap = numbered ? 1.0f : 3.0f;
            const float width = (bars.getWidth() - gap * static_cast<float> (count - 1)) / static_cast<float> (count);
            for (int i = 0; i < count; ++i)
            {
                const auto lane = juce::Rectangle<float> (bars.getX() + static_cast<float> (i) * (width + gap), bars.getY(), width, bars.getHeight());
                ConsoleTheme::meterBar (g, lane, peaks[static_cast<std::size_t> (i)].load(), true, output ? 12.0f : 0.0f);
                if (numbered && clips[static_cast<std::size_t> (i)].load())
                { g.setColour (ConsoleTheme::red()); g.fillRect (lane.getX(), 2.0f, width, 6.0f); }
                if (numbered)
                {
                    g.setColour (ConsoleTheme::secondary()); g.setFont (ConsoleTheme::font (vertical ? 6.0f : 8.0f));
                    g.drawFittedText (juce::String (i + 1), juce::Rectangle<int> (static_cast<int> (lane.getX()), getHeight() - 12,
                        juce::jmax (1, static_cast<int> (width)), 12), juce::Justification::centred, 1, .6f);
                }
            }
            if (! numbered && state->isClipping (output))
            { g.setColour (ConsoleTheme::red()); g.fillRoundedRectangle (bars.getX(), 2.0f, bars.getWidth(), 6.0f, 2.0f); }
            if (! vertical)
            {
                g.setFont (ConsoleTheme::font (8.0f)); g.setColour (ConsoleTheme::secondary());
                g.drawText (DCCILocalisation::text ("INPUT") + " / " + DCCILocalisation::text (ChannelFormats::name (state->channelFormat.load())) + " / 0 dBFS", 2, 0, getWidth() - 4, 12, juce::Justification::centredLeft);
            }
        }
        else
        {
            auto bars = bounds; bars.removeFromRight (18); bars.removeFromBottom (18);
            const float height = (bars.getHeight() - 2.0f * static_cast<float> (count - 1)) / static_cast<float> (count);
            for (int i = 0; i < count; ++i)
                ConsoleTheme::meterBar (g, { bars.getX(), bars.getY() + static_cast<float> (i) * (height + 2), bars.getWidth(), height }, peaks[static_cast<std::size_t> (i)].load(), false, 0);
            g.setFont (ConsoleTheme::font (9.0f));
            for (const float db : { -60.0f, -36.0f, -24.0f, -12.0f, -6.0f, 0.0f })
            {
                g.setColour (ConsoleTheme::secondary());
                const auto x = bars.getX() + ConsoleMath::position (db, 0) * bars.getWidth();
                g.drawText (juce::String (static_cast<int> (db)), juce::jlimit (0, static_cast<int> (bars.getWidth()) - 22, static_cast<int> (x) - 11), getHeight() - 16, 22, 16, juce::Justification::centred);
            }
            const bool clipping = state->isClipping (output);
            g.setColour (clipping ? ConsoleTheme::red().withAlpha (.18f) : ConsoleTheme::track());
            g.fillEllipse (static_cast<float> (getWidth() - 13), 0, 12, 12);
            g.setColour (clipping ? ConsoleTheme::red() : ConsoleTheme::secondary());
            g.fillEllipse (static_cast<float> (getWidth() - 11), 2, 8, 8);
        }
    }
private:
    void timerCallback() override
    {
        if (state && (lastFormat != state->channelFormat.load() || lastLanguage != DCCILocalisation::currentLanguage.load()))
        {
            lastFormat = state->channelFormat.load(); lastLanguage = DCCILocalisation::currentLanguage.load();
            getProperties().set ("DCCIKeepTooltip", true);
            setTooltip (DCCILocalisation::format ("{0} sample peaks. Yellow at -6 dBFS; red clip latch at 0 dBFS. Click to clear clips. Speaker order: {1}",
                DCCILocalisation::text (output ? "Post-fader output" : "Input"), ChannelFormats::channelOrder (lastFormat)));
        }
        if (isShowing()) repaint();
    }
    int lastFormat = -1, lastLanguage = -1;
    bool vertical, output;
    std::shared_ptr<ConsoleState> state;
};

class ConsoleFader final : public juce::Slider
{
public:
    ConsoleFader()
    {
        setSliderStyle (juce::Slider::LinearVertical); setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        setRange (-60, 12, .1); setDoubleClickReturnValue (true, 0); setMouseDragSensitivity (350);
    }
    void useNativeScale (bool native, float reset)
    {
        if (nativeScale == native && juce::exactlyEqual (resetValue, reset)) return;
        nativeScale = native; resetValue = reset;
        setRange (native ? 0.0 : -60.0, native ? 1.0 : 12.0, native ? .0001 : .1);
        setDoubleClickReturnValue (! native || reset >= 0, native ? juce::jmax (0.0f, reset) : 0.0);
    }
    double valueToProportionOfLength (double db) override { return nativeScale ? db : ConsoleMath::position (static_cast<float> (db)); }
    double proportionOfLengthToValue (double p) override { return nativeScale ? p : ConsoleMath::dbAtPosition (static_cast<float> (p)); }
private:
    bool nativeScale = false;
    float resetValue = -std::numeric_limits<float>::infinity();
};

class ConsoleOutputStrip final : public juce::Component, private juce::Timer
{
public:
    ConsoleOutputStrip();
    ~ConsoleOutputStrip() override;
    void setChannel (std::uint64_t);
    void paint (juce::Graphics&) override;
    void resized() override;
    std::function<void(std::uint64_t)> clearClips;
private:
    void timerCallback() override;
    void showGroupLinks();
    void beginOutputGesture();
    void finishOutputGesture();
    void changeOutput();
    void beginNativeGesture (unsigned, std::vector<std::weak_ptr<ConsoleState>>&);
    static void finishNativeGesture (unsigned, std::vector<std::weak_ptr<ConsoleState>>&);
    struct OutputEdit
    {
        std::uint64_t id;
        std::weak_ptr<ConsoleState> controls;
        float before, after;
    };
    std::weak_ptr<PluginHost> outputGestureHost;
    std::vector<OutputEdit> outputEdits;
    std::vector<std::weak_ptr<ConsoleState>> nativeOutputGestures, nativePanGestures;
    bool refreshing = false, paintedNativeScale = false;
    std::uint64_t channelId = 0;
    std::shared_ptr<ConsoleState> state;
    ConsoleFader fader;
    ChannelMeter meter { true, true };
    juce::Slider pan;
    juce::Label level, panLabel, trimLabel;
    juce::TextButton link { "" }, solo { "S" }, mute { "M" }, groupLink { "Link group" }, groupLinkBypass;
    juce::Rectangle<int> faderArea;
};
