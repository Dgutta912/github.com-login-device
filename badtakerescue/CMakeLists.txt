cmake_minimum_required(VERSION 3.22)
project(GuttaBadTakeRescue VERSION 1.0.26)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS" FORCE)
include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(GuttaBadTakeRescue
    VERSION 1.0.26 COMPANY_NAME "DGUTTA912" BUNDLE_ID "com.dgutta912.badtakerescue"
    PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gbr1
    FORMATS VST3 AU
    PRODUCT_NAME "GUTTA BAD TAKE RESCUE"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD TRUE
    AU_MAIN_TYPE kAudioUnitType_Effect AU_SANDBOX_SAFE TRUE)
target_sources(GuttaBadTakeRescue PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(GuttaBadTakeRescue PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
    DGUTTA_OWNER_UNLOCKED=1) # Gutta's own copy only; remove for locked builds
target_link_libraries(GuttaBadTakeRescue PRIVATE juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
# Real macOS .pkg installer, same law as FINAL BOSS v3.3.4.
if(APPLE)
    add_custom_target(GuttaBadTakeRescuePkg ALL
        DEPENDS GuttaBadTakeRescue_AU GuttaBadTakeRescue_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}/GuttaBadTakeRescue_artefacts/$<CONFIG>"
                "${PROJECT_VERSION}"
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
        COMMENT "Building GUTTA BAD TAKE RESCUE Installer.pkg"
        VERBATIM)
endif()

# v1.0.26 2026-12-14: MUTE BEAT / MUTE WORDS side buttons only
# (monitor solo after LEARN; DSP/knobs/LEARN untouched from v1.0.11)
