# VST3 target for UPICuitous (v0.38).
#
# This is a separate CMake project from the repo-root CMakeLists.txt (which
# builds the stand-alone app and, via Builds/Android, the APK). It only builds
# the plugin; the UI and engine come from ../Source unchanged.
#
#   cmake -S Plugin -B Builds/Plugin -G "Visual Studio 18 2026" -A x64
#   cmake --build Builds/Plugin --config Release --parallel 4
#
# Artefact: Builds/Plugin/UPICuitousPlugin_artefacts/Release/VST3/UPICuitous.vst3

cmake_minimum_required(VERSION 3.22)

project(UPICuitousPlugin VERSION 0.38.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the JUCE copy used by the app builds; the root build fetches it as a pinned
# zip when ../JUCE is absent, so the plugin does the same.
set(JUCE_VERSION 8.0.16-security)
set(JUCE_ARCHIVE_SHA256 7f75cee28ea4dd216fc49ba6fb57f4baa14729ef97529040d3a99dd04910f166)

include(FetchContent)
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE/CMakeLists.txt")
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../JUCE ${CMAKE_CURRENT_BINARY_DIR}/JUCE)
else()
    FetchContent_Declare(
        JUCE
        URL https://github.com/juce-framework/JUCE/archive/refs/tags/${JUCE_VERSION}.zip
        URL_HASH SHA256=${JUCE_ARCHIVE_SHA256}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(UPICuitousPlugin
    PROJECT_NAME "UPICuitous"
    PRODUCT_NAME "UPICuitous"
    COMPANY_NAME "UPICuitous"
    BUNDLE_ID "org.upicuitous"
    PLUGIN_MANUFACTURER_CODE Xenk
    PLUGIN_CODE Upc1
    FORMATS VST3
    VST3_CATEGORIES Fx
    IS_SYNTH FALSE
    # v1.33.4 (M18): the plugin consumes the host's MIDI (processBlock hands
    # the messages to the app, and acceptsMidi() says so) - so it has to
    # declare a MIDI input bus, or the host never sends any.
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)

# --- the optional Guerrero engine (same layout as the root build) -----------
set(GUERRERO_SOURCE_DIR "" CACHE PATH
    "Path to Guerrero's Source directory (containing guerrero/upic/GuerreroUpicPlan.h)")
if (NOT GUERRERO_SOURCE_DIR)
    foreach(_guerrero_candidate
        "${CMAKE_CURRENT_SOURCE_DIR}/../Source"
        "${CMAKE_CURRENT_SOURCE_DIR}/../guerrero/Source"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../guerrero/Source"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../gurrero/Source"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Guerrero/Source")
        if (EXISTS "${_guerrero_candidate}/guerrero/upic/GuerreroUpicPlan.h")
            set(GUERRERO_SOURCE_DIR "${_guerrero_candidate}")
            break()
        endif()
    endforeach()
endif()

if (EXISTS "${GUERRERO_SOURCE_DIR}/guerrero/upic/GuerreroUpicPlan.h")
    message(STATUS "UPICuitous plugin: Guerrero engine at ${GUERRERO_SOURCE_DIR}")
    set(GUERRERO_AVAILABLE TRUE)
    set(GUERRERO_ENGINE_SOURCES
        "${GUERRERO_SOURCE_DIR}/guerrero/core/Types.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/Curves.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/ThreadTransforms.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/CompositionIO.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/SoundMassRealization.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/RhythmicRealization.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/GenerationProvenance.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/Segmentation.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/Modulation.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/EventHash.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/OfflineRender.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/FormalPlan.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/FormalSection.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/generator/Generator.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/geometry/Geometry3D.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/geometry/Station3D.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/geometry/PointCloudIO.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/image/Pgm.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/image/Bmp.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/image/Contour.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/core/Spline.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/reduction/Reduction.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/upic/GuerreroUpicPlan.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/upic/CompositionMusicXml.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/upic/MidiExport.cpp"
        "${GUERRERO_SOURCE_DIR}/guerrero/upic/MidiImport.cpp")
else()
    message(WARNING "UPICuitous plugin: the Guerrero engine was not found; the integration is disabled")
    set(GUERRERO_AVAILABLE FALSE)
    set(GUERRERO_ENGINE_SOURCES "")
endif()

target_sources(UPICuitousPlugin PRIVATE
    PluginProcessor.cpp
    PluginEditor.cpp
    PluginSession.cpp
    PluginPresentation.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponent.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentControls.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentLayout.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/CardLayoutEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/BottomLayoutEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/OverlayLayoutEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentModel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/ApplicationAudio.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentAudio.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentInput.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentMidi.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentPiece.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentExport.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentJobs.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentRecovery.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentSampleExtract.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/ScoreEditor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/ScoreRenderer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/UpicEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/OscScrubReceiver.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/JobRunner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentGuerrero.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroDocument.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroSchedule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroEventRenderer.cpp
${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroWorkbench.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroProjection.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroUpicAdapter.cpp)

target_include_directories(UPICuitousPlugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../Source)
if (GUERRERO_AVAILABLE)
    target_sources(UPICuitousPlugin PRIVATE ${GUERRERO_ENGINE_SOURCES})
    target_include_directories(UPICuitousPlugin PRIVATE
        "${GUERRERO_SOURCE_DIR}"
        "${GUERRERO_SOURCE_DIR}/guerrero/third_party")
    target_compile_definitions(UPICuitousPlugin PRIVATE GUERRERO_INTEGRATION=1)
else()
    target_compile_definitions(UPICuitousPlugin PRIVATE GUERRERO_INTEGRATION=0)
endif()

# same module configuration as the Projucer app project
target_compile_definitions(UPICuitousPlugin PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

target_link_libraries(UPICuitousPlugin
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_osc
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

juce_generate_juce_header(UPICuitousPlugin)

# Optional dev smoke test: drives the wrapper like a host would (no DAW
# needed). Excluded from normal builds - run it explicitly with
#   cmake --build Builds/Plugin --config Release --target UPICuitousPluginSmokeTest
juce_add_console_app(UPICuitousPluginSmokeTest PRODUCT_NAME "UPICuitous smoke")
set_target_properties(UPICuitousPluginSmokeTest PROPERTIES EXCLUDE_FROM_ALL TRUE)

target_sources(UPICuitousPluginSmokeTest PRIVATE
    PluginProcessor.cpp
    PluginEditor.cpp
    PluginSession.cpp
    PluginPresentation.cpp
    PluginSmokeTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponent.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentControls.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentLayout.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/CardLayoutEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/BottomLayoutEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/OverlayLayoutEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentModel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/ApplicationAudio.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentAudio.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentInput.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentMidi.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentPiece.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentExport.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentJobs.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentRecovery.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentSampleExtract.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/ScoreEditor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/ScoreRenderer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/UpicEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/OscScrubReceiver.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/JobRunner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/MainComponentGuerrero.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroDocument.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroSchedule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroEventRenderer.cpp
${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroWorkbench.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroProjection.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/GuerreroUpicAdapter.cpp)

target_include_directories(UPICuitousPluginSmokeTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../Source)
if (GUERRERO_AVAILABLE)
    target_sources(UPICuitousPluginSmokeTest PRIVATE ${GUERRERO_ENGINE_SOURCES})
    target_include_directories(UPICuitousPluginSmokeTest PRIVATE
        "${GUERRERO_SOURCE_DIR}"
        "${GUERRERO_SOURCE_DIR}/guerrero/third_party")
    target_compile_definitions(UPICuitousPluginSmokeTest PRIVATE GUERRERO_INTEGRATION=1)
else()
    target_compile_definitions(UPICuitousPluginSmokeTest PRIVATE GUERRERO_INTEGRATION=0)
endif()

target_compile_definitions(UPICuitousPluginSmokeTest PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

target_link_libraries(UPICuitousPluginSmokeTest
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_osc
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

juce_generate_juce_header(UPICuitousPluginSmokeTest)

# A separate executable proves the production session links independently of
# the desktop shell. It runs without a message loop, editor or audio device.
juce_add_console_app(UPICuitousSessionTest PRODUCT_NAME "UPICuitous session")
set_target_properties(UPICuitousSessionTest PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(UPICuitousSessionTest PRIVATE
    PluginSessionTest.cpp
    PluginSession.cpp
    ../Source/ApplicationAudio.cpp
    ../Source/UpicEngine.cpp)
target_include_directories(UPICuitousSessionTest PRIVATE ../Source)
target_compile_definitions(UPICuitousSessionTest PRIVATE
    GUERRERO_INTEGRATION=0 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)
target_link_libraries(UPICuitousSessionTest PRIVATE
    juce::juce_audio_devices juce::juce_dsp juce::juce_osc juce::juce_gui_basics
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
juce_generate_juce_header(UPICuitousSessionTest)
