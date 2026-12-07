cmake_minimum_required(VERSION 3.20)
project(DS_Studio LANGUAGES CXX)

# On Windows and macOS `cmake --install` (and the package-gui target) fills <source>/out instead of a system folder.
if((WIN32 OR APPLE) AND CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  set(CMAKE_INSTALL_PREFIX "${CMAKE_SOURCE_DIR}/out" CACHE PATH "Install prefix" FORCE)
endif()

# Compiler cache: a rebuild after a branch switch, a clean or a fresh clone recompiles only what actually changed.
# Used automatically when ccache is installed (not with MSVC); pass -DDS_STUDIO_CCACHE=OFF to opt out.
option(DS_STUDIO_CCACHE "Use ccache when it is installed" ON)
if(DS_STUDIO_CCACHE AND NOT MSVC AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
  find_program(DS_STUDIO_CCACHE_PROGRAM ccache)
  if(DS_STUDIO_CCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER "${DS_STUDIO_CCACHE_PROGRAM}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${DS_STUDIO_CCACHE_PROGRAM}")
    message(STATUS "Compiler cache: ${DS_STUDIO_CCACHE_PROGRAM}")
  endif()
endif()

option(DS_STUDIO_SANITIZERS "Enable address and undefined behavior sanitizers" OFF)

function(ds_studio_configure target)
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    target_compile_definitions(${target} PRIVATE _USE_MATH_DEFINES NOMINMAX)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
  if(DS_STUDIO_SANITIZERS)
    if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
      message(FATAL_ERROR "DS_STUDIO_SANITIZERS requires Clang or GCC")
    endif()
    target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(${target} PRIVATE -fsanitize=address,undefined)
  endif()
endfunction()

add_library(ds_studio_core STATIC
  src/sdat_catalog.cpp
  src/sequence_inputs.cpp
  src/sequence_player.cpp
  src/stream_decoder.cpp
  src/piano_roll.cpp
)
target_compile_features(ds_studio_core PUBLIC cxx_std_17)
target_include_directories(ds_studio_core PUBLIC src)
ds_studio_configure(ds_studio_core)

# Live output through the vendored miniaudio (third_party/miniaudio); nothing else links it.
add_library(ds_studio_playback STATIC src/playback.cpp src/miniaudio_impl.cpp)
target_link_libraries(ds_studio_playback PUBLIC ds_studio_core)
target_include_directories(ds_studio_playback SYSTEM PRIVATE third_party/miniaudio)
if(APPLE)
  target_link_libraries(ds_studio_playback PUBLIC "-framework CoreFoundation" "-framework CoreAudio"
                        "-framework AudioToolbox")
elseif(UNIX)
  target_link_libraries(ds_studio_playback PUBLIC pthread dl m)
endif()
ds_studio_configure(ds_studio_playback)
# miniaudio is third-party code: it keeps its own warnings policy.
set_source_files_properties(src/miniaudio_impl.cpp PROPERTIES COMPILE_OPTIONS "-w")
if(MSVC)
  set_source_files_properties(src/miniaudio_impl.cpp PROPERTIES COMPILE_OPTIONS "/w")
endif()

add_library(ds_studio_export STATIC src/audio_output.cpp src/render_wav.cpp src/export_midi.cpp
  src/export_sf2.cpp)
target_link_libraries(ds_studio_export PUBLIC ds_studio_core)
ds_studio_configure(ds_studio_export)

add_executable(ds-studio main.cpp src/catalog_json.cpp)
set_target_properties(ds-studio PROPERTIES OUTPUT_NAME ntrsnd-studio)
target_link_libraries(ds-studio PRIVATE ds_studio_export ds_studio_playback)
ds_studio_configure(ds-studio)

# The window: optional, needs Qt 6.5+ (Quick for the window, Widgets for the file dialogs, Test for its tests).
option(DS_STUDIO_GUI "Build the Qt Quick window (Nitro Sound Studio.app) when Qt 6 is found" ON)
if(DS_STUDIO_GUI)
  find_package(Qt6 6.5 QUIET COMPONENTS Core Gui Widgets Qml Quick Test)
  if(Qt6_FOUND)
    set(DS_STUDIO_HAVE_GUI ON)
  else()
    message(STATUS "Qt 6 not found: the window (DS_STUDIO_GUI) is not built")
  endif()
endif()

include(CTest)
if(BUILD_TESTING)
  find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
  add_test(NAME sdat_catalog
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/catalog_test.py"
            "$<TARGET_FILE:ds-studio>")
  add_test(NAME sequence_render
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/render_test.py"
            "$<TARGET_FILE:ds-studio>")
  add_test(NAME audio_exports
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/export_test.py"
            "$<TARGET_FILE:ds-studio>")
  add_test(NAME streams_rolls_playback
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/stream_roll_test.py"
            "$<TARGET_FILE:ds-studio>")
endif()

# After the test registrations so the GUI tests can use the same Python interpreter.
if(DS_STUDIO_HAVE_GUI)
  add_subdirectory(src/gui)
endif()
