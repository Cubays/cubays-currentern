cmake_minimum_required(VERSION 3.21)
project(currentern LANGUAGES CXX)

if(NOT CUBAYS_ROOT)
  set(CUBAYS_ROOT "${CMAKE_CURRENT_LIST_DIR}" CACHE PATH "Folder with cmake/CubaysMod.cmake and sdk/ (this repository)")
endif()
include("${CUBAYS_ROOT}/cmake/CubaysMod.cmake")

cubays_add_mod(currentern
  SOURCES
    src/currentern.cpp
    src/follows_event.cpp
    src/sizing_tip.cpp
    src/highlight.cpp
    src/tie_guard.cpp
    src/currentern_logic.cpp
    src/cubase/touchpoints.cpp
    src/cubase/paint.cpp
    src/cubase/event_resize.cpp
    src/cubase/pattern.cpp
    src/cubase/pattern_editor.cpp
  LIBS user32)

# Standalone pure-logic self-test (zero Cubase dependency). It also checks that cubase.json (the touchpoint table in the
# MODS.md "Merge-ready internals" form) equals what src/cubase/touchpoints.cpp gives.
# Build & run: cmake --build mods/build --target currentern-selftest && mods/build/currentern/currentern-selftest.exe
add_executable(currentern-selftest EXCLUDE_FROM_ALL
  src/currentern_logic.cpp
  src/cubase/touchpoints.cpp
  src/cubase/touchpoints_json.cpp
  tests/currentern_selftest.cpp
)
target_include_directories(currentern-selftest PRIVATE src)
target_link_libraries(currentern-selftest PRIVATE cubays_sdk)
set_target_properties(currentern-selftest PROPERTIES
  CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
  MSVC_RUNTIME_LIBRARY "MultiThreadedDLL"
)
target_compile_definitions(currentern-selftest PRIVATE _ITERATOR_DEBUG_LEVEL=0
  "CUBASE_JSON_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/cubase.json\"")
target_compile_options(currentern-selftest PRIVATE /utf-8 /W3 /permissive-)

# Writes or checks cubase.json from the table: currentern-cubase-json --write <path> | --check <path>
# Build: cmake --build build --target currentern-cubase-json
add_executable(currentern-cubase-json EXCLUDE_FROM_ALL
  tests/cubase_json_tool.cpp
  src/cubase/touchpoints.cpp
  src/cubase/touchpoints_json.cpp
)
target_include_directories(currentern-cubase-json PRIVATE src)
target_link_libraries(currentern-cubase-json PRIVATE cubays_sdk)
set_target_properties(currentern-cubase-json PROPERTIES
  CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
  MSVC_RUNTIME_LIBRARY "MultiThreadedDLL"
)
target_compile_definitions(currentern-cubase-json PRIVATE _ITERATOR_DEBUG_LEVEL=0)
target_compile_options(currentern-cubase-json PRIVATE /utf-8 /W3 /permissive-)
