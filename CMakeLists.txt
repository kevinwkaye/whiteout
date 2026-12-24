cmake_minimum_required(VERSION 3.22)

project(Whiteout VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE: use a local copy if you have one (-DWHITEOUT_JUCE_PATH=...),
# otherwise download JUCE 8 automatically.
# ---------------------------------------------------------------------------
set(WHITEOUT_JUCE_PATH "" CACHE PATH "Path to a local JUCE checkout (optional)")
option(WHITEOUT_BUILD_PLUGIN "Build the plugin (needs JUCE)" ON)
option(WHITEOUT_BUILD_TESTS "Build the offline render test" ON)

if(WHITEOUT_BUILD_PLUGIN)
    if(WHITEOUT_JUCE_PATH)
        add_subdirectory(${WHITEOUT_JUCE_PATH} JUCE)
    else()
        include(FetchContent)
        FetchContent_Declare(
            JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.4
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(JUCE)
    endif()

    set(WHITEOUT_FORMATS VST3 Standalone)
    if(UNIX AND NOT APPLE)
        # LV2 as well on Linux, for Pi pedalboard hosts
        list(APPEND WHITEOUT_FORMATS LV2)
    endif()

    juce_add_plugin(Whiteout
        COMPANY_NAME "Kevin Kaye"
        BUNDLE_ID "uk.kevinkaye.whiteout"
        PLUGIN_MANUFACTURER_CODE Kkay
        PLUGIN_CODE Whto
        FORMATS ${WHITEOUT_FORMATS}
        PRODUCT_NAME "Whiteout"
        DESCRIPTION "Two distortions and three reverbs that climb from a whisper to a wall"
        LV2URI "https://github.com/kevinwkaye/whiteout"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Distortion Reverb)

    juce_add_binary_data(WhiteoutData SOURCES Resources/RobotoCondensed-Bold.ttf)

    target_sources(Whiteout PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/PedalControl.cpp
        Source/Keeper.cpp)

    target_include_directories(Whiteout PRIVATE Source Source/engine)

    target_compile_definitions(Whiteout PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(Whiteout
        PRIVATE
            WhiteoutData
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()

# Panel snapshots for checking the layout (not part of the release build)
option(WHITEOUT_BUILD_SNAPSHOT "Build the panel snapshot tool" OFF)
if(WHITEOUT_BUILD_PLUGIN AND WHITEOUT_BUILD_SNAPSHOT)
    juce_add_console_app(WhiteoutSnapshot PRODUCT_NAME "Whiteout Snapshot")
    target_sources(WhiteoutSnapshot PRIVATE Tests/Snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/PedalControl.cpp Source/Keeper.cpp)
    target_include_directories(WhiteoutSnapshot PRIVATE Source Source/engine)
    target_compile_definitions(WhiteoutSnapshot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(WhiteoutSnapshot PRIVATE WhiteoutData juce::juce_audio_utils juce::juce_dsp)
endif()

# ---------------------------------------------------------------------------
# Offline engine test (no JUCE needed): levels, aliasing, clicks, the dead stop,
# freeze, runaway tails, stability and CPU, written to test-results.md
# ---------------------------------------------------------------------------
if(WHITEOUT_BUILD_TESTS)
    add_executable(whiteout_render_test Tests/RenderTest.cpp)
    target_include_directories(whiteout_render_test PRIVATE Source/engine)
    if(NOT MSVC)
        target_compile_options(whiteout_render_test PRIVATE -O2)
    endif()
endif()
