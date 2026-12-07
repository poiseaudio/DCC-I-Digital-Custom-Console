#pragma once
#include <JuceHeader.h>
#include "PluginHost.h"

// Exactly one keyboard target per loaded DCC-I module. Mouse activation of
// other slots remains independent. Never intercept typing or DAW-wide keys.
namespace DCCIControlKeys
{
    struct Target { std::weak_ptr<PluginHost> host; std::uint64_t effect = 0; };
    inline Target& target() { static Target value; return value; }
    inline bool armed (PluginHost& host, std::uint64_t id)
    { return target().host.lock().get() == &host && target().effect == id; }
    inline void arm (PluginHost& host, std::uint64_t id)
    { auto previous = target().host.lock(); if (armed (host, id)) target() = {}; else target() = { host.weak_from_this(), id };
      host.sendChangeMessage(); if (previous && previous.get() != &host) previous->sendChangeMessage(); }
    bool keyPressed (const juce::KeyPress&);
    std::unique_ptr<juce::Component> createPanel (PluginHost&, std::uint64_t effect, int slot);
    void showEditor (PluginHost&, std::uint64_t effect, int slot);
}

class DCCIControlLinkButton final : public juce::TextButton, private juce::Timer
{
public:
    std::function<void()> activate, edit, clear;
    void clicked() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
private:
    void timerCallback() override { stopTimer(); if (activate) activate(); }
    double suppressClickUntil = 0;
};
