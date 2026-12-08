cmake_minimum_required(VERSION 3.22)
project(FitTest VERSION 1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_definitions(JUCE_USE_XRANDR=0)
# Reuse the JUCE 8.0.4 checkout already on this machine - no download.
add_subdirectory(/home/hatch/workspace/gutta-element-plugin/build/_deps/juce-src juce)
juce_add_console_app(FitTest PRODUCT_NAME "FitTest")
target_sources(FitTest PRIVATE
    main.cpp
    /home/hatch/workspace/fit-plugin/Source/PluginProcessor.cpp
    /home/hatch/workspace/fit-plugin/Source/PluginEditor.cpp)
target_include_directories(FitTest PRIVATE /home/hatch/workspace/fit-plugin/Source)
target_compile_definitions(FitTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0)
target_compile_options(FitTest PRIVATE -include /home/hatch/workspace/fit-plugin/tests/test_defines.h -Wno-unused-parameter)
target_link_libraries(FitTest PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_recommended_config_flags)
