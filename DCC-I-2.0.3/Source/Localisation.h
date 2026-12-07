#pragma once
#include <JuceHeader.h>
#include <atomic>

// Only DCC-I-owned UI text is translated. Effect names, user track names,
// parameter IDs, saved state and native third-party interfaces stay intact.
namespace DCCILocalisation
{
inline constexpr int languageCount = 7;
inline constexpr const char* codes[] { "en", "fr", "es", "de", "ja", "zh-Hans", "zh-Hant" };
inline constexpr const char* nativeNames[] { "English", "Français", "Español", "Deutsch", "日本語", "简体中文", "繁體中文" };
inline std::atomic<int> currentLanguage { 0 };
juce::String text (const juce::String& english);
juce::String format (const juce::String& english, const juce::String& first, const juce::String& second = {});
void setLanguage (int);
bool hasAsianCharacters (const juce::String&) noexcept;
juce::Font readableFont (juce::Font, const juce::String&);
template <typename Channel> juce::String channelName (const Channel& channel)
{
    if (channel.manualName.isEmpty() && channel.hostName.isEmpty() && channel.name.startsWith ("Channel "))
        return format ("Channel {0}", channel.name.substring (8));
    return channel.name;
}
// Binds the original text once, and refreshes it on a language change.
// Explicitly skip dynamic labels and native plugin subtrees.
void bindStaticText (juce::Component&);
}

