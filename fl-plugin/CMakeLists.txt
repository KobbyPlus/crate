cmake_minimum_required(VERSION 3.22)

project(CrateFL VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

option(CRATE_BUILD_TESTS "Build the command-line analyzer used for testing" ON)
option(CRATE_LTO "Link-time optimisation for release builds" ON)
set(CRATE_JUCE_PATH "" CACHE PATH "Use a local JUCE checkout instead of downloading it")

# ---------- JUCE ----------
if(CRATE_JUCE_PATH)
    add_subdirectory(${CRATE_JUCE_PATH} ${CMAKE_BINARY_DIR}/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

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
    BUNDLE_ID com.kobbyplus.crate.fl
    PLUGIN_MANUFACTURER_CODE Krat
    PLUGIN_CODE CrFL
    FORMATS ${CRATE_FORMATS}
    PRODUCT_NAME "Crate"
    DESCRIPTION "Grab a beat from YouTube, get the BPM and key, drag it into FL"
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
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(CRATE_LTO)
    target_link_libraries(Crate PUBLIC juce::juce_recommended_lto_flags)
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

    # Drives the real plugin code (grab pipeline + editor screenshots) without a DAW.
    juce_add_console_app(CrateSelfTest PRODUCT_NAME "crate-selftest")
    target_sources(CrateSelfTest PRIVATE
        tests/selftest_main.cpp
        src/PluginProcessor.cpp src/PluginEditor.cpp src/Analyzer.cpp
        src/Tools.cpp src/Grabber.cpp src/Theme.cpp)
    target_include_directories(CrateSelfTest PRIVATE src)
    target_compile_definitions(CrateSelfTest PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=1
        JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
    target_link_libraries(CrateSelfTest PRIVATE CrateAssets juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags)
    if(UNIX AND NOT APPLE)
        target_link_libraries(CrateSelfTest PRIVATE CURL::libcurl)
    endif()
endif()
