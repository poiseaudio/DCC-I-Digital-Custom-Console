#pragma once
#include <JuceHeader.h>
#include <atomic>

// The shared preference changes DCC-I chrome only. Hosted native interfaces
// keep their own appearance. Palette reads are safe during editor creation.
namespace ConsoleTheme
{
enum class Mode { dark = 0, bright = 1, gold = 2 };
inline std::atomic<Mode> currentMode { Mode::bright };
inline Mode mode() noexcept { return currentMode.load (std::memory_order_relaxed); }
inline bool isLight() noexcept { return mode() == Mode::bright; }
inline bool isGold() noexcept { return mode() == Mode::gold; }
inline void setMode (Mode value) noexcept { currentMode.store (value, std::memory_order_relaxed); }
// Preserve the old two-theme API and saved light/dark preferences.
inline void setLight (bool value) noexcept { setMode (value ? Mode::bright : Mode::dark); }
inline juce::Colour choose (juce::uint32 dark, juce::uint32 light, juce::uint32 gold = 0)
{
    const auto selected = mode();
    return juce::Colour (selected == Mode::bright ? light : selected == Mode::gold && gold != 0 ? gold : dark);
}
inline juce::Colour background() { return choose (0xff10151a, 0xffffffff, 0xff181612); }
inline juce::Colour panel() { return choose (0xff11171c, 0xffffffff, 0xff1c1914); }
inline juce::Colour surface() { return choose (0xff171e25, 0xfff5f9fc, 0xff252119); }
inline juce::Colour border() { return choose (0xff2b353e, 0xffc6d5e0, 0xff554a34); }
inline juce::Colour text() { return choose (0xffedf0f2, 0xff000000, 0xfff7f1e3); }
inline juce::Colour secondary() { return choose (0xff99a6b2, 0xff000000, 0xffc5b99f); }
inline juce::Colour accent() { return choose (0xff21b5ef, 0xff21b5ef, 0xffe1bf70); }
inline juce::Colour accentText() { return choose (0xff21b5ef, 0xff000000, 0xffefd18a); }
inline juce::Colour selection() { return choose (0xff203140, 0xffe2f4fc, 0xff3b311e); }
inline juce::Colour activeSurface() { return choose (0xff173342, 0xffe2f4fc, 0xff3b311e); }
inline juce::Colour scrollThumb() { return choose (0xff485562, 0xff93aabb, 0xff8e7b50); }
inline juce::Colour meterWell() { return choose (0xff262d32, 0xffdce5eb, 0xff353025); }
inline juce::Colour track() { return choose (0xff26313b, 0xffd0dee7, 0xff463d2c); }
inline juce::Colour rotaryFace() { return choose (0xff1e2730, 0xfff5f9fc, 0xff2b251b); }
inline juce::Colour green() { return juce::Colour (0xff12efa0); }
inline juce::Colour yellow() { return juce::Colour (0xffffdb35); }
inline juce::Colour red() { return juce::Colour (0xffff454f); }
inline juce::Colour warningText() { return choose (0xffffdb35, 0xff000000, 0xffffdb35); }
inline const char* fontFamily() noexcept
{
   #if JUCE_MAC
    return "Helvetica Neue";
   #elif JUCE_WINDOWS
    return "Segoe UI";
   #else
    return "DejaVu Sans";
   #endif
}
inline juce::FontOptions font (float height, int style = juce::Font::plain)
{ return juce::FontOptions (height, style).withName (fontFamily()); }
inline void labelStyle (juce::Label& label, bool subdued = false)
{
    label.getProperties().set ("DCCITextRole", subdued ? 1 : 0);
    label.setColour (juce::Label::textColourId, subdued ? secondary() : text());
}
inline void refreshStyle (juce::Component& component)
{
    if (auto* label = dynamic_cast<juce::Label*> (&component))
        if (label->getProperties().contains ("DCCITextRole"))
            label->setColour (juce::Label::textColourId, static_cast<int> (label->getProperties()["DCCITextRole"]) == 1 ? secondary() : text());
}
}
