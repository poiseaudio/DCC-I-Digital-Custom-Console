#pragma once
#include <JuceHeader.h>

// An embedded AU/VST3 view can draw above JUCE child components. A temporary
// desktop tooltip has its own native surface and stays above that view. Scope
// lookup to this console so other DAW/plugin windows keep their own tooltips.
class ConsoleTooltipWindow final : public juce::TooltipWindow
{
public:
    explicit ConsoleTooltipWindow (juce::Component& owner, int delay = 600)
        : juce::TooltipWindow (nullptr, delay), scope (&owner) {}
    ~ConsoleTooltipWindow() override { detachOwner(); }
    juce::String getTipFor (juce::Component& component) override
    {
        if (scope == nullptr || (&component != scope.getComponent() && ! scope->isParentOf (&component))) return {};
        for (auto* item = &component; item != nullptr; item = item->getParentComponent())
        {
            if (static_cast<bool> (item->getProperties()["DCCINativeText"])) return {};
            if (item == scope.getComponent()) break;
        }
        return juce::TooltipWindow::getTipFor (component);
    }
    void detachOwner()
    {
        scope = nullptr; hideTip(); setLookAndFeel (nullptr);
    }
private:
    juce::Component::SafePointer<juce::Component> scope;
};
