# Native HWND children are attached to the JUCE peer, not the Viewport.
# Keep their full plugin size; constrain drawing/input to ancestor bounds.
if(NOT DEFINED DCCI_JUCE_SOURCE)
    message(FATAL_ERROR "Set DCCI_JUCE_SOURCE to the private JUCE 9.0.2 build copy")
endif()
set(native_file "${DCCI_JUCE_SOURCE}/modules/juce_gui_extra/native/juce_HWNDComponent_windows.cpp")
file(READ "${native_file}" source)
string(REPLACE "\r\n" "\n" source "${source}")
string(FIND "${source}" "DCCI native redraw batching v1" patched)
if(NOT patched EQUAL -1)
    message(STATUS "Windows hosted native clipping and resize redraw batching are ready in the build copy")
    return()
endif()
# Upgrade a 1.0.0 private JUCE copy in place; validate every new anchor before
# writing. Never patch the user's original JUCE tree or replace native editors.
set(legacy_bounds [=[            SetWindowPos (hwnd, nullptr, area.getX(), area.getY(), area.getWidth(), area.getHeight(), flagsToSend);

            // DCCI native HWND viewport clipping. Use physical pixels once;
            // clipping never changes the editor's size or detaches its view.
            auto visible = peer->getAreaCoveredBy (owner);
            for (auto* parent = owner.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
                visible = visible.getIntersection (peer->getAreaCoveredBy (*parent));
            const auto physical = (visible.toFloat() * peer->getPlatformScaleFactor()).getLargestIntegerWithin();
            const auto clip = physical.isEmpty() ? Rectangle<int>()
                : physical.translated (-area.getX(), -area.getY());
            if (! haveClip || clip != lastClip)
                if (auto region = CreateRectRgn (clip.getX(), clip.getY(), clip.getRight(), clip.getBottom()))
                {
                    // Windows takes ownership only on success.
                    if (SetWindowRgn (hwnd, region, TRUE) != 0)
                    { lastClip = clip; haveClip = true; }
                    else DeleteObject (region);
                }

            invalidateHWNDAndChildren();]=])
set(stock_bounds [=[            SetWindowPos (hwnd, nullptr, area.getX(), area.getY(), area.getWidth(), area.getHeight(), flagsToSend);

            invalidateHWNDAndChildren();]=])
string(REPLACE "${legacy_bounds}" "${stock_bounds}" source "${source}")
set(legacy_watcher [=[    void componentMovedOrResized (Component& comp, bool moved, bool resized) override
    {
        ComponentMovementWatcher::componentMovedOrResized (comp, moved, resized);
        // Ancestor resizing can change clipping while our own size/position
        // stays fixed. The ordinary movement watcher omits that notification.
        if (&comp != &owner && resized) componentMovedOrResized (false, false);
    }]=])
string(REPLACE "${legacy_watcher}" "    using ComponentMovementWatcher::componentMovedOrResized;" source "${source}")
string(REPLACE "    Rectangle<int> lastClip;\n    bool haveClip = false;\n" "" source "${source}")
set(bounds_anchor [=[            SetWindowPos (hwnd, nullptr, area.getX(), area.getY(), area.getWidth(), area.getHeight(), flagsToSend);

            invalidateHWNDAndChildren();]=])
set(watcher_anchor "    using ComponentMovementWatcher::componentMovedOrResized;")
set(member_anchor "    Component& owner;\n    ComponentPeer* currentPeer = nullptr;")
foreach(anchor IN ITEMS bounds_anchor watcher_anchor member_anchor)
    string(FIND "${source}" "${${anchor}}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Unexpected JUCE 9.0.2 HWND source (${anchor}); no clipping changes written")
    endif()
endforeach()
set(replacement [=[            // DCCI native redraw batching v1. Preserve native plugin buffers
            // while their position/clip changes, then queue one paint without
            // a background erase. Other HWNDComponent users keep JUCE behavior.
            bool dcciHosted = false;
            for (auto* parent = owner.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
                if (static_cast<bool> (parent->getProperties()["DCCIChainScrollTarget"])) { dcciHosted = true; break; }
            if (dcciHosted) flagsToSend |= SWP_NOREDRAW;
            SetWindowPos (hwnd, nullptr, area.getX(), area.getY(), area.getWidth(), area.getHeight(), flagsToSend);
            if (! dcciHosted) { invalidateHWNDAndChildren(); return; }

            // DCCI native HWND viewport clipping. Use physical pixels once;
            // clipping never changes the editor's size or detaches its view.
            auto visible = peer->getAreaCoveredBy (owner);
            for (auto* parent = owner.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
                visible = visible.getIntersection (peer->getAreaCoveredBy (*parent));
            const auto physical = (visible.toFloat() * peer->getPlatformScaleFactor()).getLargestIntegerWithin();
            const auto clip = physical.isEmpty() ? Rectangle<int>()
                : physical.translated (-area.getX(), -area.getY());
            bool changed = false;
            if (! haveClip || clip != lastClip)
                if (auto region = CreateRectRgn (clip.getX(), clip.getY(), clip.getRight(), clip.getBottom()))
                {
                    // Windows takes ownership only on success. FALSE avoids a
                    // synchronous erase/redraw in the middle of viewport sizing.
                    if (SetWindowRgn (hwnd, region, FALSE) != 0)
                    { lastClip = clip; haveClip = true; changed = true; }
                    else DeleteObject (region);
                }
            if (changed || wasMoved || wasResized)
            {
                RedrawWindow (hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_NOERASE);
                if (auto* parent = owner.getParentComponent()) parent->repaint();
            }]=])
string(REPLACE "${bounds_anchor}" "${replacement}" source "${source}")
set(replacement [=[    void componentMovedOrResized (Component& comp, bool moved, bool resized) override
    {
        ComponentMovementWatcher::componentMovedOrResized (comp, moved, resized);
        // Ancestor resizing can change clipping while our own size/position
        // stays fixed. The ordinary movement watcher omits that notification.
        if (&comp != &owner && resized) componentMovedOrResized (false, false);
    }]=])
string(REPLACE "${watcher_anchor}" "${replacement}" source "${source}")
string(REPLACE "${member_anchor}" "    Rectangle<int> lastClip;\n    bool haveClip = false;\n${member_anchor}" source "${source}")
file(WRITE "${native_file}" "${source}")
message(STATUS "Windows hosted native clipping and resize redraw batching are ready in the build copy")
