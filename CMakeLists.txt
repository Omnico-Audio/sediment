cmake_minimum_required(VERSION 3.22)

# The version is the single source of truth for the plugin's name and IDs, as in the Selecta plugins: while in preview, each
# major.minor version is its own plugin ("Sediment 0.1") and installs beside the others. One ID is frozen at the first paid release.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
project(Sediment VERSION 0.2.1 LANGUAGES C CXX)

set(SD_VERSION_SHORT "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")
set(SD_PRODUCT_NAME "Sediment ${SD_VERSION_SHORT}")
set(SD_PLUGIN_CODE "Sd${PROJECT_VERSION_MAJOR}${PROJECT_VERSION_MINOR}")
file(WRITE "${CMAKE_BINARY_DIR}/sd_version.txt" "${SD_VERSION_SHORT}")
file(WRITE "${CMAKE_BINARY_DIR}/sd_code.txt" "${SD_PLUGIN_CODE}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(SD_BUILD_PLUGIN "Build the JUCE plugin" ON)
option(SD_BUILD_TESTS "Build the tests" ON)
option(SD_LTO "Link-time optimisation. Turn off for quicker builds while developing" ON)
set(SD_JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout. Leave empty to download JUCE automatically.")

# The engine: plain C++, no JUCE. Shared by the plugin, the tests and the command-line renderer.
add_library(sd_engine STATIC Source/engine/Engine.cpp)
target_include_directories(sd_engine PUBLIC Source/engine)
set_target_properties(sd_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
    # No fused multiply-adds: the same song and seed should give the same take on every machine
    target_compile_options(sd_engine PRIVATE -Wall -Wextra -ffp-contract=off)
endif()
add_executable(sediment_render tools/Render.cpp)
target_link_libraries(sediment_render PRIVATE sd_engine)

if(SD_BUILD_TESTS)
    enable_testing()
    add_executable(sd_engine_tests tests/EngineTests.cpp)
    target_link_libraries(sd_engine_tests PRIVATE sd_engine)
    foreach(part grid follow moves rest)
        add_test(NAME engine_${part} COMMAND sd_engine_tests ${part})
    endforeach()
endif()

if(SD_BUILD_PLUGIN)
    if(SD_JUCE_DIR)
        add_subdirectory(${SD_JUCE_DIR} JUCE EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(JUCE)
    endif()
    set(SD_FORMATS VST3 Standalone)
    if(APPLE)
        list(APPEND SD_FORMATS AU)
    endif()
    juce_add_plugin(Sediment
        COMPANY_NAME "inert.studio"
        BUNDLE_ID studio.inert.sediment.v${PROJECT_VERSION_MAJOR}-${PROJECT_VERSION_MINOR}
        VERSION ${PROJECT_VERSION}
        DESCRIPTION "A glitch effect that remembers the whole song"
        PLUGIN_MANUFACTURER_CODE Inrt
        PLUGIN_CODE ${SD_PLUGIN_CODE}
        FORMATS ${SD_FORMATS}
        PRODUCT_NAME "${SD_PRODUCT_NAME}"
        PLUGIN_NAME "${SD_PRODUCT_NAME}"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Delay
        AU_MAIN_TYPE kAudioUnitType_Effect)
    target_sources(Sediment PRIVATE Source/plugin/PluginProcessor.cpp Source/plugin/PluginEditor.cpp)
    target_compile_definitions(Sediment PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_MODAL_LOOPS_PERMITTED=1) # only so the tests and the snapshot tool can run a message loop
    target_link_libraries(Sediment PRIVATE sd_engine juce::juce_audio_utils juce::juce_audio_formats
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    if(SD_LTO)
        target_link_libraries(Sediment PUBLIC juce::juce_recommended_lto_flags)
    endif()
    if(SD_BUILD_TESTS)
        foreach(tool PluginTests EditorSnapshot)
            if(tool STREQUAL PluginTests)
                add_executable(${tool} tests/PluginTests.cpp)
            else()
                add_executable(${tool} tools/EditorSnapshot.cpp)
            endif()
            target_include_directories(${tool} PRIVATE $<TARGET_PROPERTY:Sediment,INCLUDE_DIRECTORIES>)
            target_compile_definitions(${tool} PRIVATE $<TARGET_PROPERTY:Sediment,COMPILE_DEFINITIONS>)
            target_link_libraries(${tool} PRIVATE Sediment sd_engine)
        endforeach()
        add_test(NAME plugin COMMAND PluginTests)
        # A host of its own, so that what is tested is the finished plugin file
        juce_add_console_app(HostCheck PRODUCT_NAME HostCheck)
        target_sources(HostCheck PRIVATE tools/HostCheck.cpp)
        target_compile_definitions(HostCheck PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1)
        target_link_libraries(HostCheck PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
        if(APPLE)
            target_link_libraries(HostCheck PRIVATE "-framework CoreAudioKit")
        endif()
    endif()
endif()
