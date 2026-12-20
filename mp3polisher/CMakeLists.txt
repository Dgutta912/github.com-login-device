cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS" FORCE)
project(GuttaMp3Polisher VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(GuttaMp3Polisher
    VERSION 1.0.0 COMPANY_NAME "DGUTTA912" BUNDLE_ID "com.dgutta912.guttamp3polisher"
    PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gmp3
    FORMATS VST3 AU
    PRODUCT_NAME "GUTTA MP3 POLISHER"
    VST3_CATEGORIES Fx Dynamics EQ
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect AU_SANDBOX_SAFE TRUE)
juce_add_binary_data(GuttaMp3PolisherFace SOURCES Resources/face-canonical-gutta.jpg)
juce_generate_juce_header(GuttaMp3Polisher)
target_sources(GuttaMp3Polisher PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(GuttaMp3Polisher PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(GuttaMp3Polisher PRIVATE GuttaMp3PolisherFace juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

if(APPLE)
    add_custom_target(GuttaMp3PolisherPkg ALL
        DEPENDS GuttaMp3Polisher_AU GuttaMp3Polisher_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}/GuttaMp3Polisher_artefacts/$<CONFIG>"
                "${PROJECT_VERSION}"
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
        COMMENT "Building GUTTA MP3 POLISHER Installer.pkg"
        VERBATIM)
endif()

