cmake_minimum_required(VERSION 3.22)

# Set deployment flags before compiler and JUCE helper configuration. A kit
# built on a newer Mac must also run on Sierra (Intel) and Big Sur (ARM).
if(CMAKE_HOST_APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.12" CACHE STRING "Minimum Intel macOS version for DCC-I")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "DCC-I Mac architectures")
endif()

project(DCCI VERSION 2.0.3 LANGUAGES C CXX)

if(APPLE)
    # A newer SDK must not silently introduce calls missing from older Macs.
    add_compile_options(-Werror=unguarded-availability -Werror=unguarded-availability-new)
endif()

# Windows headers must not define min/max macros before any DCC-I or JUCE
# translation unit is parsed. In particular, max() otherwise breaks the
# latency limit's std::numeric_limits<int>::max() call on Windows only.
if(WIN32)
    add_compile_definitions(NOMINMAX=)
endif()

include(FetchContent)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.2
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)
FetchContent_GetProperties(JUCE SOURCE_DIR dcci_juce_source)
set(DCCI_JUCE_DIR "${dcci_juce_source}")
include("${CMAKE_CURRENT_SOURCE_DIR}/Source/Vst3ScanCompatibility.cmake")

# The bundled build script copies and patches JUCE 9.0.2 so its VST3 wrapper
# forwards the optional host channel index and its AU view tracks host resize.
# Direct builds against ordinary JUCE still compile, with manual channel order
# and the ordinary AU sizing behavior as fallbacks.
set(DCCI_JUCE_TRACK_INDEX 0)
if(EXISTS "${dcci_juce_source}/modules/juce_audio_processors_headless/processors/juce_AudioProcessor.h")
    file(READ "${dcci_juce_source}/modules/juce_audio_processors_headless/processors/juce_AudioProcessor.h" _dcci_processor_header)
    string(FIND "${_dcci_processor_header}" "std::optional<int64_t> channelIndex;" _dcci_index_position)
    if(NOT _dcci_index_position EQUAL -1)
        set(DCCI_JUCE_TRACK_INDEX 1)
    endif()
endif()

set(DCCI_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND DCCI_FORMATS AU)
endif()

juce_add_plugin(DCCI
    COMPANY_NAME "Poise Audio"
    DESCRIPTION "DCC-I Digital Custom Console"
    BUNDLE_ID "audio.poise.dcci"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    LOCAL_NETWORK_PERMISSION_ENABLED TRUE
    LOCAL_NETWORK_PERMISSION_TEXT "DCC-I uses local OSC discovery to link mixer controls with Logic Pro on this Mac."
    PLIST_TO_MERGE "<plist><dict><key>NSBonjourServices</key><array><string>_osc._udp</string></array></dict></plist>"
    PLUGIN_MANUFACTURER_CODE PsAu
    PLUGIN_CODE DccI
    FORMATS ${DCCI_FORMATS}
    PRODUCT_NAME "DCC-I"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/DCC-I-AppIcon.png"
)

target_include_directories(DCCI BEFORE PUBLIC "${DCCI_VST3_OVERLAY}")
juce_generate_juce_header(DCCI)
target_sources(DCCI_Standalone PRIVATE Source/StandaloneMain.cpp)
target_compile_definitions(DCCI_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
if(APPLE)
    set(_dcci_bridge_resource_path "$<TARGET_FILE_DIR:DCCI_Standalone>/../Resources/DCCIBridges")
else()
    set(_dcci_bridge_resource_path "$<TARGET_FILE_DIR:DCCI_Standalone>/DCCIBridges")
endif()
foreach(_bridge_file IN ITEMS "LogicPro/DCC-I Logic Link.device/config.lua" "AbletonLive/DCCI_Link/__init__.py" "AbletonLive/DCCI_Link/bridge.py" "AbletonLive/DCCI_Link/surface.py")
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/${_bridge_file}")
        message(FATAL_ERROR "Missing DAW Link resource: ${_bridge_file}. Extract the complete source kit before building.")
    endif()
endforeach()
file(GLOB_RECURSE _dcci_bridge_resources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Integration/*.lua" "${CMAKE_CURRENT_SOURCE_DIR}/Integration/*.py")
set_property(TARGET DCCI_Standalone APPEND PROPERTY LINK_DEPENDS "${_dcci_bridge_resources}")
add_custom_command(TARGET DCCI_Standalone POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/Integration" "${_dcci_bridge_resource_path}"
    VERBATIM)

target_sources(DCCI
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/ConsoleWidgets.cpp
        Source/ConsoleTheme.h
        Source/ConsoleTooltipWindow.h
        Source/ConsoleLinkService.cpp
        Source/PreviewAudioStream.h
        Source/LiveAudioPreview.h
        Source/LatencyDelay.h
        Source/ConsoleState.h
        Source/ReaperRuntime.h
        Source/ReaperRuntimeFiles.h
        Source/LogicBridge/LogicProtocol.h
        Source/LogicBridge/LogicRuntime.h
        Source/LogicBridge/NativeBridgeClient.cpp
        Source/LogicBridge/NativeBridgeClient.h
        Source/LogicBridge/LogicServer.cpp
        Source/LogicBridge/LogicServer.h
        Source/LogicBridge/LogicDiscovery.h
        Source/LogicBridge/BridgeSetup.cpp
        Source/LogicBridge/BridgeSetup.h
        Source/ConsoleMath.h
        Source/ChannelFormats.h
        Source/StandaloneServices.h
        Source/ChannelRegistry.cpp
        Source/ChannelRegistry.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/SettingsPage.cpp
        Source/SettingsPage.h
        Source/UiPreferences.cpp
        Source/UiPreferences.h
        Source/Localisation.cpp
        Source/Localisation.h
        Source/Translations.h
        Source/PluginHost.cpp Source/HostFeatures.cpp Source/GroupPluginLinks.cpp
        Source/PluginHost.h
        Source/ControlLinks.h
        Source/PreSpaceFX.h
        Source/PreSpacePanel.cpp
        Source/LinkControlsUI.cpp
        Source/AtomicSharedPtr.h
        Source/ShutdownTrace.h
        Source/UndoHistory.h
        Source/PluginScanner.cpp
        Source/PluginScanner.h
        Source/WaveShellLoadRecovery.h
        Source/PluginRegistry.h
        Source/PluginCacheLock.h
        Source/PluginCategories.h
        Source/PluginBrowser.cpp
        Source/PluginBrowser.h
        Source/ChannelNavigator.cpp
        Source/ChannelNavigator.h
        Source/HostedEditorContainer.cpp
        Source/HostedEditorContainer.h
        Source/DCCILookAndFeel.cpp
        Source/DCCILookAndFeel.h
)

target_compile_features(DCCI PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(DCCI PUBLIC /utf-8)
endif()

# Bind retained UI build identities to the same content signature used when
# recording the final binaries. Source edits must trigger reconfiguration.
file(GLOB_RECURSE _dcci_identity_inputs CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.mm"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/Integration/*.py" "${CMAKE_CURRENT_SOURCE_DIR}/Integration/*.lua"
    "${CMAKE_CURRENT_SOURCE_DIR}/Assets/*.png" "${CMAKE_CURRENT_SOURCE_DIR}/Assets/*.ico"
    "${CMAKE_CURRENT_SOURCE_DIR}/Assets/*.icns")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_dcci_identity_inputs}
    "${CMAKE_CURRENT_SOURCE_DIR}/Build-DCC-I.command" "${CMAKE_CURRENT_SOURCE_DIR}/vendor/JUCE-9.0.2.tar.gz")
execute_process(COMMAND "${CMAKE_COMMAND}" "-DDCCI_PROJECT_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
    "-DDCCI_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}" -DDCCI_MODE=signature
    -P "${CMAKE_CURRENT_SOURCE_DIR}/Source/VerifyDCCIBuild.cmake"
    RESULT_VARIABLE _dcci_identity_result OUTPUT_VARIABLE _dcci_identity OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT _dcci_identity_result EQUAL 0 OR NOT _dcci_identity MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Could not compute the DCC-I source build identity")
endif()
target_compile_definitions(DCCI PRIVATE DCCI_UI_BUILD_HASH="${_dcci_identity}")

target_compile_definitions(DCCI
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_PLUGINHOST_VST3=1
        DCCI_JUCE_TRACK_INDEX=${DCCI_JUCE_TRACK_INDEX}
)

if(APPLE)
    target_sources(DCCI PRIVATE Source/LogicBridge/LogicDiscovery_mac.cpp)
    # Apple exports the DNS-SD C API through libSystem, which the C++
    # driver already links. A separate -ldns_sd is a non-Apple dependency
    # and is not supplied as a standalone library by the macOS SDK.
    target_compile_definitions(DCCI PUBLIC JUCE_PLUGINHOST_AU=1)
else()
    target_compile_definitions(DCCI PUBLIC JUCE_PLUGINHOST_AU=0)
endif()

option(DCCI_BUILD_TESTS "Build DCCI history and host regression tests" OFF)
if(DCCI_BUILD_TESTS)
    enable_testing()
    add_executable(DCCIWaveShellLoadTests Tests/WaveShellLoadTests.cpp)
    target_include_directories(DCCIWaveShellLoadTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIWaveShellLoadTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIWaveShellLoadTests PRIVATE DCCI)
    add_test(NAME DCCIWaveShellLoadTests COMMAND DCCIWaveShellLoadTests)
    set_tests_properties(DCCIWaveShellLoadTests PROPERTIES TIMEOUT 30)
    if(UNIX AND NOT APPLE)
        set_tests_properties(DCCIWaveShellLoadTests PROPERTIES
            COMMAND_EXPAND_LISTS TRUE)
        # Real VST3 loading is checked separately from the path-policy cases.
        add_test(NAME DCCIWaveShellNativeLoadTests COMMAND DCCIWaveShellLoadTests "$<TARGET_FILE:DCCI_VST3>")
        set_tests_properties(DCCIWaveShellNativeLoadTests PROPERTIES TIMEOUT 30)
    endif()
    add_executable(DCCIPrecisionMeterTests Tests/PrecisionMeterTests.cpp)
    target_include_directories(DCCIPrecisionMeterTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIPrecisionMeterTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIPrecisionMeterTests PRIVATE DCCI)
    if(UNIX AND NOT APPLE)
        target_link_options(DCCIPrecisionMeterTests PRIVATE -rdynamic)
    endif()
    add_test(NAME DCCIPrecisionMeterTests COMMAND DCCIPrecisionMeterTests)
    set_tests_properties(DCCIPrecisionMeterTests PROPERTIES TIMEOUT 60)
    if(UNIX AND NOT APPLE)
        add_executable(DCCIScannerRecoveryTests Tests/ScannerRecoveryTests.cpp)
        target_include_directories(DCCIScannerRecoveryTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
        target_compile_features(DCCIScannerRecoveryTests PRIVATE cxx_std_20)
        target_link_libraries(DCCIScannerRecoveryTests PRIVATE DCCI)
        add_test(NAME DCCIScannerRecoveryTests COMMAND DCCIScannerRecoveryTests)
        set_tests_properties(DCCIScannerRecoveryTests PROPERTIES TIMEOUT 60)
        add_library(DCCIContextShell MODULE Tests/FactoryContextFixture.cpp)
        target_compile_features(DCCIContextShell PRIVATE cxx_std_17)
        target_include_directories(DCCIContextShell PRIVATE "${dcci_juce_source}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
        set_target_properties(DCCIContextShell PROPERTIES PREFIX "" OUTPUT_NAME "WaveShell-Context"
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/WaveShell-Context.vst3/Contents/x86_64-linux")
        find_package(Python3 COMPONENTS Interpreter)
        if(Python3_Interpreter_FOUND)
            add_test(NAME DCCINativeScannerTests COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/RunNativeScannerFixture.py" "$<TARGET_FILE:DCCIScanWorker>"
                "${CMAKE_CURRENT_BINARY_DIR}/WaveShell-Context.vst3" "$<TARGET_FILE:DCCI_VST3>")
            set_tests_properties(DCCINativeScannerTests PROPERTIES TIMEOUT 90)
        endif()
    endif()
    add_executable(DCCIResourceMeterTests Tests/ResourceMeterTests.cpp)
    target_compile_features(DCCIResourceMeterTests PRIVATE cxx_std_20)
    add_test(NAME DCCIResourceMeterTests COMMAND DCCIResourceMeterTests)
    set_tests_properties(DCCIResourceMeterTests PROPERTIES TIMEOUT 30)
    add_executable(DCCILogicProtocolTests Tests/LogicProtocolTests.cpp)
    target_compile_features(DCCILogicProtocolTests PRIVATE cxx_std_20)
    add_test(NAME DCCILogicProtocolTests COMMAND DCCILogicProtocolTests)
    set_tests_properties(DCCILogicProtocolTests PROPERTIES TIMEOUT 30)
    add_executable(DCCINativeBridgeTests Tests/NativeBridgeTests.cpp)
    target_include_directories(DCCINativeBridgeTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCINativeBridgeTests PRIVATE cxx_std_20)
    target_link_libraries(DCCINativeBridgeTests PRIVATE DCCI)
    add_test(NAME DCCINativeBridgeTests COMMAND DCCINativeBridgeTests)
    set_tests_properties(DCCINativeBridgeTests PROPERTIES TIMEOUT 45)
    add_executable(DCCIDeesserRatioTests Tests/DeesserRatioTests.cpp)
    target_compile_features(DCCIDeesserRatioTests PRIVATE cxx_std_20)
    add_test(NAME DCCIDeesserRatioTests COMMAND DCCIDeesserRatioTests)
    set_tests_properties(DCCIDeesserRatioTests PROPERTIES TIMEOUT 30)
    add_executable(DCCIDeesserStateTests Tests/DeesserStateTests.cpp)
    target_include_directories(DCCIDeesserStateTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIDeesserStateTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIDeesserStateTests PRIVATE DCCI)
    add_test(NAME DCCIDeesserStateTests COMMAND DCCIDeesserStateTests)
    set_tests_properties(DCCIDeesserStateTests PROPERTIES TIMEOUT 30)
    add_executable(DCCIGroupPluginTests Tests/GroupPluginTests.cpp)
    target_include_directories(DCCIGroupPluginTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIGroupPluginTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIGroupPluginTests PRIVATE DCCI)
    add_test(NAME DCCIGroupPluginTests COMMAND DCCIGroupPluginTests)
    set_tests_properties(DCCIGroupPluginTests PROPERTIES TIMEOUT 60)

    add_executable(DCCIAutomationTests Tests/AutomationTests.cpp)
    target_include_directories(DCCIAutomationTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIAutomationTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIAutomationTests PRIVATE DCCI)
    add_test(NAME DCCIAutomationTests COMMAND DCCIAutomationTests)
    set_tests_properties(DCCIAutomationTests PROPERTIES TIMEOUT 60)
    add_executable(DCCIUIRefinementTests Tests/UIRefinementTests.cpp)
    target_include_directories(DCCIUIRefinementTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIUIRefinementTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIUIRefinementTests PRIVATE DCCI)
    add_test(NAME DCCIUIRefinementTests COMMAND DCCIUIRefinementTests)
    set_tests_properties(DCCIUIRefinementTests PROPERTIES TIMEOUT 60)
    add_executable(DCCIInterfaceTests Tests/InterfaceTests.cpp)
    target_include_directories(DCCIInterfaceTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIInterfaceTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIInterfaceTests PRIVATE DCCI)
    add_test(NAME DCCIInterfaceTests COMMAND DCCIInterfaceTests)
    set_tests_properties(DCCIInterfaceTests PROPERTIES TIMEOUT 60)
    find_package(Threads REQUIRED)
    add_executable(DCCIPreSpaceQualityTests Tests/PreSpaceQualityTests.cpp)
    target_compile_features(DCCIPreSpaceQualityTests PRIVATE cxx_std_20)
    add_test(NAME DCCIPreSpaceQualityTests COMMAND DCCIPreSpaceQualityTests)
    set_tests_properties(DCCIPreSpaceQualityTests PROPERTIES TIMEOUT 60)

    add_executable(DCCIPreSpaceTests Tests/PreSpaceTests.cpp)
    target_compile_features(DCCIPreSpaceTests PRIVATE cxx_std_20)
    add_test(NAME DCCIPreSpaceTests COMMAND DCCIPreSpaceTests)
    set_tests_properties(DCCIPreSpaceTests PROPERTIES TIMEOUT 30)

    add_executable(DCCIAtomicSharedPtrTests Tests/AtomicSharedPtrTests.cpp)
    target_include_directories(DCCIAtomicSharedPtrTests PRIVATE Source)
    target_compile_features(DCCIAtomicSharedPtrTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIAtomicSharedPtrTests PRIVATE Threads::Threads)
    add_test(NAME DCCIAtomicSharedPtrTests COMMAND DCCIAtomicSharedPtrTests)
    set_tests_properties(DCCIAtomicSharedPtrTests PROPERTIES TIMEOUT 30)
    add_executable(DCCILatencyTests Tests/LatencyTests.cpp)
    target_include_directories(DCCILatencyTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCILatencyTests PRIVATE cxx_std_20)
    target_link_libraries(DCCILatencyTests PRIVATE DCCI)
    add_test(NAME DCCILatencyTests COMMAND DCCILatencyTests)
    set_tests_properties(DCCILatencyTests PROPERTIES TIMEOUT 120)
    add_executable(DCCIChannelOrderTests Tests/ChannelOrderTests.cpp)
    target_include_directories(DCCIChannelOrderTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIChannelOrderTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIChannelOrderTests PRIVATE DCCI)
    add_test(NAME DCCIChannelOrderTests COMMAND DCCIChannelOrderTests)
    set_tests_properties(DCCIChannelOrderTests PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)
    option(DCCI_BUILD_BENCHMARKS "Build optional wrapper/idle-preview cost benchmarks" OFF)
    if(DCCI_BUILD_BENCHMARKS)
        foreach(benchmark WrapperCost PreviewIdleCost)
            add_executable(DCCI${benchmark} Tests/${benchmark}.cpp)
            target_include_directories(DCCI${benchmark} PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
            target_compile_features(DCCI${benchmark} PRIVATE cxx_std_20)
            target_link_libraries(DCCI${benchmark} PRIVATE DCCI)
        endforeach()
    endif()
    add_executable(DCCIRealtimeStateTests Tests/RealtimeStateTests.cpp)
    target_include_directories(DCCIRealtimeStateTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIRealtimeStateTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIRealtimeStateTests PRIVATE DCCI)
    add_test(NAME DCCIRealtimeStateTests COMMAND DCCIRealtimeStateTests)
    set_tests_properties(DCCIRealtimeStateTests PROPERTIES TIMEOUT 30)
    add_executable(DCCIPreviewAudioTests Tests/PreviewAudioTests.cpp)
    target_include_directories(DCCIPreviewAudioTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIPreviewAudioTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIPreviewAudioTests PRIVATE DCCI)
    add_test(NAME DCCIPreviewAudioTests COMMAND DCCIPreviewAudioTests)
    set_tests_properties(DCCIPreviewAudioTests PROPERTIES TIMEOUT 30)

    add_executable(DCCIChannelAdaptationTests Tests/ChannelAdaptationTests.cpp)
    target_include_directories(DCCIChannelAdaptationTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIChannelAdaptationTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIChannelAdaptationTests PRIVATE DCCI)
    add_test(NAME DCCIChannelAdaptationTests COMMAND DCCIChannelAdaptationTests)
    set_tests_properties(DCCIChannelAdaptationTests PROPERTIES TIMEOUT 30)
    add_executable(DCCIMultichannelTests Tests/MultichannelTests.cpp)
    target_include_directories(DCCIMultichannelTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIMultichannelTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIMultichannelTests PRIVATE DCCI)
    add_dependencies(DCCIMultichannelTests DCCI_VST3)
    add_test(NAME DCCIMultichannelTests COMMAND DCCIMultichannelTests $<TARGET_FILE_DIR:DCCI_VST3>/../..)
    set_tests_properties(DCCIMultichannelTests PROPERTIES TIMEOUT 30)
    add_executable(DCCIConsoleTests Tests/ConsoleTests.cpp)
    target_include_directories(DCCIConsoleTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIConsoleTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIConsoleTests PRIVATE DCCI)
    add_test(NAME DCCIConsoleTests COMMAND DCCIConsoleTests)
    set_tests_properties(DCCIConsoleTests PROPERTIES TIMEOUT 30)
    add_executable(DCCIFaderHistoryTests Tests/FaderHistoryTests.cpp)
    target_include_directories(DCCIFaderHistoryTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIFaderHistoryTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIFaderHistoryTests PRIVATE DCCI)
    add_test(NAME DCCIFaderHistoryTests COMMAND DCCIFaderHistoryTests)
    set_tests_properties(DCCIFaderHistoryTests PROPERTIES TIMEOUT 30)
    add_executable(DCCIPluginSettingsTests Tests/PluginSettingsTests.cpp)
    target_include_directories(DCCIPluginSettingsTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIPluginSettingsTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIPluginSettingsTests PRIVATE DCCI)
    add_test(NAME DCCIPluginSettingsAPITests COMMAND DCCIPluginSettingsTests --headless)
    set_tests_properties(DCCIPluginSettingsAPITests PROPERTIES TIMEOUT 30)
    add_test(NAME DCCIPluginSettingsTests COMMAND DCCIPluginSettingsTests)
    set_tests_properties(DCCIPluginSettingsTests PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)
    if(UNIX AND NOT APPLE)
        add_executable(DCCILoadProbeTests Source/MacPluginLoadProbe.cpp)
        target_compile_features(DCCILoadProbeTests PRIVATE cxx_std_17)
        target_link_libraries(DCCILoadProbeTests PRIVATE ${CMAKE_DL_LIBS})
        add_dependencies(DCCILoadProbeTests DCCI_VST3)
        add_test(NAME DCCILoadProbeTests COMMAND DCCILoadProbeTests --vst3 $<TARGET_FILE:DCCI_VST3>)
        set_tests_properties(DCCILoadProbeTests PROPERTIES TIMEOUT 20
            ENVIRONMENT "DCCI_TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/load-probe-test-files")
    endif()
    add_executable(DCCIConsoleLinkTests Tests/ConsoleLinkTests.cpp)
    target_include_directories(DCCIConsoleLinkTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIConsoleLinkTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIConsoleLinkTests PRIVATE DCCI)
    add_test(NAME DCCIConsoleLinkTests COMMAND DCCIConsoleLinkTests)
    set_tests_properties(DCCIConsoleLinkTests PROPERTIES TIMEOUT 30)
    add_executable(DCCIBridgeTests Tests/ReaperBridgeMock.cpp Source/ReaperBridge.cpp)
    target_compile_features(DCCIBridgeTests PRIVATE cxx_std_17)
    target_compile_definitions(DCCIBridgeTests PRIVATE DCCI_TEST_FILES=1)
    add_test(NAME DCCIBridgeTests COMMAND DCCIBridgeTests)
    if(UNIX AND NOT APPLE)
        # Exercise the Mac POSIX backend with the same bridge/mixer fixture.
        add_executable(DCCIBridgePosixTests Tests/ReaperBridgeMock.cpp Source/ReaperBridge.cpp)
        target_compile_features(DCCIBridgePosixTests PRIVATE cxx_std_17)
        target_compile_definitions(DCCIBridgePosixTests PRIVATE DCCI_TEST_FILES=1 DCCI_TEST_POSIX_RUNTIME_FILES=1)
        add_test(NAME DCCIBridgePosixTests COMMAND DCCIBridgePosixTests)
    endif()
    target_compile_definitions(DCCI PUBLIC DCCI_TEST_FILES=1)
    add_executable(DCCIHistoryTests Tests/UndoHistoryTests.cpp)
    target_compile_features(DCCIHistoryTests PRIVATE cxx_std_20)
    add_test(NAME DCCIHistoryTests COMMAND DCCIHistoryTests)

    target_compile_definitions(DCCI PUBLIC JUCE_MODAL_LOOPS_PERMITTED=1)
    add_executable(DCCIHostTests Tests/PluginHostUndoTests.cpp)
    # Use the plugin's shared code and JUCE configuration once. A second
    # juce_add_console_app would compile JUCE again with conflicting settings.
    target_include_directories(DCCIHostTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIHostTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIHostTests PRIVATE DCCI)
    add_test(NAME DCCIHostTests COMMAND DCCIHostTests)
    set_tests_properties(DCCIHostTests PROPERTIES TIMEOUT 60)

    add_library(DCCIUnloadModule MODULE Tests/PluginHostUnloadModule.cpp)
    target_include_directories(DCCIUnloadModule PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIUnloadModule PRIVATE cxx_std_20)
    target_link_libraries(DCCIUnloadModule PRIVATE DCCI)
    add_executable(DCCIUnloadModuleTests Tests/PluginHostUnloadModuleTests.cpp)
    target_include_directories(DCCIUnloadModuleTests PRIVATE $<TARGET_PROPERTY:DCCI,INCLUDE_DIRECTORIES>)
    target_compile_features(DCCIUnloadModuleTests PRIVATE cxx_std_20)
    target_link_libraries(DCCIUnloadModuleTests PRIVATE DCCI)
    add_dependencies(DCCIUnloadModuleTests DCCIUnloadModule)
    add_test(NAME DCCIUnloadModuleTests COMMAND DCCIUnloadModuleTests $<TARGET_FILE:DCCIUnloadModule>)
    set_tests_properties(DCCIUnloadModuleTests PROPERTIES TIMEOUT 15)

    option(DCCI_SANITIZE_TESTS "Instrument host ownership and history tests with address/undefined sanitizers" OFF)
    if(DCCI_SANITIZE_TESTS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        set_source_files_properties(
            Source/PluginHost.cpp Source/HostFeatures.cpp Source/GroupPluginLinks.cpp Source/PluginEditor.cpp Source/HostedEditorContainer.cpp Source/PluginBrowser.cpp
            Tests/PluginHostUndoTests.cpp Tests/UndoHistoryTests.cpp
            Tests/PluginHostUnloadModule.cpp Tests/PluginHostUnloadModuleTests.cpp
            PROPERTIES COMPILE_OPTIONS "-fsanitize=address,undefined;-fno-omit-frame-pointer")
        target_link_options(DCCI PUBLIC -fsanitize=address,undefined)
        target_link_options(DCCIHistoryTests PRIVATE -fsanitize=address,undefined)
    endif()
endif()

target_link_libraries(DCCI
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

juce_add_console_app(DCCIScanWorker
    BUNDLE_ID "audio.poise.dcci.scanner"
    COMPANY_NAME "Poise Audio"
    PRODUCT_NAME "DCCIScanWorker"
)
target_include_directories(DCCIScanWorker BEFORE PRIVATE "${DCCI_VST3_OVERLAY}")
juce_generate_juce_header(DCCIScanWorker)
target_sources(DCCIScanWorker PRIVATE Source/PluginScanWorker.cpp)
target_compile_features(DCCIScanWorker PRIVATE cxx_std_20)
target_compile_definitions(DCCIScanWorker PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
)
if(APPLE)
    target_compile_definitions(DCCIScanWorker PRIVATE JUCE_PLUGINHOST_AU=1)
else()
    target_compile_definitions(DCCIScanWorker PRIVATE JUCE_PLUGINHOST_AU=0)
endif()
target_link_libraries(DCCIScanWorker PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# REAPER loads this optional extension from its UserPlugins folder. A read-only
# identity parameter pairs AU/VST3 instances with non-persistent runtime records.
if(APPLE OR WIN32 OR UNIX)
    add_library(DCCIReaperBridge SHARED Source/ReaperBridge.cpp)
    target_compile_features(DCCIReaperBridge PRIVATE cxx_std_17)
    if(APPLE)
    set_target_properties(DCCIReaperBridge PROPERTIES
        PREFIX "reaper_"
        OUTPUT_NAME "dcci"
        SUFFIX ".dylib"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/DCCIReaperBridge_artefacts/Release"
        LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/DCCIReaperBridge_artefacts/Release")
    elseif(WIN32)
        set_target_properties(DCCIReaperBridge PROPERTIES PREFIX "reaper_" OUTPUT_NAME "dcci")
    else()
        set_target_properties(DCCIReaperBridge PROPERTIES PREFIX "reaper_" OUTPUT_NAME "dcci" SUFFIX ".so")
    endif()
endif()
