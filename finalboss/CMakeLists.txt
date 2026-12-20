cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS" FORCE)
project(GuttaFinalBoss VERSION 3.3.32)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(GuttaFinalBoss
    VERSION 3.3.32 COMPANY_NAME "DGUTTA912" BUNDLE_ID "com.dgutta912.finalboss"
    PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gfb1
    FORMATS VST3 AU Standalone PRODUCT_NAME "GUTTA FINAL BOSS"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect AU_SANDBOX_SAFE TRUE)
juce_add_binary_data(GuttaFinalBossFaceData SOURCES Source/FaceArt.jpg)
target_sources(GuttaFinalBoss PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(GuttaFinalBoss PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(GuttaFinalBoss PRIVATE juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags GuttaFinalBossFaceData)
# Real macOS .pkg installer (double-clicks in Installer app).
# .command delivery failed on Gutta's Mac 2026-12-13 — never again.
# Pkg lands in the AU artefacts folder; CI stages ONLY that one
# .pkg (+ manual) as the Mac artifact - no loose AU/VST3 upload.
if(APPLE)
    add_custom_target(GuttaFinalBossPkg ALL
        DEPENDS GuttaFinalBoss_AU GuttaFinalBoss_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}/GuttaFinalBoss_artefacts/$<CONFIG>"
                "${PROJECT_VERSION}"
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
        COMMENT "Building GUTTA FINAL BOSS Installer.pkg"
        VERBATIM)
endif()
