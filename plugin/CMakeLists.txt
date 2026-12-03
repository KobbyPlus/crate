cmake_minimum_required(VERSION 3.22)

project(CratePlugin VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

option(CRATE_BUILD_TESTS "Build the command-line analyzer used for testing" ON)
option(CRATE_LTO "Link-time optimisation for release builds" ON)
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
        assets/Inter-ExtraBold.ttf)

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
    src/Theme.cpp)

target_compile_definitions(Crate PUBLIC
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
        src/Tools.cpp src/Grabber.cpp src/Flip.cpp src/Theme.cpp)
    target_include_directories(CrateSelfTest PRIVATE src)
    target_compile_definitions(CrateSelfTest PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=1
        JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
    target_link_libraries(CrateSelfTest PRIVATE CrateAssets signalsmith-stretch juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags)
    if(UNIX AND NOT APPLE)
        target_link_libraries(CrateSelfTest PRIVATE CURL::libcurl)
    endif()
endif()
