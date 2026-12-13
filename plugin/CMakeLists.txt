cmake_minimum_required(VERSION 3.22)

project(CratePlugin VERSION 0.5.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

option(CRATE_BUILD_TESTS "Build the command-line analyzer used for testing" ON)
option(CRATE_LTO "Link-time optimisation for release builds" ON)
option(CRATE_STEMS "Build crate-stems (Demucs stem separation) and bundle it with the plugin" ON)
set(CRATE_JUCE_PATH "" CACHE PATH "Use a local JUCE checkout instead of downloading it")

include(FetchContent)

# ---------- JUCE ----------
if(CRATE_JUCE_PATH)
    add_subdirectory(${CRATE_JUCE_PATH} ${CMAKE_BINARY_DIR}/JUCE)
else()
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------- Signalsmith Stretch (MIT): key shift and time stretch ----------
set(CRATE_STRETCH_PATH "" CACHE PATH "Use a local signalsmith-stretch checkout")
set(CRATE_LINEAR_PATH "" CACHE PATH "Use a local signalsmith-linear checkout")
if(CRATE_LINEAR_PATH)
    add_subdirectory(${CRATE_LINEAR_PATH} ${CMAKE_BINARY_DIR}/signalsmith-linear)
else()
    FetchContent_Declare(signalsmith-linear
        GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
        GIT_TAG 0.6.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(signalsmith-linear)
endif()
if(CRATE_STRETCH_PATH)
    add_subdirectory(${CRATE_STRETCH_PATH} ${CMAKE_BINARY_DIR}/signalsmith-stretch)
else()
    FetchContent_Declare(signalsmith-stretch
        GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
        GIT_TAG 1.4.0
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(signalsmith-stretch)
endif()

# Treat their headers as system headers so our strict warnings don't flag their code.
foreach(lib signalsmith-stretch signalsmith-linear)
    get_target_property(_inc ${lib} INTERFACE_INCLUDE_DIRECTORIES)
    set_target_properties(${lib} PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_inc}")
endforeach()

# ---------- Assets (logo + Inter) ----------
juce_add_binary_data(CrateAssets
    NAMESPACE CrateAssets
    SOURCES
        assets/logo.png
        assets/Inter-Regular.ttf
        assets/Inter-SemiBold.ttf
        assets/Inter-ExtraBold.ttf
        assets/BarlowCondensed-SemiBold.ttf
        assets/BarlowCondensed-Bold.ttf)

# ---------- The plugin ----------
set(CRATE_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND CRATE_FORMATS AU)
endif()

juce_add_plugin(Crate
    COMPANY_NAME "Crate"
    COMPANY_WEBSITE "https://github.com/KobbyPlus/crate"
    BUNDLE_ID com.kobbyplus.crate.fl   # kept for the same reason
    PLUGIN_MANUFACTURER_CODE Krat
    PLUGIN_CODE CrFL   # internal ID; kept so projects that already use Crate still find it
    FORMATS ${CRATE_FORMATS}
    PRODUCT_NAME "Crate"
    DESCRIPTION "Grab a beat from YouTube, get the BPM and key, flip it, drag it into your DAW"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    ICON_BIG assets/logo.png
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Crate PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/Analyzer.cpp
    src/Tools.cpp
    src/Grabber.cpp
    src/Flip.cpp
    src/Pads.cpp
    src/Sampler.cpp
    src/Mapping.cpp
    src/Waveform.cpp
    src/Theme.cpp)

target_compile_definitions(Crate PUBLIC
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Crate,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Crate,JUCE_VERSION>")

target_link_libraries(Crate
    PRIVATE
        CrateAssets
        signalsmith-stretch
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(CRATE_LTO)
    target_link_libraries(Crate PUBLIC juce::juce_recommended_lto_flags)
endif()

if(MSVC)
    target_compile_options(Crate PRIVATE /bigobj)
endif()

# JUCE downloads through libcurl on Linux (Windows and macOS use the OS).
if(UNIX AND NOT APPLE)
    find_package(CURL REQUIRED)
    target_link_libraries(Crate PRIVATE CURL::libcurl)
endif()

# ---------- crate-stems: Demucs v4 stem separation, run as its own process ----------
if(CRATE_STEMS)
    set(CRATE_EIGEN_PATH "" CACHE PATH "Use a local Eigen checkout (folder that contains Eigen/ and unsupported/)")
    set(CRATE_DEMUCS_PATH "" CACHE PATH "Use a local demucs.cpp checkout")

    # Download only; neither project's own CMake is run (SOURCE_SUBDIR points nowhere).
    if(NOT CRATE_EIGEN_PATH)
        # The exact Eigen commit demucs.cpp is developed against (Eigen 3.4.0 is too old for it on MSVC/clang).
        FetchContent_Declare(eigen
            URL https://gitlab.com/libeigen/eigen/-/archive/dd8c71e62852b2fe429edb6682ac91fd1c578a26/eigen-dd8c71e62852b2fe429edb6682ac91fd1c578a26.tar.gz
            SOURCE_SUBDIR crate-download-only)
        FetchContent_MakeAvailable(eigen)
        set(CRATE_EIGEN_PATH ${eigen_SOURCE_DIR})
    endif()
    if(NOT CRATE_DEMUCS_PATH)
        FetchContent_Declare(demucscpp
            GIT_REPOSITORY https://github.com/sevagh/demucs.cpp.git
            GIT_TAG 4edae497a114de1ccb17ac9b4a2b8fc0144714d7
            GIT_SUBMODULES ""
            SOURCE_SUBDIR crate-download-only)
        FetchContent_MakeAvailable(demucscpp)
        set(CRATE_DEMUCS_PATH ${demucscpp_SOURCE_DIR})
    endif()

    file(GLOB CRATE_DEMUCS_SOURCES ${CRATE_DEMUCS_PATH}/src/*.cpp)

    function(crate_add_stems_tool name use_avx2)
        juce_add_console_app(${name} PRODUCT_NAME ${name})
        target_sources(${name} PRIVATE stems/crate_stems.cpp ${CRATE_DEMUCS_SOURCES})
        target_include_directories(${name} SYSTEM PRIVATE ${CRATE_EIGEN_PATH} ${CRATE_DEMUCS_PATH}/src)
        target_compile_definitions(${name} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 NDEBUG)
        target_link_libraries(${name} PRIVATE juce::juce_audio_formats PUBLIC juce::juce_recommended_config_flags)
        if(MSVC)
            target_compile_options(${name} PRIVATE /bigobj /O2 /EHsc /W0 /fp:fast)
            if(use_avx2)
                target_compile_options(${name} PRIVATE /arch:AVX2)
            endif()
        else()
            target_compile_options(${name} PRIVATE -O3 -w -ffast-math)
            if(use_avx2)
                target_compile_options(${name} PRIVATE -mavx2 -mfma)
            endif()
        endif()
    endfunction()

    # Baseline build for any x64/ARM CPU, plus a faster AVX2 build that Crate picks when the CPU has it.
    crate_add_stems_tool(CrateStems OFF)
    set(CRATE_STEMS_TOOLS CrateStems)
    if(NOT APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64|x64")
        crate_add_stems_tool(CrateStemsAVX2 ON)
        list(APPEND CRATE_STEMS_TOOLS CrateStemsAVX2)
    endif()

    # Put the tools inside the plugin bundles (Contents/Resources) and next to the standalone app.
    set(_exe "${CMAKE_EXECUTABLE_SUFFIX}")
    foreach(fmt VST3 AU Standalone)
        if(TARGET Crate_${fmt})
            add_dependencies(Crate_${fmt} ${CRATE_STEMS_TOOLS})
            if(fmt STREQUAL "Standalone" AND NOT APPLE)
                set(_dest "$<TARGET_FILE_DIR:Crate_${fmt}>")
            else()
                set(_dest "$<GENEX_EVAL:$<TARGET_PROPERTY:Crate_${fmt},JUCE_PLUGIN_ARTEFACT_FILE>>/Contents/Resources")
            endif()
            add_custom_command(TARGET Crate_${fmt} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory "${_dest}"
                COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:CrateStems>" "${_dest}/crate-stems${_exe}"
                VERBATIM)
            if(TARGET CrateStemsAVX2)
                add_custom_command(TARGET Crate_${fmt} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:CrateStemsAVX2>" "${_dest}/crate-stems-avx2${_exe}"
                    VERBATIM)
            endif()
        endif()
    endforeach()
endif()

# ---------- Test tool: analyze a file from the command line ----------
if(CRATE_BUILD_TESTS)
    juce_add_console_app(CrateAnalyze PRODUCT_NAME "crate-analyze")
    target_sources(CrateAnalyze PRIVATE tests/analyze_main.cpp src/Analyzer.cpp)
    target_include_directories(CrateAnalyze PRIVATE src)
    target_compile_definitions(CrateAnalyze PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(CrateAnalyze
        PRIVATE juce::juce_audio_formats juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

    # Renders a key/tempo flip of a WAV, so CI can check the result with crate-analyze.
    juce_add_console_app(CrateFlip PRODUCT_NAME "crate-flip")
    target_sources(CrateFlip PRIVATE tests/flip_main.cpp src/Flip.cpp src/Analyzer.cpp)
    target_include_directories(CrateFlip PRIVATE src)
    target_compile_definitions(CrateFlip PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(CrateFlip
        PRIVATE signalsmith-stretch juce::juce_audio_formats juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags)
    if(MSVC)
        target_compile_options(CrateFlip PRIVATE /bigobj)
    endif()

    # Drives the real plugin code (grab pipeline + editor screenshots) without a DAW.
    juce_add_console_app(CrateSelfTest PRODUCT_NAME "crate-selftest")
    target_sources(CrateSelfTest PRIVATE
        tests/selftest_main.cpp
        src/PluginProcessor.cpp src/PluginEditor.cpp src/Analyzer.cpp
        src/Tools.cpp src/Grabber.cpp src/Flip.cpp src/Pads.cpp src/Sampler.cpp src/Mapping.cpp
        src/Waveform.cpp src/Theme.cpp)
    target_include_directories(CrateSelfTest PRIVATE src)
    target_compile_definitions(CrateSelfTest PRIVATE
        JUCE_USE_MP3AUDIOFORMAT=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=1
        JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
    target_link_libraries(CrateSelfTest PRIVATE CrateAssets signalsmith-stretch juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags)
    if(UNIX AND NOT APPLE)
        target_link_libraries(CrateSelfTest PRIVATE CURL::libcurl)
    endif()
endif()

# A tiny VST3 host that loads, draws, closes and unloads Crate, timing each step
# (built only when asked for: cmake --build build --target CrateHostTest).
juce_add_console_app(CrateHostTest PRODUCT_NAME "CrateHostTest")
target_sources(CrateHostTest PRIVATE tests/host_main.cpp)
target_compile_definitions(CrateHostTest PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(CrateHostTest PRIVATE juce::juce_audio_processors juce::juce_gui_basics
    PUBLIC juce::juce_recommended_config_flags)
set_target_properties(CrateHostTest PROPERTIES EXCLUDE_FROM_ALL TRUE)
