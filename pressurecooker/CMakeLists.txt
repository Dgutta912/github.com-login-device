cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS" FORCE)
project(GuttaPressureCooker VERSION 1.0.17)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(GuttaPressureCooker
    VERSION 1.0.17 COMPANY_NAME "DGUTTA912" BUNDLE_ID "com.dgutta912.guttadapressurecooker"
    PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gdp1
    FORMATS VST3 AU
    PRODUCT_NAME "GUTTA DA PRESSURE COOKER"
    VST3_CATEGORIES Fx Dynamics
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect AU_SANDBOX_SAFE TRUE)
target_sources(GuttaPressureCooker PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
# Gutta's exact face art, embedded byte-for-byte (no re-encode).
juce_add_binary_data(GuttaPressureCookerFaceData SOURCES Source/FaceArt.jpg)
target_compile_definitions(GuttaPressureCooker PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(GuttaPressureCooker PRIVATE juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags GuttaPressureCookerFaceData)
if(APPLE)
    add_custom_target(GuttaPressureCookerPkg ALL
        DEPENDS GuttaPressureCooker_AU GuttaPressureCooker_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}/GuttaPressureCooker_artefacts/$<CONFIG>"
                "${PROJECT_VERSION}"
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
        COMMENT "Building GUTTA DA PRESSURE COOKER Installer.pkg"
        VERBATIM)
endif()
option(PRESSURE_HARNESS "local test harness" OFF)
if(PRESSURE_HARNESS)
    juce_add_console_app(PressureHarness PRODUCT_NAME "PressureHarness")
    target_sources(PressureHarness PRIVATE harness.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(PressureHarness PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="GUTTA DA PRESSURE COOKER")
    target_link_libraries(PressureHarness PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags GuttaPressureCookerFaceData)
endif()
