#include "../Source/PluginProcessor.h"
#include "../Source/PluginRegistry.h"
#include "../Source/ChannelNavigator.h"
#include "../Source/DCCILookAndFeel.h"
#include <iostream>
#include <stdexcept>

namespace
{
void check (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); }
void pump (int ms = 100) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
juce::AccessibilityHandler* item (juce::Component& c, const juce::String& title)
{
    if (auto* h = c.getAccessibilityHandler(); h && h->getTitle() == title) return h;
    for (auto* child : c.getChildren()) if (auto* h = item (*child, title)) return h;
    return nullptr;
}
juce::AccessibilityHandler* popupItem (const juce::String& title)
{
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i) if (auto* found = item (*desktop.getComponent (i), title)) return found;
    return nullptr;
}
juce::ListBox* list (juce::Component& c)
{
    if (auto* box = dynamic_cast<juce::ListBox*> (&c)) return box;
    for (auto* child : c.getChildren()) if (auto* result = list (*child)) return result;
    return nullptr;
}
juce::TextEditor* search (juce::Component& c)
{
    if (auto* field = dynamic_cast<juce::TextEditor*> (&c)) return field;
    for (auto* child : c.getChildren()) if (auto* result = search (*child)) return result;
    return nullptr;
}
void open (juce::ListBox& box, int row)
{
    const auto now = juce::Time::getCurrentTime();
    const juce::Point<float> position (80, box.getRowPosition (row, false).getCentreY());
    juce::Desktop::getInstance().getMainMouseSource().setScreenPosition (box.localPointToGlobal (position));
    juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), position,
        juce::ModifierKeys::rightButtonModifier, 0, 0, 0, 0, 0, &box, &box, now, position, now, 1, false);
    box.getListBoxModel()->listBoxItemClicked (row, event); pump (20);
    check (juce::Component::getCurrentlyModalComponent() != nullptr, "Right-click did not open a channel popup");
}
std::vector<std::uint64_t> ids (std::uint64_t source)
{ std::vector<std::uint64_t> result; for (const auto& c : ChannelRegistry::get().orderingTargets (source)) result.push_back (c.id); return result; }
void preview (juce::Component& parent, juce::Component& child)
{
    if (const char* path = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
    {
        const auto area = parent.getScreenBounds().getUnion (child.getScreenBounds()).expanded (8);
        juce::Image image (juce::Image::RGB, area.getWidth(), area.getHeight(), true); juce::Graphics g (image); g.fillAll (juce::Colour (0xff1a1f25));
        for (auto* c : { &parent, &child }) g.drawImageAt (c->createComponentSnapshot (c->getLocalBounds()), c->getScreenX() - area.getX(), c->getScreenY() - area.getY());
        const juce::File file = juce::File (path).getChildFile ("DCC-I-1.0.3-channel-order.png");
        file.getParentDirectory().createDirectory(); file.deleteFile(); juce::FileOutputStream out (file); juce::PNGImageFormat png;
        check (out.openedOk() && png.writeImageToStream (image, out), "Channel menu preview did not save");
    }
}
void exercise (bool nativeDisplay)
{
    auto& registry = ChannelRegistry::get();
    std::vector<std::unique_ptr<DCCIAudioProcessor>> tracks;
    for (const char* name : { "Kick", "Snare", "Twin", "Twin", "Foreign", "Other bank" })
    {
        auto p = std::make_unique<DCCIAudioProcessor>(); registry.setManualName (p->getChannelId(), name);
        tracks.push_back (std::move (p));
    }
    const auto a = tracks[0]->getChannelId(), b = tracks[1]->getChannelId(), c = tracks[2]->getChannelId(), d = tracks[3]->getChannelId();
    for (int i = 0; i < 6; ++i) registry.setHostPosition (tracks[i]->getChannelId(), i + 1, i == 4 ? 2 : 1);
    registry.setBank (tracks[5]->getChannelId(), "Separate");
    check (ids (a) == std::vector<std::uint64_t> { a, b, c, d }, "Targets included another project or bank");
    check (registry.placeRelative (d, a, false) && ids (a) == std::vector<std::uint64_t> { d, a, b, c }, "Move before failed at first position");
    check (registry.placeRelative (d, c, true) && ids (a) == std::vector<std::uint64_t> { a, b, c, d }, "Move after failed at last position");
    const auto unchanged = ids (a); const auto order = registry.find (a)->order;
    check (! registry.placeRelative (a, a, false) && ! registry.placeRelative (a, b, false) && ! registry.placeRelative (a, 999999, true), "Self/no-op/stale move mutated order");
    check (ids (a) == unchanged && registry.find (a)->order == order, "No-op ordering changed persistent metadata");
    for (auto id : unchanged) check (registry.find (id)->manualOrder, "Manual order did not apply to the complete session");
    check (! registry.find (tracks[4]->getChannelId())->manualOrder && ! registry.find (tracks[5]->getChannelId())->manualOrder, "Ordering changed another session/bank");
    {
        juce::MemoryBlock saved; tracks[0]->getStateInformation (saved);
        const auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
        check (xml && xml->getBoolAttribute ("manualOrder") && xml->getDoubleAttribute ("channelOrder") == registry.find (a)->order,
               "Manual order survives project serialization without a native window");
    }
    registry.setFollowHostOrder (a, true); check (ids (a) == unchanged, "Resume DAW order lost track identities");
    if (! nativeDisplay)
    {
        std::cout << "Before/after ordering, boundaries, session isolation, duplicate names, no-op edits and serialization passed. Native hover/submenu checks skipped: no connected display.\n";
        return;
    }
    // The actual navigator popup, with a search hiding every target track.
    DCCILookAndFeel look; ChannelNavigator navigator (a, [] (std::uint64_t) {}); navigator.setLookAndFeel (&look);
    navigator.setBounds (20, 20, 330, 520); navigator.addToDesktop (juce::ComponentPeer::windowHasTitleBar); navigator.setVisible (true);
    navigator.setWantsKeyboardFocus (true); navigator.toFront (true); navigator.grabKeyboardFocus(); pump();
    auto* box = list (navigator); auto* field = search (navigator); check (box && field, "Navigator controls not found");
    field->setText ("Kick"); pump(); check (box->getListBoxModel()->getNumRows() == 1, "Search fixture did not hide targets");
    open (*box, 0); auto* menu = juce::Component::getCurrentlyModalComponent();
    auto* before = item (*menu, "Put channel before"); auto* after = item (*menu, "Put channel after");
    check (before && after && item (*menu, "Move channel up") && item (*menu, "Move channel down"), "Context menu did not retain up/down and add both submenus");
    // Move the real JUCE mouse onto the submenu item; no click is required.
    juce::Desktop::getInstance().getMainMouseSource().setScreenPosition (after->getComponent().getScreenBounds().getCentre().toFloat()); pump (650);
    auto* target = popupItem ("04  Twin"); check (target != nullptr, "Hover did not reveal full-session targets outside search");
    auto* child = target->getComponent().getTopLevelComponent();
    check (child != menu, "Targets appeared inside the same popup box");
    const auto parentBounds = menu->getScreenBounds(), childBounds = child->getScreenBounds();
    check (childBounds.getX() >= parentBounds.getRight() - 8 || childBounds.getRight() <= parentBounds.getX() + 8,
        "Submenu did not open horizontally beside the parent");
    check (popupItem ("03  Twin") != nullptr && popupItem ("01  Kick") != nullptr && popupItem ("05  Foreign") == nullptr,
        "Targets lost duplicate names/self identity or included another project");
    preview (*menu, *child);
    check (target->getActions().invoke (juce::AccessibilityActionType::press), "Target was not actionable"); pump (200);
    check (ids (a) == std::vector<std::uint64_t> { b, c, d, a }, "Actual submenu selected the wrong duplicate-name target");
    // Source is still the only search result; before/after operate on real order.
    open (*box, 0); menu = juce::Component::getCurrentlyModalComponent(); before = item (*menu, "Put channel before");
    check (before && before->getActions().invoke (juce::AccessibilityActionType::showMenu), "Before submenu did not open"); pump();
    auto* first = popupItem ("01  Snare"); check (first && first->getActions().invoke (juce::AccessibilityActionType::press), "Before target did not activate"); pump (150);
    check (ids (a) == unchanged, "Actual before submenu did not place source first");
    // A removed target while the submenu is open is rejected without a reorder.
    open (*box, 0); menu = juce::Component::getCurrentlyModalComponent(); after = item (*menu, "Put channel after");
    check (after && after->getActions().invoke (juce::AccessibilityActionType::showMenu), "After submenu did not reopen"); pump();
    target = popupItem ("04  Twin"); check (target != nullptr, "Stale target fixture missing"); registry.remove (d); pump (20);
    const auto survivors = ids (a); target->getActions().invoke (juce::AccessibilityActionType::press); pump();
    check (ids (a) == survivors, "Stale popup target moved surviving tracks");
    navigator.setLookAndFeel (nullptr); navigator.removeFromDesktop();
    juce::MemoryBlock saved; tracks[0]->getStateInformation (saved);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
    check (xml && xml->getBoolAttribute ("manualOrder") && xml->getDoubleAttribute ("channelOrder") == registry.find (a)->order,
        "Manual placement did not survive DAW project serialization");
}
}
int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-order-tests", ""); root.createDirectory(); DCCIFiles::testRoot() = root;
    try
    {
        const bool nativeDisplay = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr;
        exercise (nativeDisplay); pump(); root.deleteRecursively();
        if (! nativeDisplay) return 77;
        std::cout << "Channel ordering passed: before/after, first/last, session/bank isolation, duplicate names, filtered search, real hover side submenu, stale targets, no-op edits and saved manual order.\n"; return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; juce::PopupMenu::dismissAllActiveMenus(); pump(); root.deleteRecursively(); return 1; }
}
