cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS" FORCE)
project(GuttaProMic VERSION 1.0.10)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(GuttaProMic
    VERSION 1.0.10 COMPANY_NAME "DGUTTA912" BUNDLE_ID "com.dgutta912.guttapromic"
    PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gpm1
    FORMATS VST3 AU
    PRODUCT_NAME "GUTTA PRO MIC"
    VST3_CATEGORIES Fx Dynamics EQ
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect AU_SANDBOX_SAFE TRUE)
juce_generate_juce_header(GuttaProMic)
# Gutta's exact face art, embedded byte-for-byte (no re-encode).
juce_add_binary_data(GuttaProMicFaceData SOURCES Source/FaceArt.jpg)
target_sources(GuttaProMic PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(GuttaProMic PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0 _USE_MATH_DEFINES)
target_link_libraries(GuttaProMic PRIVATE juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags GuttaProMicFaceData)
if(APPLE)
    add_custom_target(GuttaProMicPkg ALL
        DEPENDS GuttaProMic_AU GuttaProMic_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}/GuttaProMic_artefacts/$<CONFIG>"
                "${PROJECT_VERSION}"
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
        COMMENT "Building GUTTA PRO MIC Installer.pkg"
        VERBATIM)
endif()
