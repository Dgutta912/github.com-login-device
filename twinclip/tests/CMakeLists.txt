cmake_minimum_required(VERSION 3.22)
project(TCTest VERSION 1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_definitions(JUCE_USE_XRANDR=0)
# Reuse the JUCE 8.0.4 checkout already on this machine - no download.
add_subdirectory(/home/hatch/workspace/gutta-element-plugin/build/_deps/juce-src juce)
juce_add_console_app(TCTest PRODUCT_NAME "TCTest")
target_sources(TCTest PRIVATE
    main.cpp
    /home/hatch/workspace/twin-clip-plugin/Source/PluginProcessor.cpp
    /home/hatch/workspace/twin-clip-plugin/Source/PluginEditor.cpp)
target_include_directories(TCTest PRIVATE /home/hatch/workspace/twin-clip-plugin/Source)
target_compile_definitions(TCTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0)
target_compile_options(TCTest PRIVATE -include /home/hatch/workspace/twin-clip-plugin/tests/test_defines.h -Wno-unused-parameter)
target_link_libraries(TCTest PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_recommended_config_flags)
