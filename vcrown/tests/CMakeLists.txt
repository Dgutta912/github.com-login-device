cmake_minimum_required(VERSION 3.22)
project(VCrownTests VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_subdirectory(/home/hatch/workspace/gutta-element-plugin/build/_deps/juce-src juce)
juce_add_console_app(VCrownTests PRODUCT_NAME "VCrownTests")
target_sources(VCrownTests PRIVATE main.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/PluginProcessor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/PluginEditor.cpp)
target_include_directories(VCrownTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../Source ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(VCrownTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0)
target_compile_options(VCrownTests PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/test_defines.h)
target_link_libraries(VCrownTests PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp juce::juce_gui_basics juce::juce_gui_extra juce::juce_recommended_config_flags)

