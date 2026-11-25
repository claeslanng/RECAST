cmake_minimum_required(VERSION 3.22)

project(SPECTRA VERSION 1.0.0 LANGUAGES C CXX)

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
file(GLOB SPECTRA_ENGINE_SOURCES CONFIGURE_DEPENDS src/engine/*.cpp src/engine/*.h)
file(GLOB_RECURSE SPECTRA_PLUGIN_SOURCES CONFIGURE_DEPENDS src/plugin/*.cpp src/plugin/*.h)

# The AVX2 oscillator kernel is only called after a runtime CPU check.
set_source_files_properties(src/engine/SineKernelAVX2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")

set(SPECTRA_DEFS
    SPECTRA_VERSION="${PROJECT_VERSION}"
    SPECTRA_VENDOR="Claes Lanng Plugins"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=0)

# ---------------------------------------------------------------- plugin
juce_add_plugin(SPECTRA
    COMPANY_NAME                "Claes Lanng Plugins"
    COMPANY_COPYRIGHT           "Claes Lanng Plugins"
    BUNDLE_ID                   "com.claeslanng.spectra"
    # Kept from the first builds so existing FL Studio projects still find the plugin.
    PLUGIN_MANUFACTURER_CODE    Spct
    PLUGIN_CODE                 Spc1
    FORMATS                     VST3 Standalone
    PRODUCT_NAME                "SPECTRA"
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES             Instrument Synth
    COPY_PLUGIN_AFTER_BUILD     FALSE)

target_sources(SPECTRA PRIVATE ${SPECTRA_ENGINE_SOURCES} ${SPECTRA_PLUGIN_SOURCES})
target_include_directories(SPECTRA PRIVATE src)
target_compile_definitions(SPECTRA PUBLIC ${SPECTRA_DEFS})
target_link_libraries(SPECTRA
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
file(GLOB SPECTRA_TOOL_MAINS CONFIGURE_DEPENDS tools/spectra_*.cpp)
file(GLOB SPECTRA_TOOL_SHARED CONFIGURE_DEPENDS tools/shared/*.cpp tools/shared/*.h)
foreach(main ${SPECTRA_TOOL_MAINS})
    get_filename_component(tool ${main} NAME_WE)
    juce_add_console_app(${tool} PRODUCT_NAME "${tool}")
    target_sources(${tool} PRIVATE ${main} ${SPECTRA_ENGINE_SOURCES} ${SPECTRA_TOOL_SHARED})
    target_include_directories(${tool} PRIVATE src tools)
    target_compile_definitions(${tool} PRIVATE ${SPECTRA_DEFS})
    target_link_libraries(${tool}
        PRIVATE juce::juce_audio_formats juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endforeach()

# ---------------------------------------------------------------- integration test
# Drives the real plugin processor (no host needed): tests/plugin_test.cpp
juce_add_console_app(spectra_plugintest PRODUCT_NAME "spectra_plugintest")
target_sources(spectra_plugintest PRIVATE tests/plugin_test.cpp ${SPECTRA_ENGINE_SOURCES} ${SPECTRA_PLUGIN_SOURCES})
target_include_directories(spectra_plugintest PRIVATE src)
target_compile_definitions(spectra_plugintest PRIVATE ${SPECTRA_DEFS} JucePlugin_Name="SPECTRA")
target_link_libraries(spectra_plugintest
    PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Offscreen editor screenshot for checking the UI: tests/ui_snapshot.cpp
juce_add_gui_app(spectra_snapshot PRODUCT_NAME "spectra_snapshot")
target_sources(spectra_snapshot PRIVATE tests/ui_snapshot.cpp ${SPECTRA_ENGINE_SOURCES} ${SPECTRA_PLUGIN_SOURCES})
target_include_directories(spectra_snapshot PRIVATE src)
target_compile_definitions(spectra_snapshot PRIVATE ${SPECTRA_DEFS} JucePlugin_Name="SPECTRA" JUCE_MODAL_LOOPS_PERMITTED=1)
set_target_properties(spectra_snapshot PROPERTIES WIN32_EXECUTABLE FALSE)
target_link_libraries(spectra_snapshot
    PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
