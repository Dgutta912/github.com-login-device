cmake_minimum_required(VERSION 3.22)
project(GuttaMixtape VERSION 1.0.4)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS" FORCE)

include(FetchContent)
FetchContent_Declare(
    JUCE
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(GuttaMixtape
    VERSION 1.0.4
    COMPANY_NAME "DGUTTA912"
    BUNDLE_ID "com.dgutta912.heatclip"
    PLUGIN_MANUFACTURER_CODE Dgt9
    PLUGIN_CODE Ghc1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "GUTTA MIXTAPE"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    AU_SANDBOX_SAFE TRUE
)

target_sources(GuttaMixtape PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

# Bench face 2026-12-19: Gutta's exact artwork, embedded
# byte-for-byte. The only image in the build.
juce_add_binary_data(GuttaMixtapeFaceData
    SOURCES artwork/gutta-mixtape-face.jpg
)

target_compile_definitions(GuttaMixtape PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(GuttaMixtape PRIVATE
    GuttaMixtapeFaceData
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
)

# v1.0.4 one-box packaging inside the build, so the existing
# Mac/Windows workflows ship installers with no workflow edit.
if(APPLE)
    add_custom_target(GuttaMixtapePackage ALL
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/dist"
        DEPENDS GuttaMixtape_AU GuttaMixtape_VST3
        COMMENT "Packaging GUTTA MIXTAPE v1.0.4 Mac installer"
        VERBATIM)
elseif(WIN32)
    add_custom_target(GuttaMixtapePackage ALL
        COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                -File "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-windows-setup.ps1"
                -BuildDir "${CMAKE_CURRENT_BINARY_DIR}"
                -SourceDir "${CMAKE_CURRENT_SOURCE_DIR}"
        DEPENDS GuttaMixtape_VST3
        COMMENT "Packaging GUTTA MIXTAPE v1.0.4 Windows Setup"
        VERBATIM)
endif()
