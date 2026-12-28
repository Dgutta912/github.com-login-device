cmake_minimum_required(VERSION 3.22)
project(GuttaTheOnlyFinalBoss VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
option(GUTTA_BUILD_PLUGIN "Build JUCE VST3 plugin" ON)

add_executable(fb_tests Tests/test_main.cpp)
target_compile_options(fb_tests PRIVATE -O2)
enable_testing()
add_test(NAME dsp_battery COMMAND fb_tests)

if(GUTTA_BUILD_PLUGIN)
  if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
  endif()
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/.juce/CMakeLists.txt)
    add_subdirectory(.juce)
  else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.6)
    FetchContent_MakeAvailable(JUCE)
  endif()
  juce_add_plugin(GuttaTheOnlyFinalBoss
    COMPANY_NAME "DGUTTA912"
    PLUGIN_MANUFACTURER_CODE Dgt9
    PLUGIN_CODE Gtob
    FORMATS VST3
    PRODUCT_NAME "GUTTA THE ONLY FINAL BOSS"
    BUNDLE_ID com.dgutta912.theonlyfinalboss
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx)
  juce_generate_juce_header(GuttaTheOnlyFinalBoss)
  juce_add_binary_data(GuttaFaceData SOURCES Assets/face.png)
  target_sources(GuttaTheOnlyFinalBoss PRIVATE
    Source/PluginProcessor.cpp Source/PluginEditor.cpp)
  target_link_libraries(GuttaTheOnlyFinalBoss PRIVATE
    GuttaFaceData juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
  target_compile_definitions(GuttaTheOnlyFinalBoss PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
endif()
