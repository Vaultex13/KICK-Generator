cmake_minimum_required(VERSION 3.22)
project(PVCGenerator VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
    add_compile_options(/utf-8)
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(PVCGenerator
    PLUGIN_MANUFACTURER_CODE Vltx
    PLUGIN_CODE Pvcf
    FORMATS VST3 Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    PRODUCT_NAME "PVC Generator")

target_sources(PVCGenerator PRIVATE Plugin.cpp)
target_compile_definitions(PVCGenerator PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(PVCGenerator
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags)
