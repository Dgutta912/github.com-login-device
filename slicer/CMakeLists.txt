cmake_minimum_required(VERSION 3.22)

project(GuttaSlicer VERSION 1.0.13 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(APPLE)
    # Architectures come from the workflow: arm64 and x86_64 are built
    # separately and lipo-merged (ggml arch detection does not survive
    # a single arm64;x86_64 configure). Default stays universal for a
    # plain local configure.
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
    endif()
    # 11.0: ggml uses std::filesystem (macOS 10.15+); Monterey (12) runs it.
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(FetchContent)
FetchContent_Declare(JUCE URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip)
FetchContent_MakeAvailable(JUCE)

# ---- v1.0.13 real words: whisper.cpp pinned, CPU-only, static ----
# base-q5_1 multilingual was bench-proven on 100 NICCO (tiny rejected:
# garbage/hallucination; small rejected: too big/slow for the 2017 MBA).
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(WHISPER_CURL OFF CACHE BOOL "" FORCE)
set(WHISPER_SDL2 OFF CACHE BOOL "" FORCE)
set(WHISPER_COREML OFF CACHE BOOL "" FORCE)
set(GGML_METAL OFF CACHE BOOL "" FORCE)
set(GGML_CUDA OFF CACHE BOOL "" FORCE)
set(GGML_VULKAN OFF CACHE BOOL "" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
set(GGML_BLAS OFF CACHE BOOL "" FORCE)
# x86_64 slice: AVX2/FMA/F16C (2017 MacBook Air has them). ggml guards
# these by target arch; the arm64 slice uses NEON.
set(GGML_AVX2 ON CACHE BOOL "" FORCE)
set(GGML_FMA ON CACHE BOOL "" FORCE)
set(GGML_F16C ON CACHE BOOL "" FORCE)
set(GGML_AVX512 OFF CACHE BOOL "" FORCE)
FetchContent_Declare(whispercpp
    URL https://github.com/ggml-org/whisper.cpp/archive/c331e9ca30b539cb5104150cabd654b6d6cd011c.zip)
FetchContent_MakeAvailable(whispercpp)

# ---- shared model: downloaded once at configure, hash-pinned ----
# Installed ONCE by the installer (Mac: /Library/Application Support/
# DGUTTA912/GUTTA SLICER/, Windows: {commonappdata}\DGUTTA912\
# GUTTA SLICER\) and shared by AU+VST3 - never embedded per bundle.
set(SLICER_MODEL_NAME "ggml-base-q5_1.bin")
set(SLICER_MODEL_SHA256 "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898")
set(SLICER_MODEL_FILE "" CACHE FILEPATH "Local ggml-base-q5_1.bin (skips download)")
if(SLICER_MODEL_FILE AND EXISTS "${SLICER_MODEL_FILE}")
    set(SLICER_MODEL_PATH "${SLICER_MODEL_FILE}")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/model/${SLICER_MODEL_NAME}")
    set(SLICER_MODEL_PATH "${CMAKE_CURRENT_SOURCE_DIR}/model/${SLICER_MODEL_NAME}")
else()
    set(SLICER_MODEL_PATH "${CMAKE_BINARY_DIR}/model/${SLICER_MODEL_NAME}")
    if(NOT EXISTS "${SLICER_MODEL_PATH}")
        file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/model")
        file(DOWNLOAD
            "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/${SLICER_MODEL_NAME}"
            "${SLICER_MODEL_PATH}"
            EXPECTED_HASH SHA256=${SLICER_MODEL_SHA256}
            TLS_VERIFY ON STATUS _model_dl)
        list(GET _model_dl 0 _model_code)
        if(NOT _model_code EQUAL 0)
            message(FATAL_ERROR "Whisper model download failed: ${_model_dl}")
        endif()
    endif()
endif()
file(SHA256 "${SLICER_MODEL_PATH}" _model_sha)
if(NOT _model_sha STREQUAL SLICER_MODEL_SHA256)
    message(FATAL_ERROR "Whisper model sha256 mismatch: ${_model_sha}")
endif()
file(SIZE "${SLICER_MODEL_PATH}" _model_size)
if(NOT _model_size EQUAL 59707625)
    message(FATAL_ERROR "Whisper model size mismatch: ${_model_size}")
endif()
message(STATUS "SLICER_MODEL_PATH=${SLICER_MODEL_PATH} (${_model_size} bytes)")
# make-pkg.sh / workflows find the model through this marker file.
file(WRITE "${CMAKE_BINARY_DIR}/slicer-model-path.txt" "${SLICER_MODEL_PATH}\n")

# juce VERSION = project VERSION (DAW-reported version truth). The
# build-slicer workflows verify 1.0.13 in plist/moduleinfo/auval.
juce_add_plugin(GuttaSlicer
    VERSION 1.0.13
    COMPANY_NAME "DGUTTA912"
    BUNDLE_ID "com.dgutta912.guttaslicer"
    PLUGIN_MANUFACTURER_CODE Dgt9
    PLUGIN_CODE Gsl1
    FORMATS AU VST3
    PRODUCT_NAME "GUTTA SLICER"
    PLUGIN_NAME "GUTTA SLICER"
    DESCRIPTION "Mark a word. Push a preset. It fires on that word every play."
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    AU_SANDBOX_SAFE TRUE
    VST3_CATEGORIES Fx
)

juce_generate_juce_header(GuttaSlicer)

# Gutta's silver exact face art, embedded byte-for-byte (1279x800, sha256
# e28d1859ab82cd5723de0d3bbbb5619d9f4d55108be0dcba5b89416368f8ee7e).
juce_add_binary_data(GuttaSlicerFaceData
    HEADER_NAME GuttaSlicerFaceData.h
    NAMESPACE BinaryData
    SOURCES Assets/GuttaSlicerFace.jpg)

target_sources(GuttaSlicer PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/CaptionWorker.cpp
)

target_compile_definitions(GuttaSlicer PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(GuttaSlicer PRIVATE
    GuttaSlicerFaceData
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
    whisper
)

if(APPLE)
    add_custom_target(GuttaSlicerPkg
        DEPENDS GuttaSlicer_AU GuttaSlicer_VST3
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/make-pkg.sh"
                "${CMAKE_BINARY_DIR}"
                "${CMAKE_BINARY_DIR}/GuttaSlicer_artefacts/$<CONFIG>/AU"
        COMMENT "Building GUTTA SLICER Installer.pkg"
        VERBATIM)
endif()
