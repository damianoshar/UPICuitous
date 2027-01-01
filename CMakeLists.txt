cmake_minimum_required(VERSION 3.22)

project(UPICuitous VERSION 0.38.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# UPIC_ENABLE_ASAN builds the host (and the lab) with AddressSanitizer. MSVC
# requires the DLL C runtime and a non-Debug configuration; the engine's ASan
# pass uses the same switch.
option(UPIC_ENABLE_ASAN "Build with AddressSanitizer" OFF)

if (UPIC_ENABLE_ASAN)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL" CACHE STRING "" FORCE)
    if (MSVC)
        add_compile_options(/fsanitize=address)
        # The sanitizer enlarges stack frames; the integration suite keeps
        # large Guerrero temporaries, so reserve a deeper stack for the pass.
        add_link_options(/fsanitize=address /INCREMENTAL:NO /STACK:16777216)
        add_compile_definitions(_DISABLE_VECTOR_ANNOTATION _DISABLE_STRING_ANNOTATION
                                UPIC_ASAN=1)
    else()
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=address)
    endif()
    message(STATUS "UPICuitous: AddressSanitizer enabled")
else()
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "" FORCE)
endif()

# --- JUCE ---------------------------------------------------------------
# If you have JUCE checked out locally at ./JUCE it will be used,
# otherwise it is downloaded as a zip (no git required).
#
# SECURITY (S-04/S-05): the version is pinned to the 8.0.16-security
# release (the one that carries the malformed-input fixes) and the
# download is verified against a SHA-256, so a tampered archive cannot
# enter the build. The same hash is checked by Tools/fetch_juce.py.
set(JUCE_VERSION 8.0.16-security)
set(JUCE_ARCHIVE_SHA256 7f75cee28ea4dd216fc49ba6fb57f4baa14729ef97529040d3a99dd04910f166)

include(FetchContent)

if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    message(STATUS "Using local JUCE at ${CMAKE_CURRENT_SOURCE_DIR}/JUCE")
    add_subdirectory(JUCE)
else()
    message(STATUS "Fetching JUCE ${JUCE_VERSION} as zip (no git needed)...")
    FetchContent_Declare(
        JUCE
        URL https://github.com/juce-framework/JUCE/archive/refs/tags/${JUCE_VERSION}.zip
        URL_HASH SHA256=${JUCE_ARCHIVE_SHA256}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

# --- App ----------------------------------------------------------------
# Keep MSVC's source and execution character sets aligned with the
# repository's UTF-8 text.
if (MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

juce_add_gui_app(UPICuitous
    VERSION ${PROJECT_VERSION}
    COMPANY_NAME "UPICuitous"
    # NB: no hyphens - this doubles as the Android applicationId namespace
    BUNDLE_ID "org.upicuitous"
    PRODUCT_NAME "UPICuitous"
    ICON_BIG ""
    ICON_SMALL ""
)

# On Android juce_add_gui_app() produces libUPICuitous.so instead of an
# executable; the Gradle project under Builds/Android packages it into an APK
# (open Builds/Android in Android Studio, or run its gradlew).

juce_generate_juce_header(UPICuitous)

file(GLOB_RECURSE UPIC_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.h"
)

# Optional Guerrero composition engine. The source tree may be supplied from a
# sibling checkout; without it, the host builds with the integration disabled.
set(GUERRERO_SOURCE_DIR "" CACHE PATH
    "Path to Guerrero's Source directory (containing guerrero/upic/GuerreroUpicPlan.h)")
if (NOT GUERRERO_SOURCE_DIR)
    foreach(_guerrero_candidate
        "${CMAKE_CURRENT_SOURCE_DIR}/../Source"
        "${CMAKE_CURRENT_SOURCE_DIR}/../guerrero/Source"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../guerrero/Source"
        "${CMAKE_CURRENT_SOURCE_DIR}/Guerrero/Source"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Guerrero/Source")
        if (EXISTS "${_guerrero_candidate}/guerrero/upic/GuerreroUpicPlan.h")
            set(GUERRERO_SOURCE_DIR "${_guerrero_candidate}")
            break()
        endif()
    endforeach()

    # A workspace may keep the engine in a differently named sibling folder
    # (for example <workspace>/<engine>/Source). Probe the siblings for any
    # Source tree that carries the Guerrero UPIC planner, so renaming the
    # engine folder cannot silently disable the integration.
    if (NOT GUERRERO_SOURCE_DIR)
        file(GLOB _guerrero_sibling_sources LIST_DIRECTORIES true
             "${CMAKE_CURRENT_SOURCE_DIR}/../*/Source")
        foreach(_guerrero_candidate IN LISTS _guerrero_sibling_sources)
            if (EXISTS "${_guerrero_candidate}/guerrero/upic/GuerreroUpicPlan.h")
                set(GUERRERO_SOURCE_DIR "${_guerrero_candidate}")
                break()
            endif()
        endforeach()
    endif()
endif()

if (GUERRERO_SOURCE_DIR AND EXISTS "${GUERRERO_SOURCE_DIR}/guerrero/upic/GuerreroUpicPlan.h")
    get_filename_component(GUERRERO_SOURCE_DIR "${GUERRERO_SOURCE_DIR}" ABSOLUTE)
    message(STATUS "Guerrero: integrating engine from ${GUERRERO_SOURCE_DIR}")
    target_include_directories(UPICuitous PRIVATE "${GUERRERO_SOURCE_DIR}")
    # CompositionIO.cpp includes the vendored, pinned nlohmann/json header.
    target_include_directories(UPICuitous PRIVATE "${GUERRERO_SOURCE_DIR}/guerrero/third_party")
    target_compile_definitions(UPICuitous PRIVATE GUERRERO_INTEGRATION=1)
    set(GUERRERO_AVAILABLE TRUE)
else()
    message(WARNING "Guerrero engine not found; UPICuitous will build without Guerrero integration.")
    list(REMOVE_ITEM UPIC_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/Source/GuerreroUpicAdapter.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Source/GuerreroUpicAdapter.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/Source/SelfTests/SelfTestGuerrero.cpp")
    target_compile_definitions(UPICuitous PRIVATE GUERRERO_INTEGRATION=0)
    set(GUERRERO_AVAILABLE FALSE)
endif()

# The development test hooks and the self-test. The stand-alone app and the
# self-test build with the hooks on; a shipping configuration sets
# -DUPIC_ALLOW_TEST_HOOKS=OFF, which removes every self-test translation unit
# and leaves the hooks out of the headers (P3, test-hook isolation).
option(UPIC_ALLOW_TEST_HOOKS "Compile the development test hooks and the self-test" ON)
set(UPIC_GENDYN_DEVELOPMENT_LIBRARY "" CACHE FILEPATH
    "Absolute path to a private, locally built GENDYN C ABI library")
if (UPIC_GENDYN_DEVELOPMENT_LIBRARY)
    if (NOT UPIC_ALLOW_TEST_HOOKS OR NOT GUERRERO_AVAILABLE)
        message(FATAL_ERROR "The private GENDYN adapter requires Guerrero and development test hooks. Release integration requires the licensing decision in 06-DECISIONS.md.")
    endif()
    if (NOT IS_ABSOLUTE "${UPIC_GENDYN_DEVELOPMENT_LIBRARY}"
        OR NOT EXISTS "${UPIC_GENDYN_DEVELOPMENT_LIBRARY}"
        OR IS_DIRECTORY "${UPIC_GENDYN_DEVELOPMENT_LIBRARY}")
        message(FATAL_ERROR "Set UPIC_GENDYN_DEVELOPMENT_LIBRARY to an existing absolute library path.")
    endif()
    file(TO_CMAKE_PATH "${UPIC_GENDYN_DEVELOPMENT_LIBRARY}" _gendyn_library)
    target_compile_definitions(UPICuitous PRIVATE "UPIC_GENDYN_DEVELOPMENT_LIBRARY=\"${_gendyn_library}\"")
endif()
if (UPIC_ALLOW_TEST_HOOKS)
    target_compile_definitions(UPICuitous PRIVATE UPIC_ALLOW_TEST_HOOKS=1)
else()
    target_compile_definitions(UPICuitous PRIVATE UPIC_ALLOW_TEST_HOOKS=0)
    foreach(_entry IN LISTS UPIC_SOURCES)
        get_filename_component(_name "${_entry}" NAME)
        if (_name MATCHES "^SelfTest")
            list(REMOVE_ITEM UPIC_SOURCES "${_entry}")
        endif()
    endforeach()
endif()

target_sources(UPICuitous PRIVATE ${UPIC_SOURCES})

if (GUERRERO_AVAILABLE)
    # The JUCE-free engine, shared by the performance host and CompositionLab.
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
    target_sources(UPICuitous PRIVATE ${GUERRERO_ENGINE_SOURCES})
endif()

# JUCE_MODAL_LOOPS_PERMITTED gates MessageManager::runDispatchLoopUntil, which
# the headless self-test uses to deliver queued message-thread work (the WP7
# check that drains a deferred preview cancellation). Enabling it only compiles
# that support in; nothing in the app calls a modal loop. The Visual Studio
# project leaves it at JUCE's default of 0, so both spellings are compiled.
target_compile_definitions(UPICuitous PRIVATE
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
)

# The selftest runs before JUCE's dispatch loop starts, so a callback queued
# with MessageManager::callAsync has to be dispatched by hand. Windows pumps
# the hidden message window; macOS and Linux have no such window, so their
# selftest uses MessageManager::runDispatchLoopUntil - the API is compiled in
# only where the tests need it. The app itself never opens a modal loop.
if (UNIX AND NOT ANDROID)
    target_compile_definitions(UPICuitous PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
endif()

# UPIC-58: ASIO in the stand-alone app. JUCE needs Steinberg's ASIO SDK
# headers (asio.h, iasiodrv.h, ...) at build time; they are not part of the
# JUCE zip. Put them in the path below (or point UPIC_ASIO_SDK_PATH at an
# existing SDK). If the headers are missing the app still builds - it simply
# lists the other Windows device types. The plugin and Android builds never
# enable ASIO.
option(UPIC_ENABLE_ASIO "Build the Windows stand-alone with ASIO support" ON)
set(UPIC_ASIO_SDK_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/modules/juce_audio_devices/native/asio"
    CACHE PATH "Directory containing the Steinberg ASIO SDK headers")

if (WIN32 AND UPIC_ENABLE_ASIO)
    if (EXISTS "${UPIC_ASIO_SDK_PATH}/asio.h"
        AND EXISTS "${UPIC_ASIO_SDK_PATH}/iasiodrv.h")
        target_compile_definitions(UPICuitous PRIVATE JUCE_ASIO=1)
        target_include_directories(UPICuitous PRIVATE "${UPIC_ASIO_SDK_PATH}")
        message(STATUS "UPICuitous: ASIO enabled (${UPIC_ASIO_SDK_PATH})")
    else()
        message(WARNING
            "UPICuitous: ASIO SDK not found at ${UPIC_ASIO_SDK_PATH}. "
            "ASIO is disabled for this build; set UPIC_ASIO_SDK_PATH to the "
            "Steinberg ASIO SDK headers to enable it.")
    endif()
endif()

target_link_libraries(UPICuitous PRIVATE
    juce::juce_gui_extra
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_audio_devices
    juce::juce_audio_basics
    juce::juce_dsp
    juce::juce_osc
    juce::juce_graphics
    juce::juce_data_structures
    juce::juce_events
    juce::juce_core
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# MinGW / GCC specific: JUCE needs these system libs on Windows
if (MINGW)
    target_link_libraries(UPICuitous PRIVATE
        gdi32 user32 kernel32 comdlg32 shell32 ole32 uuid winmm wsock32 ws2_32
        comctl32setupapi version shlwapi dwmapi imm32 opengl32
    )
    target_compile_options(UPICuitous PRIVATE -Wa,-mbig-obj)
endif()

# Binary data (none required for now, placeholder)
# juce_add_binary_data(UPICData SOURCES Resources/*)

# The install rule: a plain executable on Windows and Linux, an app bundle
# on macOS. The bundle needs its own destination - without it cmake refuses
# to configure the project on macOS ("install TARGETS given no BUNDLE
# DESTINATION for MACOSX_BUNDLE executable").
install(TARGETS UPICuitous RUNTIME DESTINATION bin BUNDLE DESTINATION .)

# --- CompositionLab: the composition laboratory -----------------------------
# The lab UI is its own module: a desktop-only static library holding the
# component tree and its panels (everything except the standalone entry point
# Main.cpp). The single-app workspace links it into UPICuitous in a later
# phase; CompositionLab.exe stays as a thin shim over the same module so the
# phase 9 CLI acceptance switches keep their evidence.
option(UPIC_BUILD_COMPOSITION_LAB
    "Build the CompositionLab composition laboratory" ON)

if (UPIC_BUILD_COMPOSITION_LAB AND GUERRERO_AVAILABLE)
    set(UPIC_LAB_UI_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/CompositionLabComponent.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/CompositionLabComponent.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/CompositionTreePanel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/CompositionTreePanel.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/CompositionLabDocument.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/CompositionLabDocument.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ExportPanel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ExportPanel.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/GeneratorLabPanel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/GeneratorLabPanel.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ImageDecode.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ImageDecode.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/LabControls.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/LabJuce.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/LabWorkspace.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/LabWorkspace.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ModulationPanel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ModulationPanel.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/PlaybackEngine.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/PlaybackEngine.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/PointPathEditor.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/RecentDocuments.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/RecentDocuments.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ReductionPanel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ReductionPanel.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ScoreColours.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ScoreColours.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ScoreView.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/ScoreView.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/StarterComposition.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/StarterComposition.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/StartScreen.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/StartScreen.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/Station3DPanel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/Station3DPanel.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/Station3DView.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/Station3DView.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/VoiceDashboardPanel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/VoiceDashboardPanel.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/VoiceStats.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/VoiceStats.h"
    )

    add_library(upic_lab_ui STATIC ${UPIC_LAB_UI_SOURCES})

    # The host's shared presentation headers include <JuceHeader.h>. The lab
    # UI is a plain static library rather than a juce_add_* target, so it has
    # no generated JuceHeader.h; give it one built from LabJuce.h (the same
    # JUCE module set the laboratory links). The directory comes first on the
    # include path so the shared headers find this header, not the host's.
    set(UPIC_LAB_JUCE_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/upic_lab_ui_juce")
    file(MAKE_DIRECTORY "${UPIC_LAB_JUCE_INCLUDE_DIR}")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/LabJuce.h"
        "${UPIC_LAB_JUCE_INCLUDE_DIR}/JuceHeader.h"
        COPYONLY)

    target_include_directories(upic_lab_ui PRIVATE
        "${UPIC_LAB_JUCE_INCLUDE_DIR}")

    target_include_directories(upic_lab_ui PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab"
        # P7: the laboratory is part of the UPICuitous application now, so it
        # reads the application's token table (Source/UiMetrics.h) and wears
        # the application's look and feel (Source/UpicLookAndFeel.h). Both
        # are header-only, so the include path is all it takes.
        "${CMAKE_CURRENT_SOURCE_DIR}/Source"
        "${GUERRERO_SOURCE_DIR}"
        "${GUERRERO_SOURCE_DIR}/guerrero/third_party")

    target_compile_definitions(upic_lab_ui PUBLIC
        GUERRERO_INTEGRATION=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1)

    target_link_libraries(upic_lab_ui PUBLIC
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_audio_basics
        juce::juce_gui_extra
        juce::juce_gui_basics
        juce::juce_graphics
        juce::juce_events
        juce::juce_core
        juce::juce_data_structures)

    target_link_libraries(upic_lab_ui PRIVATE
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

    # The standalone shim: the application shell and the CLI acceptance
    # switches in Main.cpp, linked against the lab UI module and the engine.
    juce_add_gui_app(CompositionLab
        VERSION ${PROJECT_VERSION}
        COMPANY_NAME "UPICuitous"
        BUNDLE_ID "org.upicuitous.compositionlab"
        PRODUCT_NAME "CompositionLab"
        ICON_BIG ""
        ICON_SMALL ""
    )
    juce_generate_juce_header(CompositionLab)
    if (MSVC AND NOT UPIC_ENABLE_ASAN)
        # The standalone acceptance checks combine score fixtures and native UI calls.
        target_link_options(CompositionLab PRIVATE /STACK:4194304)
    endif()

    target_sources(CompositionLab PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/CompositionLab/Main.cpp"
        # Phase 2: the lab shell edits the shared canonical document; the
        # standalone shim owns one document for its window.
        "${CMAKE_CURRENT_SOURCE_DIR}/Source/GuerreroDocument.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Source/GuerreroProjection.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Source/GuerreroSchedule.cpp"
        ${GUERRERO_ENGINE_SOURCES})

    target_link_libraries(CompositionLab PRIVATE
        upic_lab_ui
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_audio_basics
        juce::juce_gui_extra
        juce::juce_gui_basics
        juce::juce_graphics
        juce::juce_events
        juce::juce_core
        juce::juce_data_structures
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

    # Phase 3: the unified application's host target links the lab UI module
    # and compiles the workspace shell (desktop CMake Guerrero build only;
    # the Projucer app, plugin and Android lists do not see it).
    target_link_libraries(UPICuitous PRIVATE upic_lab_ui)
    target_compile_definitions(UPICuitous PRIVATE UPIC_LAB_WORKSPACE=1)

    install(TARGETS CompositionLab RUNTIME DESTINATION bin BUNDLE DESTINATION .)
endif()
