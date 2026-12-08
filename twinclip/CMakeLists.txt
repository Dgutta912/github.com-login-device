cmake_minimum_required(VERSION 3.22)

# Universal binary: build for Apple Silicon AND Intel so the plugin loads
# on any Mac (GitHub's macOS runners are Apple Silicon only by default).
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
endif()

project(DGUTTA_TwinClip VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE (fetched automatically on first configure)
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(
    juce
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip
)
FetchContent_MakeAvailable(juce)

# ---------------------------------------------------------------------------
# Plugin target: VST3 + AU + Standalone from the same code.
# AU code Dgt2 (Pocket is Dgp1, Throne is Dgt1 - no collision),
# manufacturer Dgt9, bundle com.dgutta912.twinclip.
# ---------------------------------------------------------------------------
juce_add_plugin(DGUTTA_TwinClip
    PRODUCT_NAME            "Gutta Twin Clip"
    COMPANY_NAME            "DGUTTA912"
    BUNDLE_ID               com.dgutta912.twinclip
    PLUGIN_MANUFACTURER_CODE Dgt9
    PLUGIN_CODE             Dgt2
    FORMATS                 VST3 AU Standalone
    VST3_CATEGORIES         Fx Dynamics
    AU_MAIN_TYPE            kAudioUnitType_Effect
    IS_SYNTH                FALSE
    NEEDS_MIDI_INPUT        FALSE
    NEEDS_MIDI_OUTPUT       FALSE
    IS_MIDI_EFFECT          FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
)

target_sources(DGUTTA_TwinClip
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/FaceData.h
)

target_compile_definitions(DGUTTA_TwinClip
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(DGUTTA_TwinClip
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
