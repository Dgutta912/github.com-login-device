cmake_minimum_required(VERSION 3.22)
project(GuttaSlicer VERSION 1.0.1)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal" FORCE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS" FORCE)
endif()
include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)
if(APPLE)
  set(FMTS VST3 AU)
else()
  set(FMTS VST3)
endif()
juce_add_plugin(GuttaSlicer
    VERSION 1.0.1 COMPANY_NAME "DGUTTA912" BUNDLE_ID "com.dgutta912.guttaslicer"
    PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gsl1
    FORMATS ${FMTS}
    PRODUCT_NAME "GUTTA SLICER"
    VST3_CATEGORIES Fx
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD TRUE
    AU_MAIN_TYPE kAudioUnitType_Effect AU_SANDBOX_SAFE TRUE)
target_sources(GuttaSlicer PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(GuttaSlicer PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(GuttaSlicer PRIVATE juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
if(APPLE)
    add_custom_target(GuttaSlicerPkg ALL
        DEPENDS GuttaSlicer_AU GuttaSlicer_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}/GuttaSlicer_artefacts/$<CONFIG>"
                "${PROJECT_VERSION}" "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
        COMMENT "Building GUTTA SLICER Installer.pkg" VERBATIM)
endif()
option(SLICER_HARNESS "local test harness" OFF)
if(SLICER_HARNESS)
    juce_add_console_app(SlicerHarness PRODUCT_NAME "SlicerHarness")
    target_sources(SlicerHarness PRIVATE harness.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(SlicerHarness PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="GUTTA SLICER")
    target_link_libraries(SlicerHarness PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
endif()
