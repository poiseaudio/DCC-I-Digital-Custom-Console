# Preserve parameter wheels and route background wheels to the hosted chain.
# Only modifies DCC-I's private JUCE build copy. Native macOS views use VST3
# IParameterFinder or accessible control hit testing; unknown editors keep
# their normal wheel behavior. Shift-wheel explicitly scrolls the chain.
if(NOT DEFINED DCCI_JUCE_SOURCE)
    message(FATAL_ERROR "Set DCCI_JUCE_SOURCE to the copied JUCE 9.0.2 source tree")
endif()
set(native_file "${DCCI_JUCE_SOURCE}/modules/juce_gui_extra/native/juce_NSViewComponent_mac.mm")
file(READ "${native_file}" native_preflight)
string(FIND "${native_preflight}" "DCCIClipView" clipping_ready)
if(clipping_ready EQUAL -1)
    message(FATAL_ERROR "Apply PatchJUCENativeClipping before PatchJUCEHostedWheel")
endif()
set(vst_file "${DCCI_JUCE_SOURCE}/modules/juce_audio_processors/format_types/juce_VST3PluginFormat.cpp")
file(READ "${vst_file}" source)
string(REPLACE "\r\n" "\n" source "${source}")
string(FIND "${source}" "DCCIWheelParameterHit" patched)
if(patched EQUAL -1)
    set(anchor [=[        setResizable (view->canResize() == kResultTrue, false);]=])
    set(replacement [=[        setResizable (view->canResize() == kResultTrue, false);
       #if JUCE_MAC
        embeddedComponent.getProperties().set ("DCCIWheelParameterHit", var (var::NativeFunction ([this] (const var::NativeFunctionArgs& args) -> var
        {
            if (args.numArguments != 2 || view == nullptr) return -1;
            Steinberg::Vst::IParameterFinder* finder = nullptr;
            if (view->queryInterface (Steinberg::Vst::IParameterFinder::iid, (void**) &finder) != kResultOk || finder == nullptr) return -1;
            Steinberg::Vst::ParamID id = 0;
            const auto result = finder->findParameter (roundToInt (static_cast<double> (args.arguments[0])),
                roundToInt (static_cast<double> (args.arguments[1])), id);
            finder->release();
            return result == kResultTrue ? 1 : 0;
        })));
       #endif]=])
    string(FIND "${source}" "${anchor}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Unexpected JUCE 9.0.2 VST3 wheel setup source")
    endif()
    string(REPLACE "${anchor}" "${replacement}" source "${source}")
    set(anchor [=[    void mouseWheelMove (const MouseEvent&, const MouseWheelDetails& wheel) override
    {
        view->onWheel (wheel.deltaY);
    }]=])
    set(replacement [=[    void mouseWheelMove (const MouseEvent& event, const MouseWheelDetails& wheel) override
    {
        // Unhandled non-native wheel events must be allowed to reach the chain.
        if (view->onWheel (wheel.deltaY) != kResultTrue)
            Component::mouseWheelMove (event, wheel);
    }]=])
    string(FIND "${source}" "${anchor}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Unexpected JUCE 9.0.2 VST3 wheel handler source")
    endif()
    string(REPLACE "${anchor}" "${replacement}" source "${source}")
    file(WRITE "${vst_file}" "${source}")
endif()

set(native_file "${DCCI_JUCE_SOURCE}/modules/juce_gui_extra/native/juce_NSViewComponent_mac.mm")
file(READ "${native_file}" source)
string(REPLACE "\r\n" "\n" source "${source}")
string(FIND "${source}" "routeDCCIWheel" patched)
if(patched EQUAL -1)
    set(anchor [=[        [clipView setAutoresizesSubviews: NO];]=])
    set(replacement [=[        [clipView setAutoresizesSubviews: NO];
        object_setInstanceVariable (clipView, "dcciAttachment", this);
        wheelMonitor = [NSEvent addLocalMonitorForEventsMatchingMask: NSEventMaskScrollWheel handler: ^NSEvent* (NSEvent* event)
        {
            return routeDCCIWheel (event, false) ? nil : event;
        }];]=])
    string(FIND "${source}" "${anchor}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Apply PatchJUCENativeClipping before PatchJUCEHostedWheel")
    endif()
    string(REPLACE "${anchor}" "${replacement}" source "${source}")
    string(REPLACE "        [view release];" "        if (wheelMonitor != nil) [NSEvent removeMonitor: wheelMonitor];\n        object_setInstanceVariable (clipView, \"dcciAttachment\", nullptr);\n        [view release];" source "${source}")
    set(anchor [=[            addMethod (@selector (isFlipped), [] (id, SEL) { return YES; });]=])
    set(replacement [=[            addIvar<NSViewAttachment*> ("dcciAttachment");
            addMethod (@selector (scrollWheel:), [] (id self, SEL, NSEvent* event)
            {
                if (auto* attachment = getIvar<NSViewAttachment*> (self, "dcciAttachment"))
                    attachment->routeDCCIWheel (event, true);
            });
            addMethod (@selector (isFlipped), [] (id, SEL) { return YES; });]=])
    string(REPLACE "${anchor}" "${replacement}" source "${source}")
    set(anchor [=[    NSView* clipView = nil;]=])
    set(replacement [=[    id wheelMonitor = nil;
    Point<double> dcciWheelRemainder;
    static bool dcciControlRole (NSString* role)
    {
        return [role isEqualToString: NSAccessibilitySliderRole] || [role isEqualToString: NSAccessibilityButtonRole]
            || [role isEqualToString: NSAccessibilityCheckBoxRole] || [role isEqualToString: NSAccessibilityRadioButtonRole]
            || [role isEqualToString: NSAccessibilityTextFieldRole] || [role isEqualToString: NSAccessibilityPopUpButtonRole]
            || [role isEqualToString: NSAccessibilityComboBoxRole] || [role isEqualToString: NSAccessibilityIncrementorRole];
    }
    static bool dcciHasAccessibleControls (id element, int depth, int& budget)
    {
        if (element == nil || depth == 0 || --budget < 0) return false;
        if ([element respondsToSelector: @selector (accessibilityRole)] && dcciControlRole ([element accessibilityRole])) return true;
        if ([element respondsToSelector: @selector (accessibilityChildren)])
            for (id child in [element accessibilityChildren])
                if (dcciHasAccessibleControls (child, depth - 1, budget)) return true;
        return false;
    }
    bool routeDCCIWheel (NSEvent* event, bool unhandled)
    {
        // Event interception is limited to the visible native view in this
        // DCC-I viewport, including when several plugin instances are open.
        if (! owner.isShowing() || [event window] != [clipView window]) return false;
        auto* content = [[event window] contentView];
        auto* hit = [content hitTest: [content convertPoint: [event locationInWindow] fromView: nil]];
        if (hit == nil || (hit != clipView && ! [hit isDescendantOf: clipView])) return false;
        Viewport* target = nullptr;
        for (auto* parent = owner.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
            if (static_cast<bool> (parent->getProperties()["DCCIChainScrollTarget"]))
                if ((target = dynamic_cast<Viewport*> (parent)) != nullptr) break;
        if (target == nullptr) return false;
        const bool force = ([event modifierFlags] & NSEventModifierFlagShift) != 0;
        if (! force && ! unhandled)
        {
            bool background = false;
            const auto query = owner.getProperties()["DCCIWheelParameterHit"];
            if (query.isMethod())
            {
                auto point = [view convertPoint: [event locationInWindow] fromView: nil];
                if (! [view isFlipped]) point.y = [view bounds].size.height - point.y;
                const var args[] { static_cast<double> (point.x), static_cast<double> (point.y) };
                const auto result = static_cast<int> (query.getNativeFunction() (var::NativeFunctionArgs (query, args, 2)));
                if (result == 1) return false; // Exact parameter hit: preserve plugin wheel.
                background = result == 0;
            }
            if (! background)
            {
                const auto screenPoint = [[event window] convertPointToScreen: [event locationInWindow]];
                id accessible = [view accessibilityHitTest: screenPoint];
                NSString* role = [accessible respondsToSelector: @selector (accessibilityRole)] ? [accessible accessibilityRole] : nil;
                if (dcciControlRole (role)) return false;
                int budget = 128;
                // Opaque custom editors cannot identify their parameters.
                // Never guess that their whole view is safe to intercept.
                background = ([role isEqualToString: NSAccessibilityGroupRole] || [role isEqualToString: NSAccessibilityStaticTextRole]
                    || [role isEqualToString: NSAccessibilityImageRole]) && dcciHasAccessibleControls (view, 8, budget);
            }
            if (! background) return false;
        }
        auto* canvas = target->getViewedComponent();
        if (canvas == nullptr) return false;
        const auto factor = [event hasPreciseScrollingDeltas] ? 1.0 : 24.0;
        double dx = [event scrollingDeltaX] * factor, dy = [event scrollingDeltaY] * factor;
        if (force) { if (std::abs (dx) > std::abs (dy)) dy = dx; dx = 0.0; }
        dcciWheelRemainder -= Point<double> { dx, dy };
        const auto pixels = dcciWheelRemainder.toInt();
        dcciWheelRemainder -= pixels.toDouble();
        const auto maxY = jmax (0, canvas->getHeight() - target->getViewHeight());
        const auto maxX = jmax (0, canvas->getWidth() - target->getViewWidth());
        const auto newY = jlimit (0, maxY, target->getViewPositionY() + pixels.y);
        const auto newX = jlimit (0, maxX, target->getViewPositionX() + pixels.x);
        if (newY != target->getViewPositionY() || newX != target->getViewPositionX()) target->setViewPosition (newX, newY);
        return true;
    }
    NSView* clipView = nil;]=])
    string(REPLACE "${anchor}" "${replacement}" source "${source}")
    file(WRITE "${native_file}" "${source}")
endif()
# Upgrade existing 1.0.0 wheel routing as well as freshly patched copies.
file(READ "${native_file}" source)
string(FIND "${source}" "DCCI horizontal chain wheel" horizontal_ready)
if(horizontal_ready EQUAL -1)
    set(anchor [=[        auto* canvas = target->getViewedComponent();
        if (canvas == nullptr) return false;]=])
    set(replacement [=[        // DCCI horizontal chain wheel: the wrapper maps an ordinary mouse
        // wheel onto its global layout axis and retains any active header drag.
        if (static_cast<bool> (target->getProperties()["DCCIChainHorizontal"]))
        {
            const auto route = target->getProperties()["DCCIChainWheel"];
            if (route.isMethod())
            {
                const auto factor = [event hasPreciseScrollingDeltas] ? 1.0 : 24.0;
                const var args[] { [event scrollingDeltaX] * factor / 240.0,
                                   [event scrollingDeltaY] * factor / 240.0, force };
                return static_cast<bool> (route.getNativeFunction() (var::NativeFunctionArgs (route, args, 3)));
            }
        }
        auto* canvas = target->getViewedComponent();
        if (canvas == nullptr) return false;]=])
    string(FIND "${source}" "${anchor}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Unexpected DCC-I native wheel routing source; horizontal wheel upgrade not written")
    endif()
    string(REPLACE "${anchor}" "${replacement}" source "${source}")
    file(WRITE "${native_file}" "${source}")
endif()
message(STATUS "Hosted plugin background scrolling preserves reported parameter hits in the build copy")
