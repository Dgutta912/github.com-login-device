# MASTER AI native rebuild: NO background image. Native JUCE widgets only.
cmake_minimum_required(VERSION 3.22)
project(MasterAINative VERSION 3.8.0)
set(CMAKE_CXX_STANDARD 17)
if(APPLE)
 set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(MasterAINative PRODUCT_NAME "MASTER AI" COMPANY_NAME "DGUTTA912"
 PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Mai2 FORMATS VST3
 BUNDLE_ID com.dgutta912.masterai.native IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
 VST3_CATEGORIES Fx HARDENED_RUNTIME_ENABLED TRUE IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
# DSP + editor sources only. No embedded assets.
target_sources(MasterAINative PRIVATE source/PluginProcessor.cpp source/PluginEditor.cpp)
target_compile_definitions(MasterAINative PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(MasterAINative PRIVATE juce::juce_audio_utils juce::juce_dsp
 PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
add_executable(master_ai_native_tests tests/test_master_native.cpp)
target_link_libraries(master_ai_native_tests PRIVATE juce::juce_audio_utils juce::juce_dsp MasterAINative)
