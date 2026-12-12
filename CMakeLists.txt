cmake_minimum_required(VERSION 3.22)
project(DiscordPresence VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.13.zip)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(DiscordPresence
    PRODUCT_NAME "FL Discord Presence"
    COMPANY_NAME "MeusPlugins"
    PLUGIN_MANUFACTURER_CODE Mplg
    PLUGIN_CODE Dscp
    FORMATS VST3
    VST3_CATEGORIES Fx Tools
    IS_SYNTH FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(DiscordPresence PRIVATE src/Plugin.cpp)

target_compile_definitions(DiscordPresence PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

if(MSVC)
    target_compile_options(DiscordPresence PUBLIC /utf-8)
endif()

target_link_libraries(DiscordPresence
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags)
