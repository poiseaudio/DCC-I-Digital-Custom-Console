# Keep the bundled JUCE archive/tree unchanged. Compile this narrow header
# overlay so plugin factory enumeration receives the same context as loading.
set(_dcci_vst3_impl "${DCCI_JUCE_DIR}/modules/juce_audio_processors_headless/format_types/juce_VST3PluginFormatImpl.h")
file(READ "${_dcci_vst3_impl}" _dcci_vst3_source)
string(REPLACE "\r\n" "\n" _dcci_vst3_source "${_dcci_vst3_source}")
set(_dcci_scan_anchor "        StringArray foundNames;\n        PFactoryInfo factoryInfo;")
set(_dcci_scan_replacement "        // Poise: WaveShell factories may populate/reorder classes when given a host.\n        // Set the context before countClasses/getClassInfo, just as instance loading does.\n        VSTComSmartPtr<IPluginFactory3> factory3;\n        if (factory3.loadFrom (&factory))\n            factory3->setHostContext (&host.asFUnknown());\n\n${_dcci_scan_anchor}")
string(FIND "${_dcci_vst3_source}" "${_dcci_scan_anchor}" _dcci_anchor_position)
if(_dcci_anchor_position EQUAL -1)
    message(FATAL_ERROR "The VST3 scanner compatibility patch does not match this JUCE source. Use the bundled JUCE dependency.")
endif()
string(REPLACE "${_dcci_scan_anchor}" "${_dcci_scan_replacement}" _dcci_patched_source "${_dcci_vst3_source}")

# A WaveShell catalog can change without regenerated moduleinfo.json. Enumerate
# the live factory so stale fast metadata cannot hide newly installed effects.
set(_dcci_fast_anchor "    static std::vector<PluginDescription> findDescriptionsFast (const File& file)\n    {\n")
set(_dcci_fast_replacement "${_dcci_fast_anchor}        // Poise: always ask WaveShell's live factory for its current catalog.\n        if (file.getFileNameWithoutExtension().startsWithIgnoreCase (\"WaveShell\"))\n            return {};\n\n")
string(FIND "${_dcci_patched_source}" "${_dcci_fast_anchor}" _dcci_fast_position)
if(_dcci_fast_position EQUAL -1)
    message(FATAL_ERROR "The VST3 metadata compatibility patch does not match this JUCE source.")
endif()
string(REPLACE "${_dcci_fast_anchor}" "${_dcci_fast_replacement}" _dcci_patched_source "${_dcci_patched_source}")

set(DCCI_VST3_OVERLAY "${CMAKE_CURRENT_BINARY_DIR}/poise-vst3-overlay")
set(_dcci_overlay_header "${DCCI_VST3_OVERLAY}/juce_audio_processors_headless/format_types/juce_VST3PluginFormatImpl.h")
file(MAKE_DIRECTORY "${DCCI_VST3_OVERLAY}/juce_audio_processors_headless/format_types")
set(_dcci_previous "")
if(EXISTS "${_dcci_overlay_header}")
    file(READ "${_dcci_overlay_header}" _dcci_previous)
endif()
if(NOT _dcci_previous STREQUAL _dcci_patched_source)
    file(WRITE "${_dcci_overlay_header}" "${_dcci_patched_source}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_dcci_vst3_impl}")
