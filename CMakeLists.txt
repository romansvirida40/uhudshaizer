cmake_minimum_required(VERSION 3.22)

project(UHUDSHAIZER VERSION 1.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")

# ---------------------------------------------------------------------------
# JUCE: either a local checkout (-DJUCE_DIR=/path/to/JUCE) or downloaded automatically.
# ---------------------------------------------------------------------------
set(JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (optional)")

if(JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${JUCE_DIR}" JUCE)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------------------
# Plugin formats
# ---------------------------------------------------------------------------
set(UHUD_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND UHUD_FORMATS AU)
endif()

option(UHUD_COPY_AFTER_BUILD "Copy plugin to the system plugin folder after build" OFF)

juce_add_plugin(Uhudshaizer
    PRODUCT_NAME "Uhudshaizer Pro"
    COMPANY_NAME "Uhudshaizer Audio"
    COMPANY_WEBSITE "https://uhudshaizer.local"
    BUNDLE_ID "com.uhudshaizer.pro"
    PLUGIN_MANUFACTURER_CODE Uhud
    PLUGIN_CODE UhPq
    FORMATS ${UHUD_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE          # MIDI Learn
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${UHUD_COPY_AFTER_BUILD}
    VST3_CATEGORIES Fx EQ
    AU_MAIN_TYPE kAudioUnitType_Effect
    DESCRIPTION "Uhudshaizer Pro - parametric / dynamic EQ with Rage Mode")

juce_generate_juce_header(Uhudshaizer)

juce_add_binary_data(UhudshaizerAssets SOURCES
    Resources/rage_level1.jpg
    Resources/rage_level2.jpg
    Resources/rage_level3.jpg)

target_sources(Uhudshaizer PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Parameters.cpp
    Source/dsp/FilterMath.cpp
    Source/dsp/EQEngine.cpp
    Source/dsp/LinearPhaseEQ.cpp
    Source/dsp/SpectralDynamics.cpp
    Source/dsp/RageEngine.cpp
    Source/dsp/Analyzer.cpp
    Source/core/PresetManager.cpp
    Source/core/InstanceRegistry.cpp
    Source/core/CurveFitter.cpp
    Source/core/EQMatch.cpp
    Source/core/Assist.cpp
    Source/core/Detect.cpp
    Source/core/ArtistPresets.cpp
    Source/core/MidiLearn.cpp
    Source/gui/LookAndFeel.cpp
    Source/gui/TopBar.cpp
    Source/gui/EQGraph.cpp
    Source/gui/BandPanel.cpp
    Source/gui/FloatingBandPanel.cpp
    Source/gui/BottomBar.cpp
    Source/gui/RageVisuals.cpp
    Source/gui/SidePanels.cpp)

target_include_directories(Uhudshaizer PRIVATE Source)

if(MSVC)
    target_compile_options(Uhudshaizer PRIVATE /utf-8)   # Cyrillic string literals
endif()

target_compile_definitions(Uhudshaizer PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0)

target_link_libraries(Uhudshaizer
    PRIVATE
        UhudshaizerAssets
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Optional test host: loads the built VST3 and verifies DSP / state / GUI.
# ---------------------------------------------------------------------------
option(UHUD_BUILD_TESTS "Build the plugin test host" OFF)
if(UHUD_BUILD_TESTS)
    juce_add_console_app(UhudshaizerTests PRODUCT_NAME "UhudshaizerTests")
    juce_generate_juce_header(UhudshaizerTests)
    get_target_property(UHUD_PLUGIN_SOURCES Uhudshaizer SOURCES)
    list(FILTER UHUD_PLUGIN_SOURCES INCLUDE REGEX "Source/.*\\.cpp$")
    target_sources(UhudshaizerTests PRIVATE Tests/PluginTests.cpp ${UHUD_PLUGIN_SOURCES})
    target_include_directories(UhudshaizerTests PRIVATE Source)
    target_compile_definitions(UhudshaizerTests PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_MODAL_LOOPS_PERMITTED=1
        UHUD_PROFILE=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        UHUD_VST3_PATH="${CMAKE_BINARY_DIR}/Uhudshaizer_artefacts/$<CONFIG>/VST3/Uhudshaizer Pro.vst3")
    target_link_libraries(UhudshaizerTests PRIVATE
        UhudshaizerAssets
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_dependencies(UhudshaizerTests Uhudshaizer_VST3)
endif()
