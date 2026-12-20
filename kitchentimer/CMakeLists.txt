cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS" FORCE)
project(GuttaKitchenTimer VERSION 1.0.7)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(GuttaKitchenTimer
    VERSION 1.0.7 COMPANY_NAME "DGUTTA912" BUNDLE_ID "com.dgutta912.guttakitchentimer"
    PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gkt1
    FORMATS VST3 AU
    PRODUCT_NAME "GUTTA KITCHEN TIMER"
    VST3_CATEGORIES Fx Reverb Delay
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect AU_SANDBOX_SAFE TRUE)
juce_add_binary_data(GuttaKitchenTimerFaceData SOURCES Source/FaceArt.jpg)
target_sources(GuttaKitchenTimer PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(GuttaKitchenTimer PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(GuttaKitchenTimer PRIVATE juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags GuttaKitchenTimerFaceData)
if(APPLE)
    add_custom_target(GuttaKitchenTimerPkg ALL
        DEPENDS GuttaKitchenTimer_AU GuttaKitchenTimer_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}/GuttaKitchenTimer_artefacts/$<CONFIG>"
                "${PROJECT_VERSION}"
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
        COMMENT "Building GUTTA KITCHEN TIMER Installer.pkg"
        VERBATIM)
endif()
option(TIMER_HARNESS "local test harness" OFF)
if(TIMER_HARNESS)
    juce_add_console_app(TimerHarness PRODUCT_NAME "TimerHarness")
    target_sources(TimerHarness PRIVATE harness.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(TimerHarness PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="GUTTA KITCHEN TIMER")
    target_link_libraries(TimerHarness PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags GuttaKitchenTimerFaceData)
endif()
