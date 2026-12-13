cmake_minimum_required(VERSION 3.22)
project(AutoTame VERSION 1.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Use a local JUCE checkout if given (-DJUCE_DIR=...), otherwise download it.
if(DEFINED JUCE_DIR)
    add_subdirectory(${JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(AutoTame
    COMPANY_NAME "Ireground"
    PLUGIN_MANUFACTURER_CODE Irgd
    PLUGIN_CODE Atme
    FORMATS VST3
    PRODUCT_NAME "AutoTame"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx EQ)

target_sources(AutoTame PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/ReaperBridge.cpp)

# Needed for the REAPER extension interface (Steinberg headers shipped with JUCE)
if(DEFINED JUCE_DIR)
    set(AUTOTAME_JUCE_ROOT ${JUCE_DIR})
else()
    set(AUTOTAME_JUCE_ROOT ${juce_SOURCE_DIR})
endif()
target_include_directories(AutoTame PRIVATE
    ${AUTOTAME_JUCE_ROOT}/modules/juce_audio_processors/format_types/VST3_SDK)

if(MSVC)
    target_compile_options(AutoTame PRIVATE /bigobj)
endif()

target_compile_definitions(AutoTame PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(AutoTame
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
