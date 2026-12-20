cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS" FORCE)
project(GuttaBpmKeyFinder VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(GuttaBpmKeyFinder
    VERSION 1.0.0 COMPANY_NAME "DGUTTA912" BUNDLE_ID "com.dgutta912.guttabpmkeyfinder"
    PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gbk1
    FORMATS VST3 AU
    PRODUCT_NAME "GUTTA BPM KEY FINDER"
    VST3_CATEGORIES Fx Analyzer
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect AU_SANDBOX_SAFE TRUE)
juce_add_binary_data(GuttaBpmKeyFinderFace SOURCES Resources/face-canonical-gutta.jpg)
juce_generate_juce_header(GuttaBpmKeyFinder)
target_sources(GuttaBpmKeyFinder PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(GuttaBpmKeyFinder PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(GuttaBpmKeyFinder PRIVATE GuttaBpmKeyFinderFace juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# One-box packaging inside the build (Mac pkg AU+VST3, Windows Setup VST3).
if(APPLE)
    add_custom_target(GuttaBpmKeyFinderPackage ALL
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/dist"
        DEPENDS GuttaBpmKeyFinder_AU GuttaBpmKeyFinder_VST3
        COMMENT "Packaging GUTTA BPM KEY FINDER Mac installer" VERBATIM)
elseif(WIN32)
    add_custom_target(GuttaBpmKeyFinderPackage ALL
        COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                -File "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-windows-setup.ps1"
                -BuildDir "${CMAKE_CURRENT_BINARY_DIR}"
                -SourceDir "${CMAKE_CURRENT_SOURCE_DIR}"
        DEPENDS GuttaBpmKeyFinder_VST3
        COMMENT "Packaging GUTTA BPM KEY FINDER Windows Setup" VERBATIM)
endif()
