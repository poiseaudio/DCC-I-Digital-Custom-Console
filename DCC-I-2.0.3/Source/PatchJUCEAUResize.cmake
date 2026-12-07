# Apply only to the private JUCE 9.0.2 build copy. REAPER can enlarge an AU
# host view without asking the editor to change size, leaving blank margins.
# Make the AU view follow its host, then forward actual view frame changes to
# the JUCE editor. The editor's normal childBoundsChanged path resizes the host
# when the plugin itself chooses a new size.
if(NOT DEFINED DCCI_JUCE_SOURCE)
    message(FATAL_ERROR "Set DCCI_JUCE_SOURCE to the copied JUCE 9.0.2 source tree")
endif()

set(au_wrapper "${DCCI_JUCE_SOURCE}/modules/juce_audio_plugin_client/juce_audio_plugin_client_AU_1.mm")
if(NOT EXISTS "${au_wrapper}")
    message(FATAL_ERROR "JUCE AU wrapper is missing: ${au_wrapper}")
endif()

file(READ "${au_wrapper}" source)
string(FIND "${source}" "dcciFrameDidChange:" already_patched)
if(already_patched EQUAL -1)
    set(frame_anchor "            [view setPostsFrameChangedNotifications: YES];")
    set(class_anchor "            addMethod (@selector (viewDidMoveToWindow), [] (id self, SEL)")
    string(FIND "${source}" "${frame_anchor}" has_frame_anchor)
    string(FIND "${source}" "${class_anchor}" has_class_anchor)
    if(has_frame_anchor EQUAL -1 OR has_class_anchor EQUAL -1)
        message(FATAL_ERROR "JUCE 9.0.2 AU view differs from expected source; no AU wrapper was changed")
    endif()

    set(frame_replacement [=[            [view setPostsFrameChangedNotifications: YES];
            [view setAutoresizingMask: (NSViewWidthSizable | NSViewHeightSizable)];
            [[NSNotificationCenter defaultCenter] addObserver: view
                                                     selector: @selector (dcciFrameDidChange:)
                                                         name: NSViewFrameDidChangeNotification
                                                       object: view];]=])
    string(REPLACE "${frame_anchor}" "${frame_replacement}" source "${source}")

    set(class_replacement [=[            addMethod (@selector (dcciFrameDidChange:), [] (id self, SEL, NSNotification*)
            {
                auto* holder = getEditor (self);
                if (holder == nullptr || holder->getChildComponent (0) == nullptr)
                    return;

                const auto logical = convertFromHostBounds ([(NSView*) self bounds]);
                const auto width = roundToInt (logical.size.width);
                const auto height = roundToInt (logical.size.height);
                if (width < 32 || height < 32)
                    return;

                auto* editor = static_cast<AudioProcessorEditor*> (holder->getChildComponent (0));
                if (editor->getWidth() != width || editor->getHeight() != height)
                    editor->setSize (width, height);
            });

]=])
    string(REPLACE "${class_anchor}" "${class_replacement}${class_anchor}" source "${source}")
    file(WRITE "${au_wrapper}" "${source}")
endif()

message(STATUS "JUCE AU host-view resizing is ready in the build copy")
