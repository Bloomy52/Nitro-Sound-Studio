cmake_minimum_required(VERSION 3.20)
project(DS_Studio LANGUAGES CXX)

option(DS_STUDIO_SANITIZERS "Enable address and undefined behavior sanitizers" OFF)

function(ds_studio_configure target)
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4)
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

add_executable(ds-studio main.cpp src/catalog_json.cpp src/audio_output.cpp src/render_wav.cpp
  src/export_midi.cpp src/export_sf2.cpp)
target_link_libraries(ds-studio PRIVATE ds_studio_core)
ds_studio_configure(ds-studio)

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
endif()
