cmake_minimum_required(VERSION 3.22)
project(GuttaGoldenEars VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS" FORCE)

include(FetchContent)
FetchContent_Declare(
    JUCE
    URL https://github.com/juce-framework/JUCE/releases/download/8.0.4/JUCE-8.0.4.zip
    URL_HASH SHA256=06fcb69141fe359861099e3a1973a6fff1f3ecf63c40a81a41b8f641d59d298a
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(GuttaGoldenEars
    VERSION 1.0.0
    COMPANY_NAME "DGUTTA912"
    BUNDLE_ID "com.dgutta912.goldenears"
    PLUGIN_MANUFACTURER_CODE Dgt9
    PLUGIN_CODE Dgg1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "Gutta Golden Ears"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
)

target_sources(GuttaGoldenEars PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_compile_definitions(GuttaGoldenEars PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(GuttaGoldenEars PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
)
