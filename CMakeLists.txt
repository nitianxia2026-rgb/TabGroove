cmake_minimum_required(VERSION 3.16)
project(TabGroove VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Ensure UTF-8 source & execution charset across Windows (MSVC / MinGW) and macOS
if(MSVC)
    add_compile_options(/utf-8 /W4)
else()
    add_compile_options(-Wall -Wextra)
    if(MINGW)
        add_compile_options(-finput-charset=UTF-8 -fexec-charset=UTF-8)
    endif()
endif()

# Auto-detect Homebrew Qt6 installation on Apple Silicon & Intel macOS
if(APPLE)
    if(EXISTS "/opt/homebrew/opt/qt")
        list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew/opt/qt")
    elseif(EXISTS "/usr/local/opt/qt")
        list(APPEND CMAKE_PREFIX_PATH "/usr/local/opt/qt")
    endif()
endif()

option(TABGROOVE_BUILD_GUI "Build Qt6 Widgets desktop GUI target" ON)
option(TABGROOVE_ENABLE_SANITIZERS "Enable ASan and UBSan memory/UB checks" ${APPLE})

# ============================================================================
# Subsystem A: Pure C++17 Core / Audio / IO Library (Zero Qt dependency)
# Owner: 倪天夏 (Captain)
# ============================================================================
set(TABGROOVE_CORE_SOURCES
    src/core/Track.cpp
    src/core/EditCommand.cpp
    src/audio/WavReader.cpp
    src/audio/AudioEffect.cpp
    src/audio/Instrument.cpp
    src/audio/AudioEngine.cpp
    src/io/FileExporter.cpp
    src/io/ProjectSerializer.cpp
    src/core/TabGrooveFacade.cpp
)

add_library(tabgroove_core STATIC ${TABGROOVE_CORE_SOURCES})
target_include_directories(tabgroove_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

if(TABGROOVE_ENABLE_SANITIZERS AND NOT MSVC)
    target_compile_options(tabgroove_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(tabgroove_core PUBLIC -fsanitize=address,undefined)
endif()

if(APPLE)
    find_library(COREAUDIO_LIB CoreAudio)
    find_library(AUDIOTOOLBOX_LIB AudioToolbox)
    find_library(COREFOUNDATION_LIB CoreFoundation)
    if(COREAUDIO_LIB AND AUDIOTOOLBOX_LIB AND COREFOUNDATION_LIB)
        target_link_libraries(tabgroove_core PUBLIC
            ${COREAUDIO_LIB} ${AUDIOTOOLBOX_LIB} ${COREFOUNDATION_LIB}
        )
    endif()
elseif(WIN32)
    target_link_libraries(tabgroove_core PUBLIC winmm ole32)
endif()

# Pure C++17 CLI test executable for Subsystem A independent verification
add_executable(engine_cli_test tests/engine_cli_test.cpp)
target_include_directories(engine_cli_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(engine_cli_test PRIVATE tabgroove_core)

# ============================================================================
# Subsystem B: Cross-Platform Qt6::Widgets GUI Application
# Owner: 刘翔宇 (Teammate)
# ============================================================================
if(TABGROOVE_BUILD_GUI)
    set(CMAKE_AUTOMOC ON)
    find_package(Qt6 COMPONENTS Widgets REQUIRED)

    set(TABGROOVE_UI_SOURCES
        src/ui/TrackSidebar.h
        src/ui/TrackSidebar.cpp
        src/app/main.cpp
        src/ui/MainWindow.h
        src/ui/MainWindow.cpp
        src/ui/ScoreCanvas.h
        src/ui/ScoreCanvas.cpp
        src/ui/TrackToolBar.h
        src/ui/TrackToolBar.cpp
        src/ui/UiPreferences.h
        src/ui/UiPreferences.cpp
    )

    add_executable(TabGroove ${TABGROOVE_UI_SOURCES})
    target_include_directories(TabGroove PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(TabGroove PRIVATE tabgroove_core Qt6::Widgets)
endif()
