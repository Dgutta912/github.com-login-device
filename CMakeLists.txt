# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
cmake_minimum_required(VERSION 3.22)
project(GuttaSlicer VERSION 1.0.19)
set(CMAKE_CXX_STANDARD 17)
option(SLICER_BUILD_TESTS "Build slicer tests and capture" ON)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
# Embedded captions: whisper.cpp (MIT) + base.en-q5_1 model in bundle Resources.
set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(GGML_METAL OFF CACHE BOOL "" FORCE)
set(GGML_BLAS OFF CACHE BOOL "" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/whisper.cpp/CMakeLists.txt")
 add_subdirectory(third_party/whisper.cpp)
else()
 # Codemagic snapshot has no third_party; fetch pinned whisper.cpp v1.7.5.
 FetchContent_Declare(whispercpp GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp.git GIT_TAG v1.7.5 GIT_SHALLOW TRUE)
 FetchContent_MakeAvailable(whispercpp)
endif()
juce_add_binary_data(SlicerAssets SOURCES assets/face.png)
juce_add_plugin(GuttaSlicer PRODUCT_NAME "GUTTA SLICER" COMPANY_NAME "DGUTTA912"
 PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gsl1 FORMATS VST3
 BUNDLE_ID com.dgutta912.slicer IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
 VST3_CATEGORIES Fx HARDENED_RUNTIME_ENABLED TRUE
 IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(GuttaSlicer PRIVATE source/PluginProcessor.cpp source/PluginEditor.cpp)
target_compile_definitions(GuttaSlicer PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(GuttaSlicer PRIVATE whisper SlicerAssets juce::juce_audio_utils juce::juce_dsp
 PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(SLICER_BUILD_TESTS)
 add_executable(slicer_tests tests/test_engine.cpp source/PluginProcessor.cpp source/PluginEditor.cpp)
 target_link_libraries(slicer_tests PRIVATE whisper SlicerAssets juce::juce_audio_utils juce::juce_dsp GuttaSlicer)
 add_executable(slicer_demo tests/demo_effects.cpp source/PluginProcessor.cpp source/PluginEditor.cpp)
 target_link_libraries(slicer_demo PRIVATE whisper SlicerAssets juce::juce_audio_utils juce::juce_dsp GuttaSlicer)
 add_executable(slicer_capture capture/CaptureMain.cpp source/PluginProcessor.cpp source/PluginEditor.cpp)
 target_link_libraries(slicer_capture PRIVATE whisper SlicerAssets juce::juce_audio_utils juce::juce_dsp GuttaSlicer)
endif()

# Model ships inside the VST3 bundle (57MB), installer pkg carries it.
if(APPLE)
 add_custom_command(TARGET GuttaSlicer_VST3 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:GuttaSlicer_VST3>/Contents/Resources"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
   "${CMAKE_CURRENT_SOURCE_DIR}/models/ggml-base.en-q5_1.bin"
   "$<TARGET_BUNDLE_DIR:GuttaSlicer_VST3>/Contents/Resources/ggml-base.en-q5_1.bin")
endif()
# DO NOT TOUCH
