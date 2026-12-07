#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#include "../Source/PluginRegistry.h"
#include "../Source/Translations.h"
#include "ConsoleTestEffect.h"
#include <iostream>
#include <stdexcept>

namespace
{
void check (bool value, const char* message) { if (! value) throw std::runtime_error (message); }
void pump (int ms = 70) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
juce::Component* find (juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id) return &parent;
    for (auto* child : parent.getChildren()) if (auto* result = find (*child, id)) return result;
    return nullptr;
}
template <typename T> T& control (juce::Component& parent, const juce::String& id)
{
    auto* result = dynamic_cast<T*> (find (parent, id)); check (result != nullptr, "Requested interface control exists"); return *result;
}
HostedEditorContainer& container (juce::Component& parent)
{
    for (auto* child : parent.getChildren()) if (auto* value = dynamic_cast<HostedEditorContainer*> (child)) return *value;
    throw std::runtime_error ("Hosted container exists");
}
juce::Viewport& viewport (HostedEditorContainer& parent)
{
    for (auto* child : parent.getChildren()) if (auto* value = dynamic_cast<juce::Viewport*> (child)) return *value;
    throw std::runtime_error ("Chain viewport exists");
}
void load (PluginHost& host)
{
    ConsoleTestFixture::GainEffect temporary; juce::PluginDescription description; temporary.fillInPluginDescription (description);
    bool done = false, ok = false; host.addPluginAsync (description, [&] (bool success, const juce::String&) { ok = success; done = true; });
    for (int i = 0; i < 200 && ! done; ++i) pump (5);
    check (done && ok, "Interface effect fixture loaded");
}
void preview (juce::Component& view, const char* name)
{
    const auto* path = std::getenv ("DCCI_TEST_PREVIEW_DIR"); if (! path) return;
    const auto directory = juce::File (path); directory.createDirectory();
    juce::Image image (juce::Image::ARGB, view.getWidth(), view.getHeight(), true); juce::Graphics graphics (image); view.paintEntireComponent (graphics, true);
    auto stream = directory.getChildFile (name).createOutputStream();
    check (stream != nullptr && stream->setPosition (0) && stream->truncate().wasOk(), "Interface preview output opened");
    check (juce::PNGImageFormat().writeImageToStream (image, *stream), "Interface preview saved");
}
struct Observer final : juce::AudioProcessorListener
{
    int dirty = 0;
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override { if (details.nonParameterStateChanged) ++dirty; }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
};
juce::MouseEvent mouse (juce::Component& original, juce::Point<float> point, juce::Point<float> start, bool down)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys (down ? juce::ModifierKeys::leftButtonModifier : 0),
             0, 0, 0, 0, 0, &original, &original, now, start, now, 1, point != start };
}
void history (PluginHost& host, bool undo)
{
    bool done = false, ok = false; auto callback = [&] (bool success, const juce::String&) { done = true; ok = success; };
    if (undo) host.undoAsync (callback); else host.redoAsync (callback);
    for (int i = 0; i < 200 && ! done; ++i) pump (5); check (done && ok, "Drag reorder supports history"); pump();
}
void groupMarkRefresh (juce::AudioProcessorEditor& editor, std::uint64_t selected, std::uint64_t other,
                       DCCIUiPreferences& preferences)
{
    auto& registry = ChannelRegistry::get();
    const auto previousTheme = preferences.theme();
    // Retain the previous frame and redraw only invalidated rectangles, as
    // Windows does. A fresh full-editor paint would hide the reported bug.
    juce::Component surface; surface.setSize (editor.getWidth(), editor.getHeight()); surface.addAndMakeVisible (editor);
    const auto& name = control<juce::Label> (editor, "trackName");
    const juce::Rectangle<int> header (name.getX() - 110, name.getY() - 8, 110, 70);
    const auto snapshot = [&] { return surface.createComponentSnapshot (header); };
    const auto matching = [] (const juce::Image& image, juce::Colour colour)
    {
        int count = 0;
        for (int y = 0; y < image.getHeight(); ++y) for (int x = 0; x < image.getWidth(); ++x)
            count += image.getPixelAt (x, y) == colour;
        return count;
    };
    for (const auto theme : { ConsoleTheme::Mode::dark, ConsoleTheme::Mode::bright, ConsoleTheme::Mode::gold })
    {
        editor.setBufferedToImage (false); preferences.setTheme (theme); registry.setGroup (selected, 0); pump();
        editor.setBufferedToImage (true); const auto empty = snapshot();
        for (int group = 1; group <= 12; ++group)
        {
            registry.setGroup (selected, group); pump (35);
            check (matching (snapshot(), juce::Colour (ConsoleMath::groupColours[static_cast<std::size_t> (group - 1)])) == 102,
                   "Group color mark did not refresh without a page switch or full repaint");
        }
        registry.setGroup (other, 6); pump (35);
        check (matching (snapshot(), juce::Colour (ConsoleMath::groupColours[11])) == 102,
               "Another channel's group changed the selected channel's color mark");
        auto& channels = control<juce::ListBox> (editor, "channelList");
        const auto clickRow = [&] (int row)
        {
            channels.selectRow (row);
            channels.getModel()->listBoxItemClicked (row, mouse (channels, { 10, 10 }, { 10, 10 }, false));
        };
        clickRow (1);
        check (matching (snapshot(), juce::Colour (ConsoleMath::groupColours[5])) == 102,
               "Track selection did not synchronously show the newly viewed channel's group");
        registry.setGroup (other, 0); pump (35);
        check (matching (snapshot(), juce::Colour (ConsoleMath::groupColours[5])) == 0,
               "Ungrouping the viewed peer left its color mark visible");
        clickRow (0);
        check (matching (snapshot(), juce::Colour (ConsoleMath::groupColours[11])) == 102,
               "Returning to a grouped track retained the previous track's color");
        registry.setGroup (selected, 0); pump();
        const auto cleared = snapshot();
        for (int y = 0; y < empty.getHeight(); ++y) for (int x = 0; x < empty.getWidth(); ++x)
            check (cleared.getPixelAt (x, y) == empty.getPixelAt (x, y), "Ungrouping left a stale color mark in the retained frame");
    }
    editor.setBufferedToImage (false); surface.removeChildComponent (&editor);
    preferences.setTheme (previousTheme); pump();
    std::cout << "Group color mark: assign, change all 12 colors and ungroup passed with retained partial redraws in all three skins\n";
}
}
int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-InterfaceTests", ""); root.createDirectory(); DCCIFiles::testRoot() = root;
    try
    {
        juce::SharedResourcePointer<DCCIUiPreferences> preferences;
        check (preferences->setLanguage (0) && preferences->setHorizontal (false), "Initial shared preferences saved");
        for (int i = 1; i < DCCILocalisation::languageCount; ++i)
        {
            DCCILocalisation::setLanguage (i);
            for (const auto& entry : DCCILocalisation::catalogue)
            {
                check (DCCILocalisation::text (entry.english) == juce::String::fromUTF8 (entry.translations[i - 1]), "Each UI message uses its requested translation");
                for (const auto* placeholder : { "{0}", "{1}" })
                    check (juce::String (entry.english).contains (placeholder) == DCCILocalisation::text (entry.english).contains (placeholder), "Translation preserves format arguments");
            }
        }
        preferences->setLanguage (0);
        DCCIAudioProcessor a, b;
        a.prepareToPlay (48000, 512); b.prepareToPlay (48000, 512);
        b.getPluginHost().getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
        a.getPluginHost().getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
        for (int i = 0; i < 3; ++i) load (a.getPluginHost());
        std::unique_ptr<juce::AudioProcessorEditor> first (a.createEditor()); pump();
        std::unique_ptr<juce::AudioProcessorEditor> second (b.createEditor()); pump();
        groupMarkRefresh (*first, a.getChannelId(), b.getChannelId(), *preferences);
        auto& pane = container (*first); auto& scroll = viewport (pane);
        const auto firstId = a.getPluginHost().getPluginId (0), middleId = a.getPluginHost().getPluginId (1), lastId = a.getPluginHost().getPluginId (2);
        auto* initialHeader = find (*first, "effectDragHandle-" + juce::String (firstId)); check (initialHeader, "First wrapper header exists");
        juce::AudioProcessorEditor* native = nullptr;
        for (auto* child : initialHeader->getParentComponent()->getChildren())
            if (auto* value = dynamic_cast<juce::AudioProcessorEditor*> (child)) native = value;
        check (native, "Native effect interface remains present");
        auto* hostedProcessor = native->getAudioProcessor();
        // Settings is a page, with a single selected navigation underline.
        control<juce::TextButton> (*first, "settingsTab").onClick();
        check (control<juce::TextButton> (*first, "settingsTab").getToggleState() && ! control<juce::TextButton> (*first, "consoleTab").getToggleState(), "Settings selects its own navigation tab");
        check (control<juce::TextButton> (*first, "clearPluginCache").isVisible() && ! pane.isVisible(), "Settings shows an actionable page");
        control<juce::TextButton> (*first, "languageSection").onClick();
        for (int i = 0; i < DCCILocalisation::languageCount; ++i)
        {
            auto& language = control<juce::TextButton> (*first, "language-" + juce::String (DCCILocalisation::codes[i]));
            check (language.isVisible() && language.getButtonText() == juce::String::fromUTF8 (DCCILocalisation::nativeNames[i]), "Expanded language list uses native names");
        }
        for (int i = 1; i < DCCILocalisation::languageCount; ++i)
        {
            check (preferences->setLanguage (i), "Language preference saved"); pump();
            check (control<juce::TextButton> (*first, "settingsTab").getButtonText() == DCCILocalisation::text ("SETTINGS"), "Current window changes language immediately");
            check (control<juce::TextButton> (*second, "consoleTab").getButtonText() == DCCILocalisation::text ("CONSOLE"), "Other DCC-I windows change language");
            check (control<juce::TextButton> (*first, "language-fr").getButtonText() == "Français", "Native language names stay intact");
            check (hostedProcessor->getActiveEditor() == native, "Language switches preserve native editor identity");
        }
        preview (*first, "DCC-I-1.0.3-settings-traditional.png");
        preferences->setLanguage (0); pump(); preview (*first, "DCC-I-1.0.3-settings.png");
        control<juce::TextButton> (*first, "consoleTab").onClick();
        // User names and hosted controls remain verbatim in every language.
        ChannelRegistry::get().setManualName (a.getChannelId(), "My Custom Track"); preferences->setLanguage (4); pump();
        check (a.getPluginHost().getPluginName (0) == "Remote Gain", "Native effect names remain unchanged");
        preview (*first, "DCC-I-1.0.3-japanese-console.png");
        preferences->setLanguage (5); pump(); preview (*first, "DCC-I-1.0.3-simplified-console.png");
        preferences->setLanguage (6); pump(); preview (*first, "DCC-I-1.0.3-traditional-console.png");
        preferences->setLanguage (0); pump();
        auto* header = find (*first, "effectDragHandle-" + juce::String (firstId)); check (header, "Drag header exists");
        auto* wrapper = header->getParentComponent(); check (wrapper, "Wrapper owns header");
        const auto originalBounds = native->getBounds();
        control<juce::TextButton> (*first, "chainLayout").onClick(); pump();
        check (pane.isHorizontal() && container (*second).isHorizontal(), "Layout switch applies to every instance");
        check (native->getBounds() == originalBounds && native->isVisible(), "Horizontal mode preserves the full native editor size");
        check (find (*first, "effectLeft") && find (*first, "effectRight"), "Horizontal mode shows left/right triangle controls");
        juce::MouseWheelDetails wheel { 0, -.75f, false, false, false };
        pane.mouseWheelMove (mouse (*wrapper, { 4, 4 }, { 4, 4 }, false), wheel);
        check (scroll.getViewPositionX() > 0, "Ordinary mouse wheel scrolls horizontal layout");
        scroll.setViewPosition (0, 0); preview (*first, "DCC-I-1.0.3-horizontal.png");
        // Per-chain overrides never change the other chains' global layout.
        auto& layoutOverride = control<juce::ComboBox> (*first, "chainLayoutOverride");
        layoutOverride.setSelectedId (2, juce::sendNotificationSync); pump();
        check (! pane.isHorizontal() && container (*second).isHorizontal(), "One chain can stay vertical while the global layout is horizontal");
        layoutOverride.setSelectedId (3, juce::sendNotificationSync); preferences->setHorizontal (false); pump();
        check (pane.isHorizontal() && ! container (*second).isHorizontal(), "One horizontal chain remains independent of global vertical layout");
        control<juce::ComboBox> (*first, "jumpToPlugin").setSelectedId (3, juce::sendNotificationSync); pump();
        check (scroll.getViewPositionX() > 0 && native->isVisible(), "Jump selector navigates directly without hiding native plugin interfaces");
        layoutOverride.setSelectedId (1, juce::sendNotificationSync); preferences->setHorizontal (true); pump();
        check (pane.isHorizontal() && a.getPluginHost().getChainLayout() == -1, "Follow global restores the shared layout behavior");
        // Opening Pre-Space never turns either processing section on by itself.
        control<juce::TextButton> (*first, "preSpaceToggle").onClick(); pump();
        check (scroll.getViewPositionX() == 0 && scroll.getViewPositionY() == 0, "Opening Pre-Space brings the section into view after a plugin jump");
        check (find (*first, "preSpacePanel")->isVisible() && ! a.getPluginHost().getPreSpaceSettings().deesser
               && ! a.getPluginHost().getPreSpaceSettings().filters, "Pre-Space opens with both sections disabled");
        check (a.getPluginHost().getPreSpaceSettings().ratio == 4 && a.getPluginHost().getPreSpaceSettings().knee == 3,
            "The DeEsser UI starts with the selected 4:1 default");
        for (int i = 0; i < static_cast<int> (PreSpaceFX::ratios.size()); ++i)
        {
            auto& button = control<juce::TextButton> (*first, "deesserRatio-" + juce::String (i));
            button.onClick();
            check (a.getPluginHost().getPreSpaceSettings().ratio == PreSpaceFX::ratios[static_cast<std::size_t> (i)]
                && a.getPluginHost().getPreSpaceSettings().knee == PreSpaceFX::knees[static_cast<std::size_t> (i)]
                && button.getToggleState(), "Ratio buttons update the ratio, knee and selected state together");
        }
        control<juce::TextButton> (*first, "deesserRatio-2").onClick();
        auto& deesserFine = control<juce::TextButton> (*first, "deesserFineToggle");
        deesserFine.setToggleState (true, juce::dontSendNotification); deesserFine.onClick();
        check (find (*first, "preSpacePanel")->getHeight() == 464, "Fine controls expand into a complete frame in the click's layout pass");
        auto& fineRatio = control<juce::Slider> (*first, "deesserFineRatio");
        fineRatio.onDragStart();
        for (int step = 1; step <= 20; ++step) fineRatio.setValue (PreSpaceFX::ratioStrength (4.0 + step * .001), juce::sendNotificationSync);
        check (std::abs (a.getPluginHost().getPreSpaceSettings().knee - PreSpaceFX::defaultKnee (4.02f)) < .0001f,
            "Tiny fine-ratio movements accumulate their knee change instead of being rounded away");
        fineRatio.setValue (PreSpaceFX::ratioStrength (5.37), juce::sendNotificationSync); fineRatio.onDragEnd();
        const auto adjusted = a.getPluginHost().getPreSpaceSettings();
        check (std::abs (adjusted.ratio - 5.37f) < 1e-5f && std::abs (adjusted.knee - PreSpaceFX::defaultKnee (5.37f)) < .0001f,
            "Fine ratio adjustment follows the progressive knee");
        history (a.getPluginHost(), true); check (a.getPluginHost().getPreSpaceSettings().ratio == 4, "One Undo restores a ratio gesture");
        history (a.getPluginHost(), false); check (a.getPluginHost().getPreSpaceSettings() == adjusted, "One Redo restores both fine values");
        control<juce::Slider> (*first, "deesserFineKnee").setValue (2.85, juce::sendNotificationSync);
        check (std::abs (a.getPluginHost().getPreSpaceSettings().knee - 2.85f) < .001f, "Knee can be fine tuned independently");
        control<juce::TextButton> (*first, "deesserRatio-2").onClick();
        deesserFine.setToggleState (false, juce::dontSendNotification); deesserFine.onClick();
        control<juce::TextButton> (*first, "deesserEnable").onClick();
        control<juce::TextButton> (*first, "filtersEnable").onClick(); pump();
        auto& deessFrequency = control<juce::Slider> (*first, "deesserFrequency");
        deessFrequency.onDragStart(); deessFrequency.setValue (6000, juce::sendNotificationSync);
        deessFrequency.setValue (7234, juce::sendNotificationSync); deessFrequency.onDragEnd(); pump();
        check (a.getPluginHost().getPreSpaceSettings().frequency == 7234, "De-esser frequency is directly draggable with full-Hz values");
        history (a.getPluginHost(), true); check (a.getPluginHost().getPreSpaceSettings().frequency == 5000, "One Undo reverses a whole built-in frequency drag");
        history (a.getPluginHost(), false); check (a.getPluginHost().getPreSpaceSettings().frequency == 7234, "Built-in Redo restores the final frequency");
        control<juce::TextButton> (*first, "highpassPreset-3").onClick(); pump();
        auto& hpFineFrequency = control<juce::Slider> (*first, "highpassFineFrequency");
        check (hpFineFrequency.getMinimum() == 151 && hpFineFrequency.getMaximum() == 299 && hpFineFrequency.getValue() == 200, "Fine tuning is centered on the chosen nominal frequency");
        hpFineFrequency.setValue (210, juce::sendNotificationSync);
        control<juce::Slider> (*first, "highpassFineSlope").setValue (20, juce::sendNotificationSync);
        control<juce::TextButton> (*first, "highpassPreset-2").onClick(); pump();
        check (a.getPluginHost().getPreSpaceSettings().hpFrequency == 150
               && a.getPluginHost().getPreSpaceSettings().hpSlope == 20, "Changing a frequency resets only that frequency's fine tuning");
        preview (*first, "DCC-I-1.0.3-prespace.png");
        control<juce::TextButton> (*first, "preSpaceToggle").onClick(); pump();
        const auto collapsed = a.getPluginHost().getPreSpaceSettings();
        check (! collapsed.open && collapsed.frequency == 7234 && collapsed.deesser && collapsed.filters, "Collapsing Pre-Space takes it offline while remembering settings");
        check (hostedProcessor->getActiveEditor() == native, "Built-in settings and chain overrides never recreate native editors");
        a.getPluginHost().setPreSpaceSettings ({}); pump();
        // Bypass state is explicit and independent from the other buttons.
        a.getPluginHost().setPluginBypassedById (firstId, true); pump();
        check (control<juce::TextButton> (*wrapper, "effectBypass").getToggleState(), "Bypass selects the blue active state");
        a.getPluginHost().setPluginBypassedById (firstId, false); pump();
        check (! control<juce::TextButton> (*wrapper, "effectBypass").getToggleState(), "Enabled effect keeps neutral button state");
        // Keep the exact source component through mouse drags, scrolls and a
        // layout switch, and commit one move only when the mouse is released.
        const juce::Point<float> start { 10, 10 };
        wrapper->mouseDown (mouse (*header, start, start, true));
        wrapper->mouseDrag (mouse (*header, { 1700, 20 }, start, true));
        pane.mouseWheelMove (mouse (*header, { 1700, 20 }, start, true), wheel);
        check (a.getPluginHost().getPluginId (0) == firstId, "Holding and scrolling do not prematurely drop the effect");
        preferences->setHorizontal (false); pump();
        check (find (*first, "effectDragHandle-" + juce::String (firstId)) == header, "Layout switch retains drag source and mouse capture target");
        wrapper->mouseDrag (mouse (*header, { 20, 3000 }, start, true));
        check (native == hostedProcessor->getActiveEditor(), "Dragging does not recreate plugin windows");
        wrapper->mouseUp (mouse (*header, { 20, 3000 }, start, false)); pump();
        check (a.getPluginHost().getPluginId (0) == middleId && a.getPluginHost().getPluginId (1) == lastId && a.getPluginHost().getPluginId (2) == firstId, "Release commits the chosen strip order");
        history (a.getPluginHost(), true); check (a.getPluginHost().getPluginId (0) == firstId, "One Undo reverses the whole drag");
        history (a.getPluginHost(), false); check (a.getPluginHost().getPluginId (2) == firstId, "One Redo reapplies the whole drag");
        preview (*first, "DCC-I-1.0.3-vertical.png");
        // Resize persists in the owner, the host state and future editor windows.
        Observer observer; a.addListener (&observer); pump (500); observer.dirty = 0;
        first->setSize (1637, 947); pump (600); check (observer.dirty == 1, "Resize sends one completed state notification");
        juce::MemoryBlock state; a.getStateInformation (state); pump (600); const auto clean = observer.dirty; pump (1300);
        check (observer.dirty == clean, "Idle windows never continually dirty a saved session");
        first.reset(); first.reset (a.createEditor()); check (first->getWidth() == 1637 && first->getHeight() == 947, "Closing and reopening restores exact size");
        b.setStateInformation (state.getData(), static_cast<int> (state.getSize())); pump (200);
        check (second->getWidth() == 1637 && second->getHeight() == 947, "Session restore updates an already open editor");
        second.reset(); second.reset (b.createEditor()); check (second->getWidth() == 1637 && second->getHeight() == 947, "Recreated processor editor uses saved session size");
        a.removeListener (&observer);
        // A separate preference owner represents another AU/VST3/app process.
        DCCIUiPreferences external; check (external.setLanguage (5) && external.setHorizontal (true), "External process preference values saved");
        preferences->reload(); pump(); check (container (*first).isHorizontal() && preferences->language() == 5, "Shared file propagates preferences across modules");
        first.reset(); second.reset(); pump();
        preferences->setLanguage (0); preferences->setHorizontal (false);
        std::cout << "2.0.3 interface, group-color redraw, localisation, layout, drag/history and window persistence checks passed\n";
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; root.deleteRecursively(); return 1; }
    pump(); root.deleteRecursively(); return 0;
}
