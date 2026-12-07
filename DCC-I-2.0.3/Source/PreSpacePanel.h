#pragma once
#include <JuceHeader.h>
#include "PluginHost.h"

class DCCIFineSlider final : public juce::Slider
{
public:
    DCCIFineSlider();
    void lookAndFeelChanged() override;
    void refreshValueColours();
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    bool fine = false;
    double startValue = 0;
};

class DCCIGainReductionMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    DCCIGainReductionMeter();
    void paint (juce::Graphics&) override;
    void setReduction (float);
    float getReduction() const noexcept { return reduction; }
private:
    float reduction = 0;
};

class PreSpacePanel final : public juce::Component
{
public:
    explicit PreSpacePanel (PluginHost&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
    void refreshMeter();
    int preferredHeight() const noexcept { return deesserFine.getToggleState() ? 464 : 344; }
    std::function<void()> sizeChanged;
private:
    void apply (bool record = true);
    void beginGesture();
    void endGesture();
    void configureFine (bool highpass, bool resetFrequency, bool resetSlope);
    void selectPreset (bool highpass, int);
    void stepSlope (bool highpass, int direction);
    void refreshSlopeButtons();
    void selectRatio (int);
    void refreshRatioButtons();
    PluginHost& host;
    PreSpaceFX::Settings gestureStart;
    bool dragging = false, updating = false;
    juce::TextButton deesserOn { "DeEsser" }, filtersOn { "Filters" }, hpFine { "Fine tune" }, lpFine { "Fine tune" }, deesserFine { "Fine tune" };
    juce::Label frequencyLabel, thresholdLabel, hpLabel, lpLabel, ratioLabel, ratioFineLabel, kneeLabel;
    DCCIFineSlider frequency, threshold, hpFrequency, lpFrequency, hpSlope, lpSlope, ratioFine, kneeFine;
    std::array<juce::TextButton, PreSpaceFX::ratios.size()> ratioButtons;
    DCCIGainReductionMeter gainReduction;
    std::array<juce::TextButton, PreSpaceFX::hpPresets.size()> hpButtons;
    std::array<juce::TextButton, PreSpaceFX::lpPresets.size()> lpButtons;
    int hpPreset = 0, lpPreset = 0;
    juce::ComboBox hpOrder, lpOrder;
    juce::TextButton hpSlopePrevious { "Lower slope" }, hpSlopeNext { "Higher slope" },
                     lpSlopePrevious { "Lower slope" }, lpSlopeNext { "Higher slope" };
};
