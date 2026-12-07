#include "Localisation.h"
#include "Translations.h"
#include "ConsoleTheme.h"

namespace DCCILocalisation
{
bool hasAsianCharacters (const juce::String& value) noexcept
{
    for (auto characters = value.getCharPointer(); ! characters.isEmpty();)
    {
        const auto c = characters.getAndAdvance();
        if ((c >= 0x2e80 && c <= 0xa4cf) || (c >= 0xf900 && c <= 0xfaff)
            || (c >= 0x20000 && c <= 0x323af) || (c >= 0xff66 && c <= 0xff9f)
            || (c >= 0x1100 && c <= 0x11ff) || (c >= 0xac00 && c <= 0xd7af)) return true;
    }
    return false;
}
juce::Font readableFont (juce::Font font, const juce::String& value)
{
    if (! hasAsianCharacters (value)) return font;
    bool japanese = currentLanguage.load() == 4;
    for (auto characters = value.getCharPointer(); ! japanese && ! characters.isEmpty();)
    {
        const auto c = characters.getAndAdvance();
        japanese = (c >= 0x3040 && c <= 0x30ff) || (c >= 0x31f0 && c <= 0x31ff);
    }
   #if JUCE_MAC
    const auto* family = japanese ? "Hiragino Sans" : currentLanguage.load() == 6 ? "PingFang TC" : "PingFang SC";
   #elif JUCE_WINDOWS
    const auto* family = japanese ? "Yu Gothic UI" : currentLanguage.load() == 6 ? "Microsoft JhengHei UI" : "Microsoft YaHei UI";
   #else
    const auto* family = japanese ? "Noto Sans CJK JP" : currentLanguage.load() == 6 ? "Noto Sans CJK TC" : "Noto Sans CJK SC";
   #endif
    font.setTypefaceName (family);
    const bool bold = (font.getStyleFlags() & juce::Font::bold) != 0;
    if (japanese)
    {
       #if JUCE_MAC
        font.setTypefaceStyle (bold ? "W6" : "W4"); // One step above the regular W3.
       #elif JUCE_WINDOWS
        font.setTypefaceStyle (bold ? "Bold" : "Semibold");
       #else
        font.setTypefaceStyle (bold ? "Bold" : "Medium");
       #endif
    }
    else font.setHeight (font.getHeight() * 1.12f); // Match CJK visual size, not only nominal points.
    return font;
}
namespace
{
juce::String translated (const Entry& entry, int language) { return juce::String::fromUTF8 (entry.translations[language - 1]); }
juce::String lookup (const juce::String& source, int language, int depth)
{
    for (const auto& entry : catalogue)
        if (source == entry.english) return translated (entry, language);
    for (const auto& entry : catalogue)
    {
        const juce::String key (entry.english);
        const int first = key.indexOf ("{0}"); if (first < 0) continue;
        const auto prefix = key.substring (0, first);
        if (! source.startsWith (prefix)) continue;
        const int second = key.indexOf ("{1}");
        const auto suffix = key.substring ((second < 0 ? first : second) + 3);
        if (! source.endsWith (suffix) || source.length() < prefix.length() + suffix.length()) continue;
        const auto body = source.substring (prefix.length(), source.length() - suffix.length());
        auto result = translated (entry, language);
        if (second < 0)
        {
            if ((key == "{0} skipped" || key == "{0} format errors" || key == "{0} DAW channels connected")
                && body.containsAnyOf ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ -")) continue;
            const auto argument = key == "All channels processed: {0}" && depth < 3 ? lookup (body, language, depth + 1) : body;
            return result.replace ("{0}", argument);
        }
        const auto delimiter = key.substring (first + 3, second);
        const int split = body.indexOf (delimiter);
        if (delimiter.isEmpty() || split < 0) continue;
        return result.replace ("{0}", body.substring (0, split)).replace ("{1}", body.substring (split + delimiter.length()));
    }
    // Scanner summaries and adaptation warnings join independent UI phrases.
    // Translate their pieces while leaving plugin names and numeric data alone.
    if (depth < 3)
        for (const auto* separator : { ". ", " - ", "; ", ", ", "\n" })
        {
            const int split = source.indexOf (separator);
            if (split < 0) continue;
            const auto left = source.substring (0, split), right = source.substring (split + juce::String (separator).length());
            const auto a = lookup (left, language, depth + 1), b = lookup (right, language, depth + 1);
            if (a != left || b != right) return a + separator + b;
        }
    return source;
}
}
juce::String text (const juce::String& english)
{
    const int language = currentLanguage.load();
    if (language <= 0 || language >= languageCount || english.isEmpty()) return english;
    if (english == "DCC-I" || english == "Digital Custom Console") return english;
    return lookup (english, language, 0);
}
juce::String format (const juce::String& english, const juce::String& first, const juce::String& second)
{
    return text (english).replace ("{0}", first).replace ("{1}", second);
}
void bindStaticText (juce::Component& component)
{
    auto& properties = component.getProperties();
    if (static_cast<bool> (properties["DCCINativeText"])) return;
    ConsoleTheme::refreshStyle (component);
    const auto bind = [&properties] (const char* key, const juce::String& initial)
    {
        if (! properties.contains (key)) properties.set (key, initial);
        return text (properties[key].toString());
    };
    if (! static_cast<bool> (properties["DCCIKeepText"]))
    {
        if (auto* button = dynamic_cast<juce::TextButton*> (&component)) button->setButtonText (bind ("DCCIEnglishText", button->getButtonText()));
        if (auto* label = dynamic_cast<juce::Label*> (&component)) label->setText (bind ("DCCIEnglishText", label->getText()), juce::dontSendNotification);
    }
    if (! static_cast<bool> (properties["DCCIKeepTooltip"]))
        if (auto* tooltip = dynamic_cast<juce::SettableTooltipClient*> (&component)) tooltip->setTooltip (bind ("DCCIEnglishTooltip", tooltip->getTooltip()));
    if (auto* editor = dynamic_cast<juce::TextEditor*> (&component))
    {
        editor->setTextToShowWhenEmpty (bind ("DCCIEnglishPlaceholder", editor->getTextToShowWhenEmpty()), editor->findColour (juce::TextEditor::textColourId).withAlpha (ConsoleTheme::isLight() ? 1.0f : .5f));
        if (! properties.contains ("DCCIEditorFontHeight")) properties.set ("DCCIEditorFontHeight", editor->getFont().getHeight());
        const auto base = editor->getFont().withHeight (static_cast<float> (properties["DCCIEditorFontHeight"]));
        auto font = base; font.setTypefaceName (ConsoleTheme::fontFamily());
        editor->setFont (readableFont (font, editor->getTextToShowWhenEmpty()));
    }
    // Sliders and ComboBoxes own dynamic value Labels. Binding their current
    // text as a static translation resets values on every appearance refresh.
    // Their tooltips are translated above; their internal text stays owned by
    // the control, including editing and immediately selected menu items.
    if (dynamic_cast<juce::Slider*> (&component) || dynamic_cast<juce::ComboBox*> (&component)) return;
    for (auto* child : component.getChildren()) bindStaticText (*child);
}
void setLanguage (int value)
{
    currentLanguage.store (juce::jlimit (0, languageCount - 1, value));
    // JUCE's standalone audio-device and file dialogs use TRANS internally.
    juce::String mappings;
    if (value > 0 && value < languageCount)
    {
        const auto quote = [] (juce::String value) { return "\"" + value.replace ("\\", "\\\\").replace ("\"", "\\\"") + "\""; };
        for (const auto& entry : catalogue) mappings += quote (entry.english) + " = " + quote (translated (entry, value)) + "\n";
    }
    juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings (mappings, false));
}
}
