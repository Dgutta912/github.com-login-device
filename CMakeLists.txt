# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
cmake_minimum_required(VERSION 3.22)
project(GuttaSlicerFresh VERSION 1.2.1)
set(CMAKE_CXX_STANDARD 17)
# Requirements picture: macOS 11+ (Big Sur/Monterey/Ventura).
if(APPLE)
 set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
# CC captions: embedded whisper.cpp (MIT) + base.en-q5_1 model in
# bundle Resources. Words read first go on play, LEARN optional.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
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
 # Snapshot has no third_party; fetch pinned whisper.cpp v1.7.5.
 FetchContent_Declare(whispercpp GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp.git GIT_TAG v1.7.5 GIT_SHALLOW TRUE)
 FetchContent_MakeAvailable(whispercpp)
endif()
# Requirements picture lists VST3/AU/AAX. Standing law is exactly
# 1 VST3 (AU/AAX = duplicate listings Gutta graded wrong), so fresh
# local builds VST3 only until he orders otherwise. Flagged in README.
juce_add_plugin(GuttaSlicerFresh PRODUCT_NAME "GUTTA SLICER" COMPANY_NAME "DGUTTA912"
 PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gsl1 FORMATS VST3
 BUNDLE_ID com.dgutta912.slicer IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
 VST3_CATEGORIES Fx HARDENED_RUNTIME_ENABLED TRUE
 IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
# Native widgets only, no face image embedded.
target_sources(GuttaSlicerFresh PRIVATE source/PluginProcessor.cpp source/PluginEditor.cpp)
target_compile_definitions(GuttaSlicerFresh PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(GuttaSlicerFresh PRIVATE whisper juce::juce_audio_utils juce::juce_dsp
 PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
# Tests link SharedCode once; compiling processor/editor again here
# duplicated symbols with mismatched member offsets (marks never fired).
add_executable(slicer_fresh_tests tests/test_fresh.cpp)
# Test target must NOT link juce_dsp directly: that recompiled the
# juce_dsp SIMD unity into the test executable and broke the Mac
# universal test compile (SIMD_CHECK). SharedCode already carries it.
target_link_libraries(slicer_fresh_tests PRIVATE whisper juce::juce_audio_utils GuttaSlicerFresh)
# Universal Mac: ggml arch detection sees neither arm64 nor x86_64
# alone, so the Intel slice got no SIMD flags. Pin SSE4.2 (every
# Monterey Intel Mac has it) for the x86_64 slice only.
if(APPLE AND TARGET ggml-cpu)
 target_compile_options(ggml-cpu PRIVATE -Xarch_x86_64 -msse4.2)
endif()
# Model ships inside the VST3 bundle (57MB), installer pkg carries it.
if(APPLE)
 add_custom_command(TARGET GuttaSlicerFresh_VST3 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:GuttaSlicerFresh_VST3>/Contents/Resources"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
   "${CMAKE_CURRENT_SOURCE_DIR}/models/ggml-base.en-q5_1.bin"
   "$<TARGET_BUNDLE_DIR:GuttaSlicerFresh_VST3>/Contents/Resources/ggml-base.en-q5_1.bin")
else()
 # Linux VST3: Contents/<arch>-linux/<bin>.so, model in ../Resources
 # so dladdr bundle-relative lookup works from a moved bundle too.
 add_custom_command(TARGET GuttaSlicerFresh_VST3 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:GuttaSlicerFresh_VST3>/../Resources"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
   "${CMAKE_CURRENT_SOURCE_DIR}/models/ggml-base.en-q5_1.bin"
   "$<TARGET_FILE_DIR:GuttaSlicerFresh_VST3>/../Resources/ggml-base.en-q5_1.bin")
endif()
# DO NOT TOUCH
