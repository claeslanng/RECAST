cmake_minimum_required(VERSION 3.22)

project(RECAST VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# ---------------------------------------------------------------- JUCE
include(FetchContent)
set(FETCHCONTENT_QUIET OFF)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.15
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE)
FetchContent_MakeAvailable(JUCE)

# ---------------------------------------------------------------- sources
# The engine (src/engine) is plain C++ on top of a few JUCE modules. It is
# compiled into the plugin and into the command-line tools, so both share
# exactly the same analysis and synthesis code.
file(GLOB RECAST_ENGINE_SOURCES CONFIGURE_DEPENDS src/engine/*.cpp src/engine/*.h)
file(GLOB_RECURSE RECAST_PLUGIN_SOURCES CONFIGURE_DEPENDS src/plugin/*.cpp src/plugin/*.h)

# The AVX2 oscillator kernel is only called after a runtime CPU check.
set_source_files_properties(src/engine/SineKernelAVX2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")

set(RECAST_DEFS
    RECAST_VERSION="${PROJECT_VERSION}"
    RECAST_VENDOR="Claes Lanng Plugins"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=0)

# ---------------------------------------------------------------- plugin
juce_add_plugin(RECAST
    COMPANY_NAME                "Claes Lanng Plugins"
    COMPANY_COPYRIGHT           "Claes Lanng Plugins"
    BUNDLE_ID                   "com.claeslanng.recast"
    # Kept from the first builds so existing FL Studio projects still find the plugin.
    PLUGIN_MANUFACTURER_CODE    Spct
    PLUGIN_CODE                 Spc1
    FORMATS                     VST3 Standalone
    PRODUCT_NAME                "RECAST"
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES             Instrument Synth
    COPY_PLUGIN_AFTER_BUILD     FALSE)

target_sources(RECAST PRIVATE ${RECAST_ENGINE_SOURCES} ${RECAST_PLUGIN_SOURCES})
target_include_directories(RECAST PRIVATE src)
target_compile_definitions(RECAST PUBLIC ${RECAST_DEFS})
target_link_libraries(RECAST
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------- command-line tools
# Every tools/<name>.cpp becomes its own console program.
file(GLOB RECAST_TOOL_MAINS CONFIGURE_DEPENDS tools/recast_*.cpp)
file(GLOB RECAST_TOOL_SHARED CONFIGURE_DEPENDS tools/shared/*.cpp tools/shared/*.h)
foreach(main ${RECAST_TOOL_MAINS})
    get_filename_component(tool ${main} NAME_WE)
    juce_add_console_app(${tool} PRODUCT_NAME "${tool}")
    target_sources(${tool} PRIVATE ${main} ${RECAST_ENGINE_SOURCES} ${RECAST_TOOL_SHARED})
    target_include_directories(${tool} PRIVATE src tools)
    target_compile_definitions(${tool} PRIVATE ${RECAST_DEFS})
    target_link_libraries(${tool}
        PRIVATE juce::juce_audio_formats juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endforeach()

# ---------------------------------------------------------------- integration test
# Drives the real plugin processor (no host needed): tests/plugin_test.cpp
juce_add_console_app(recast_plugintest PRODUCT_NAME "recast_plugintest")
target_sources(recast_plugintest PRIVATE tests/plugin_test.cpp ${RECAST_ENGINE_SOURCES} ${RECAST_PLUGIN_SOURCES})
target_include_directories(recast_plugintest PRIVATE src)
target_compile_definitions(recast_plugintest PRIVATE ${RECAST_DEFS} JucePlugin_Name="RECAST")
target_link_libraries(recast_plugintest
    PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Offscreen editor screenshot for checking the UI: tests/ui_snapshot.cpp
juce_add_gui_app(recast_snapshot PRODUCT_NAME "recast_snapshot")
target_sources(recast_snapshot PRIVATE tests/ui_snapshot.cpp ${RECAST_ENGINE_SOURCES} ${RECAST_PLUGIN_SOURCES})
target_include_directories(recast_snapshot PRIVATE src)
target_compile_definitions(recast_snapshot PRIVATE ${RECAST_DEFS} JucePlugin_Name="RECAST" JUCE_MODAL_LOOPS_PERMITTED=1)
set_target_properties(recast_snapshot PROPERTIES WIN32_EXECUTABLE FALSE)
target_link_libraries(recast_snapshot
    PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Loads a preset into the real processor and holds a note (loop / click checks): tests/preset_render.cpp
juce_add_console_app(recast_presetrender PRODUCT_NAME "recast_presetrender")
target_sources(recast_presetrender PRIVATE tests/preset_render.cpp ${RECAST_ENGINE_SOURCES} ${RECAST_PLUGIN_SOURCES})
target_include_directories(recast_presetrender PRIVATE src)
target_compile_definitions(recast_presetrender PRIVATE ${RECAST_DEFS} JucePlugin_Name="RECAST")
target_link_libraries(recast_presetrender
    PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
