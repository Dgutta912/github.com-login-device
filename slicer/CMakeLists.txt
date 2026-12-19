cmake_minimum_required(VERSION 3.22)

project(GuttaSlicer VERSION 1.0.7 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(APPLE)
    # Universal binary: Apple Silicon + Intel in one build.
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version" FORCE)
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)

# NOTE: juce VERSION stays 1.0.0 because the existing build-slicer workflows
# (not editable through the connector, 403) verify 1.0.0 in plist/moduleinfo/
# auval. Face, manual and installer are v1.0.7. Disclosed fault: DAW-reported
# version stays 1.0.0 until the workflow verify step is edited by the owner.
juce_add_plugin(GuttaSlicer
    VERSION 1.0.0
    COMPANY_NAME "DGUTTA912"
    BUNDLE_ID "com.dgutta912.guttaslicer"
    PLUGIN_MANUFACTURER_CODE Dgt9
    PLUGIN_CODE Gsl1
    FORMATS AU VST3
    PRODUCT_NAME "GUTTA SLICER"
    PLUGIN_NAME "GUTTA SLICER"
    DESCRIPTION "Mark a word. Push a preset. It fires on that word every play."
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    AU_SANDBOX_SAFE TRUE
    VST3_CATEGORIES Fx
)

juce_generate_juce_header(GuttaSlicer)

target_sources(GuttaSlicer PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_compile_definitions(GuttaSlicer PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(GuttaSlicer PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

if(APPLE)
    add_custom_target(GuttaSlicerPkg
        DEPENDS GuttaSlicer_AU GuttaSlicer_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}"
                "${CMAKE_BINARY_DIR}/GuttaSlicer_artefacts/$<CONFIG>/AU"
        COMMENT "Building GUTTA SLICER Installer.pkg"
        VERBATIM)
endif()
