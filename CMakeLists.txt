cmake_minimum_required(VERSION 3.24)

project(BeatTracker VERSION 0.1.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

option(BT_CORE_ONLY "Build only the analysis core and its tests" OFF)

# --- ONNX Runtime (MIT), official Microsoft release ---------------------------
set(ORT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime-win-x64-1.32.0"
    CACHE PATH "Unpacked ONNX Runtime release")
if(NOT EXISTS "${ORT_ROOT}/lib/onnxruntime.dll")
    set(_ort_zip "${CMAKE_CURRENT_SOURCE_DIR}/third_party/_download/onnxruntime-win-x64-1.32.0.zip")
    message(STATUS "Downloading ONNX Runtime 1.32.0")
    file(DOWNLOAD
        "https://github.com/microsoft/onnxruntime/releases/download/v1.32.0/onnxruntime-win-x64-1.32.0.zip"
        "${_ort_zip}"
        EXPECTED_HASH SHA256=aaa1d04fcf86bd31e84b90bc0cbde80e632bd0720dcc5d8ba05c4fe45c09d127
        SHOW_PROGRESS)
    file(ARCHIVE_EXTRACT INPUT "${_ort_zip}" DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
endif()
add_library(onnxruntime SHARED IMPORTED)
set_target_properties(onnxruntime PROPERTIES
    IMPORTED_LOCATION             "${ORT_ROOT}/lib/onnxruntime.dll"
    IMPORTED_IMPLIB               "${ORT_ROOT}/lib/onnxruntime.lib"
    INTERFACE_INCLUDE_DIRECTORIES "${ORT_ROOT}/include")

set(BT_MODEL "${CMAKE_CURRENT_SOURCE_DIR}/models/beat_this_final0.onnx"
    CACHE FILEPATH "Exported beat_this model (full)")
set(BT_MODEL_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/models/beat_this_small0.onnx"
    CACHE FILEPATH "Exported beat_this model (small, faster)")
foreach(_model "${BT_MODEL}" "${BT_MODEL_SMALL}")
    if(NOT EXISTS "${_model}")
        message(FATAL_ERROR "Missing ${_model}. Export it with tools/export_model.py or copy it from the "
                            "models folder of a BeatTracker release (see README, Build).")
    endif()
endforeach()

# Copies the runtime DLLs and the models next to an executable.
function(bt_deploy_runtime target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${ORT_ROOT}/lib/onnxruntime.dll"
                "${ORT_ROOT}/lib/onnxruntime_providers_shared.dll"
                "$<TARGET_FILE_DIR:${target}>"
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/models"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${BT_MODEL}"
                "$<TARGET_FILE_DIR:${target}>/models/beat_this.onnx"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${BT_MODEL_SMALL}"
                "$<TARGET_FILE_DIR:${target}>/models/beat_this_small.onnx")
endfunction()

# --- Analysis core: plain C++ (no JUCE), unit tested ---------------------------
add_library(beat_core STATIC
    Source/core/Fft.cpp
    Source/core/MelSpectrogram.cpp
    Source/core/BeatThisModel.cpp
    Source/core/GridEstimator.cpp
    Source/core/BeatClock.cpp
    Source/core/BeatCounter.cpp
    Source/core/Analyzer.cpp)
target_include_directories(beat_core PUBLIC Source/core)
target_link_libraries(beat_core PUBLIC onnxruntime)
target_compile_definitions(beat_core PRIVATE NOMINMAX _USE_MATH_DEFINES)
if(MSVC)
    target_compile_options(beat_core PRIVATE /W4 /permissive-)
endif()

# --- Tests ------------------------------------------------------------------------
enable_testing()
add_executable(CoreTests Tests/CoreTests.cpp)
target_link_libraries(CoreTests PRIVATE beat_core)
target_compile_definitions(CoreTests PRIVATE _USE_MATH_DEFINES
    BT_REFERENCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Tests/reference")
bt_deploy_runtime(CoreTests)
add_test(NAME CoreTests COMMAND CoreTests WORKING_DIRECTORY $<TARGET_FILE_DIR:CoreTests>)

if(BT_CORE_ONLY)
    return()
endif()

include(FetchContent)
# Use local clones in third_party/ when present (pinned to the same tags).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/JUCE/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/JUCE")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/link/AbletonLinkConfig.cmake")
    set(FETCHCONTENT_SOURCE_DIR_LINK "${CMAKE_CURRENT_SOURCE_DIR}/third_party/link")
endif()

# --- JUCE: audio devices, GUI, MIDI, OSC (AGPLv3 for open-source use) ----------
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.18-security
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

# --- Ableton Link: tempo/phase sync (GPLv2+) ---------------------------------
# Only the headers and AbletonLinkConfig.cmake are used; SOURCE_SUBDIR points at a
# folder without a CMakeLists.txt so Link's own examples and tests are not built.
FetchContent_Declare(
    link
    GIT_REPOSITORY https://github.com/Ableton/link.git
    GIT_TAG        Link-3.1.5
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES "modules/asio-standalone"
    SOURCE_SUBDIR  do-not-build)
FetchContent_MakeAvailable(link)
include(${link_SOURCE_DIR}/AbletonLinkConfig.cmake)

# --- The application -----------------------------------------------------------
juce_add_gui_app(BeatTracker
    PRODUCT_NAME "BeatTracker"
    COMPANY_NAME "BeatTracker"
    VERSION      ${PROJECT_VERSION})

target_sources(BeatTracker PRIVATE
    Source/app/Main.cpp
    Source/app/Settings.cpp
    Source/app/Engine.cpp
    Source/app/AudioEngine.cpp
    Source/app/AnalysisThread.cpp
    Source/app/BeatDispatcher.cpp
    Source/app/LinkSync.cpp
    Source/app/MidiIo.cpp
    Source/app/OscIo.cpp
    Source/app/ChaserView.cpp
    Source/app/MainComponent.cpp
    Source/app/SettingsComponent.cpp)
target_include_directories(BeatTracker PRIVATE Source/app)

# Display fonts (SIL OFL 1.1): "BT Techno" (renamed Orbitron Bold) and Outfit Light.
juce_add_binary_data(BeatTrackerData SOURCES
    Resources/fonts/BTTechno.ttf
    Resources/fonts/Outfit-Light.ttf)

# Link brings in standalone asio and <windows.h>; keep that to its own file.
set_source_files_properties(Source/app/LinkSync.cpp PROPERTIES
    COMPILE_DEFINITIONS "_WIN32_WINNT=0x0A00;WIN32_LEAN_AND_MEAN"
    COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:MSVC>:/bigobj>")

target_compile_definitions(BeatTracker PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:BeatTracker,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:BeatTracker,JUCE_VERSION>")

target_link_libraries(BeatTracker
    PRIVATE
        beat_core
        BeatTrackerData
        Ableton::Link
        juce::juce_audio_utils
        juce::juce_osc
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
bt_deploy_runtime(BeatTracker)
