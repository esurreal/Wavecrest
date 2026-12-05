cmake_minimum_required(VERSION 3.22)
project(Wavecrest VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 7.0.12
  GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

# Static runtime: no Visual C++ redistributable needed on the target machine.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
option(REV_COPY_AFTER_BUILD "Copy plugin to the system plugin folder after building" ON)

set(REV_FORMATS Standalone VST3)
if(APPLE)
  list(APPEND REV_FORMATS AU)
endif()

juce_add_plugin(Wavecrest
  COMPANY_NAME "Wavecrest Audio"
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  COPY_PLUGIN_AFTER_BUILD ${REV_COPY_AFTER_BUILD}
  PLUGIN_MANUFACTURER_CODE Wvcr
  PLUGIN_CODE Wvc1
  FORMATS ${REV_FORMATS}
  PRODUCT_NAME "Wavecrest")

target_sources(Wavecrest PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginEditor.cpp)

target_compile_definitions(Wavecrest PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Wavecrest
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)
