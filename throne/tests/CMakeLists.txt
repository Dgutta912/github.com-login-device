cmake_minimum_required(VERSION 3.22)
project(THTest VERSION 1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_definitions(JUCE_USE_XRANDR=0)
# Reuse the JUCE 8.0.4 checkout already on this machine (the same tree
# the family harness uses) - no download needed for the local proof.
add_subdirectory(/home/hatch/workspace/gutta-element-plugin/build/_deps/juce-src juce)
juce_add_console_app(THTest PRODUCT_NAME "THTest")
target_sources(THTest PRIVATE
    main.cpp
    /home/hatch/workspace/throne-plugin/Source/PluginProcessor.cpp
    /home/hatch/workspace/throne-plugin/Source/PluginEditor.cpp)
target_include_directories(THTest PRIVATE /home/hatch/workspace/throne-plugin/Source)
target_compile_definitions(THTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_XRANDR=0)
target_compile_options(THTest PRIVATE -include /home/hatch/workspace/throne-plugin/tests/test_defines.h -Wno-unused-parameter)
target_link_libraries(THTest PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_recommended_config_flags)
