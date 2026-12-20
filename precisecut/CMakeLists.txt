cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS" FORCE)
project(GuttaPreciseCut VERSION 1.0.25)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(GuttaPreciseCut
    VERSION 1.0.25 COMPANY_NAME "DGUTTA912" BUNDLE_ID "com.dgutta912.guttaprecisecut"
    PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gpc1
    FORMATS VST3 AU
    PRODUCT_NAME "GUTTA PRECISE CUT"
    VST3_CATEGORIES Fx EQ
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect AU_SANDBOX_SAFE TRUE)
# Gutta's exact face art, byte-for-byte (1280x800, sha256
# 94cfbe2bd8f0a216b7425d68859a5a22ca6d8c7c773974d1f72555a18fe587ff).
juce_add_binary_data(GuttaPreciseFaceData HEADER_NAME FaceArtData.h
    NAMESPACE BinaryData SOURCES Assets/FaceArt.jpg)
target_sources(GuttaPreciseCut PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(GuttaPreciseCut PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(GuttaPreciseCut PRIVATE GuttaPreciseFaceData juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
if(APPLE)
    add_custom_target(GuttaPreciseCutPkg ALL
        DEPENDS GuttaPreciseCut_AU GuttaPreciseCut_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}/GuttaPreciseCut_artefacts/$<CONFIG>"
                "${PROJECT_VERSION}"
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
        COMMENT "Building GUTTA PRECISE CUT owner Installer pkg"
        VERBATIM)
endif()
option(PRECISECUT_HARNESS "local test harness" OFF)
if(PRECISECUT_HARNESS)
    juce_add_console_app(PreciseCutHarness PRODUCT_NAME "PreciseCutHarness")
    target_sources(PreciseCutHarness PRIVATE harness.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(PreciseCutHarness PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="GUTTA PRECISE CUT" JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PreciseCutHarness PRIVATE GuttaPreciseFaceData juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
endif()
