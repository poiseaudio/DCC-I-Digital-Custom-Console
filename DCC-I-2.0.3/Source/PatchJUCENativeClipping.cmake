# JUCE 9.0.2 attaches hosted AU/VST3 NSViews directly to the peer. A JUCE
# Viewport cannot clip those sibling native views, so scrolling an editor draws
# over toolbars and other effects. Apply only to the private macOS build copy.
if(NOT DEFINED DCCI_JUCE_SOURCE)
    message(FATAL_ERROR "Set DCCI_JUCE_SOURCE to the copied JUCE 9.0.2 source tree")
endif()
set(attachment_file "${DCCI_JUCE_SOURCE}/modules/juce_gui_extra/native/juce_NSViewComponent_mac.mm")
set(parent_file "${DCCI_JUCE_SOURCE}/modules/juce_audio_processors/utilities/juce_NSViewComponentWithParent.h")
file(READ "${attachment_file}" source)
string(REPLACE "\r\n" "\n" source "${source}")
string(FIND "${source}" "DCCIClipView" patched)
if(patched EQUAL -1)
    set(anchor [=[        [view retain];
        [view setPostsFrameChangedNotifications: YES];]=])
    set(replacement [=[        [view retain];
        // Keep the plugin view attached to a stable clipping parent throughout
        // scrolling. Never hide/delete/recreate a native editor to clip it.
        clipView = [getDCCIClipClass().createInstance() init];
        [clipView setAutoresizesSubviews: NO];
        [clipView addSubview: view];
        [view setPostsFrameChangedNotifications: YES];]=])
    string(FIND "${source}" "${anchor}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Unexpected JUCE 9.0.2 native view attachment source")
    endif()
    string(REPLACE "${anchor}" "${replacement}" source "${source}")
    string(REPLACE "        [view release];" "        [view release];\n        [clipView release];" source "${source}")
    # A viewport can resize without moving/resizing this native child. The
    # base watcher suppresses that callback, but its clipping still changes.
    set(anchor "        if (comp.isOnDesktop() && wasResized)")
    string(REPLACE "${anchor}" "        if (wasResized && (&comp != &owner || comp.isOnDesktop()))" source "${source}")

    set(anchor [=[            const auto newArea = peer->getAreaCoveredBy (owner);

            if (convertToRectInt ([view frame]) != newArea)
                [view setFrame: makeCGRect (newArea)];]=])
    set(replacement [=[            const auto newArea = peer->getAreaCoveredBy (owner);
            auto visibleArea = newArea;
            for (auto* parent = owner.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
                visibleArea = visibleArea.getIntersection (peer->getAreaCoveredBy (*parent));

            if (convertToRectInt ([clipView frame]) != visibleArea)
                [clipView setFrame: makeCGRect (visibleArea)];
            const auto childArea = newArea.translated (-visibleArea.getX(), -visibleArea.getY());
            if (convertToRectInt ([view frame]) != childArea)
                [view setFrame: makeCGRect (childArea)];
            [clipView setHidden: ! owner.isShowing() || visibleArea.isEmpty()];]=])
    string(FIND "${source}" "${anchor}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Unexpected JUCE 9.0.2 native view positioning source")
    endif()
    string(REPLACE "${anchor}" "${replacement}" source "${source}")
    string(REPLACE "[peerView addSubview: view];" "[peerView addSubview: clipView];" source "${source}")
    string(REPLACE "        [view setHidden: ! owner.isShowing()];" "        componentMovedOrResized (false, false);" source "${source}")
    string(REPLACE "        [view setAlphaValue: (CGFloat) owner.getAlpha()];" "        [clipView setAlphaValue: (CGFloat) owner.getAlpha()];" source "${source}")

    set(anchor [=[    Component& owner;
    ComponentPeer* currentPeer = nullptr;]=])
    set(replacement [=[    struct DCCIClipView final : ObjCClass<NSView>
    {
        DCCIClipView() : ObjCClass ("DCCIClipView_")
        {
            addMethod (@selector (isFlipped), [] (id, SEL) { return YES; });
            // Explicit clipping is needed when linked against macOS 14+.
            JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wundeclared-selector")
            addMethod (@selector (clipsToBounds), [] (id, SEL) { return YES; });
            JUCE_END_IGNORE_WARNINGS_GCC_LIKE
            registerClass();
        }
    };
    static DCCIClipView& getDCCIClipClass()
    {
        static DCCIClipView result;
        return result;
    }
    NSView* clipView = nil;
    Component& owner;
    ComponentPeer* currentPeer = nullptr;]=])
    string(REPLACE "${anchor}" "${replacement}" source "${source}")
    string(REPLACE "if ([view superview] != nil)\n            [view removeFromSuperview];" "if ([clipView superview] != nil)\n            [clipView removeFromSuperview];" source "${source}")

    # resizeToFitView must not restore a peer-relative origin on the native
    # child, which now uses clip-relative coordinates.
    set(anchor [=[        if (auto* peer = getTopLevelComponent()->getPeer())
        {
            const auto position = peer->getAreaCoveredBy (*this).getPosition();
            [view setFrameOrigin: convertToCGPoint (position)];
        }]=])
    string(REPLACE "${anchor}" "        static_cast<NSViewAttachment*> (attachment.get())->componentMovedOrResized (true, true);" source "${source}")
    file(WRITE "${attachment_file}" "${source}")
endif()

# FabFilter's one-pixel nudge must likewise retain clip-relative coordinates.
file(READ "${parent_file}" parent_source)
string(REPLACE "\r\n" "\n" parent_source "${parent_source}")
string(FIND "${parent_source}" "dcciOriginalFrame" patched)
if(patched EQUAL -1)
    set(anchor [=[            const auto newArea = peer->getAreaCoveredBy (*this);
            [view setFrame: makeCGRect (newArea.withHeight (newArea.getHeight() + 1))];
            [view setFrame: makeCGRect (newArea)];]=])
    set(replacement [=[            const auto dcciOriginalFrame = [view frame];
            ignoreUnused (peer);
            auto nudged = dcciOriginalFrame;
            nudged.size.height += 1;
            [view setFrame: nudged];
            [view setFrame: dcciOriginalFrame];
            resizeViewToFit();]=])
    string(FIND "${parent_source}" "${anchor}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Unexpected JUCE 9.0.2 FabFilter native view source")
    endif()
    string(REPLACE "${anchor}" "${replacement}" parent_source "${parent_source}")
    file(WRITE "${parent_file}" "${parent_source}")
endif()
message(STATUS "Hosted AU/VST3 native views follow their viewport clipping in the build copy")
