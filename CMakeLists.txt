cmake_minimum_required(VERSION 3.22)
project(Silence VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(JUCE_DIR_LOCAL)
  add_subdirectory(${JUCE_DIR_LOCAL} juce)
else()
  include(FetchContent)
  FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.15 GIT_SHALLOW ON)
  FetchContent_MakeAvailable(juce)
endif()

juce_add_plugin(Silence
  PRODUCT_NAME "Silence"
  COMPANY_NAME "prodgreenfriendly"
  PLUGIN_MANUFACTURER_CODE Pgfr
  PLUGIN_CODE Slnc
  FORMATS VST3
  VST3_CATEGORIES Fx Tools
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE)

target_sources(Silence PRIVATE Source/Processor.cpp Source/Editor.cpp)
target_compile_definitions(Silence PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
if(MSVC)
  target_compile_options(Silence PUBLIC /utf-8)
endif()
target_link_libraries(Silence
  PRIVATE juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

option(SILENCE_TESTS "Build the engine tests" OFF)
if(SILENCE_TESTS)
  juce_add_console_app(SilenceTests)
  target_sources(SilenceTests PRIVATE Tests/Test.cpp)
  target_link_libraries(SilenceTests PRIVATE Silence)
  target_include_directories(SilenceTests PRIVATE $<TARGET_PROPERTY:Silence,INCLUDE_DIRECTORIES>)
  target_compile_definitions(SilenceTests PRIVATE $<TARGET_PROPERTY:Silence,COMPILE_DEFINITIONS>)
endif()
