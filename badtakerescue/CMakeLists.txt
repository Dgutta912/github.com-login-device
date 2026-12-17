cmake_minimum_required(VERSION 3.22)
project(GuttaBadTakeRescue VERSION 1.0.35)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "macOS" FORCE)
include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)
# v1.0.31 offline AI (model-load fix): ONNX Runtime (SCNet int8 inference)
FetchContent_Declare(ORT URL https://github.com/microsoft/onnxruntime/releases/download/v1.17.3/onnxruntime-osx-universal2-1.17.3.tgz)
FetchContent_MakeAvailable(ORT)
juce_add_plugin(GuttaBadTakeRescue
    VERSION 1.0.35 COMPANY_NAME "DGUTTA912" BUNDLE_ID "com.dgutta912.badtakerescue"
    PLUGIN_MANUFACTURER_CODE Dgt9 PLUGIN_CODE Gbr1
    FORMATS VST3 AU
    PRODUCT_NAME "GUTTA BAD TAKE RESCUE"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE COPY_PLUGIN_AFTER_BUILD TRUE
    AU_MAIN_TYPE kAudioUnitType_Effect AU_SANDBOX_SAFE TRUE)
target_sources(GuttaBadTakeRescue PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(GuttaBadTakeRescue PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
    DGUTTA_OWNER_UNLOCKED=1 DGUTTA_HAVE_ORT=1) # Gutta's own copy only; remove for locked builds
# ORT tgz has ./topdir/ layout; resolve real root either way
if(EXISTS "${ort_SOURCE_DIR}/include/onnxruntime_c_api.h")
  set(ORT_ROOT "${ort_SOURCE_DIR}")
else()
  file(GLOB _ort_inc "${ort_SOURCE_DIR}/*/include/onnxruntime_c_api.h")
  list(GET _ort_inc 0 _ort_hdr)
  get_filename_component(_ort_inc_dir "${_ort_hdr}" DIRECTORY)
  get_filename_component(ORT_ROOT "${_ort_inc_dir}" DIRECTORY)
endif()
message(STATUS "ORT_ROOT=${ORT_ROOT}")
target_include_directories(GuttaBadTakeRescue PRIVATE ${ORT_ROOT}/include)
target_link_libraries(GuttaBadTakeRescue PRIVATE juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags ${ORT_ROOT}/lib/libonnxruntime.dylib)
# Model fetched at configure if not present (binary not in git snapshot), hash-verified
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/scnet.int8.onnx")
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Resources")
  file(DOWNLOAD "https://huggingface.co/audiojs/scnet/resolve/main/scnet.int8.onnx"
       "${CMAKE_CURRENT_SOURCE_DIR}/Resources/scnet.int8.onnx"
       EXPECTED_HASH SHA256=98228931494151762a1c4ab1ec7899a894b1f81fd4a509921a9d2f9bacc50845
       TLS_VERIFY ON STATUS _dl)
  list(GET _dl 0 _dl_code)
  if(NOT _dl_code EQUAL 0)
    message(FATAL_ERROR "SCNet model download failed: ${_dl}")
  endif()
endif()
# bundle model + ORT dylib inside AU/VST3 (sandbox-safe, self-contained)
foreach(fmt AU VST3)
  set_target_properties(GuttaBadTakeRescue_${fmt} PROPERTIES
    BUILD_RPATH "@loader_path/../Frameworks" INSTALL_RPATH "@loader_path/../Frameworks")
  add_custom_command(TARGET GuttaBadTakeRescue_${fmt} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:GuttaBadTakeRescue_${fmt}>/../Resources"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:GuttaBadTakeRescue_${fmt}>/../Frameworks"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Resources/scnet.int8.onnx" "$<TARGET_FILE_DIR:GuttaBadTakeRescue_${fmt}>/../Resources/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_ROOT}/lib/libonnxruntime.1.17.3.dylib" "$<TARGET_FILE_DIR:GuttaBadTakeRescue_${fmt}>/../Frameworks/"
    VERBATIM)
endforeach()
# Real macOS .pkg installer, same law as FINAL BOSS v3.3.4.
if(APPLE)
    add_custom_target(GuttaBadTakeRescuePkg ALL
        DEPENDS GuttaBadTakeRescue_AU GuttaBadTakeRescue_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}/GuttaBadTakeRescue_artefacts/$<CONFIG>"
                "${PROJECT_VERSION}"
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging"
        COMMENT "Building GUTTA BAD TAKE RESCUE Installer.pkg"
        VERBATIM)
endif()

# v1.0.35 2026-12-16: DECOUPLE LAW (Gutta insight, LUNA offline
# benchmark Wi-Fi off ~4min): LEARN >=25s turtle for cleanup;
# separation OWN slow under-hood time/progress, never rushed by
# LEARN, LEARN never waits on stems. Embedded engine both ways:
# online-quality inside the plugin, works fully offline, no audio
# upload, no network code (JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0).
