# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Connect functions only. Picture exact, pictured pixels only move.
cmake_minimum_required(VERSION 3.22)
project(MasterAI VERSION 3.5.0)
set(CMAKE_CXX_STANDARD 17)
if(APPLE)
 set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(MasterAI PRODUCT_NAME "MASTER AI" COMPANY_NAME "DGUTTA912"
 PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Mai1 FORMATS VST3
 BUNDLE_ID com.dgutta912.masterai IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
 VST3_CATEGORIES Fx HARDENED_RUNTIME_ENABLED TRUE IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
juce_add_binary_data(MasterAIFace SOURCES assets/face.jpg)
target_sources(MasterAI PRIVATE source/PluginProcessor.cpp source/PluginEditor.cpp)
target_compile_definitions(MasterAI PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(MasterAI PRIVATE MasterAIFace juce::juce_audio_utils
 PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
add_executable(master_ai_tests tests/test_master.cpp)
target_link_libraries(master_ai_tests PRIVATE MasterAIFace juce::juce_audio_utils MasterAI)
# DO NOT TOUCH
