cmake_minimum_required(VERSION 3.21)
project(currentern LANGUAGES CXX)

if(NOT CUBAYS_ROOT)
  set(CUBAYS_ROOT "${CMAKE_CURRENT_LIST_DIR}" CACHE PATH "Folder with cmake/CubaysMod.cmake and sdk/ (this repository)")
endif()
include("${CUBAYS_ROOT}/cmake/CubaysMod.cmake")

cubays_add_mod(currentern
  SOURCES
    src/currentern.cpp
    src/caps.cpp
    src/selection.cpp
    src/paint_opt.cpp
    src/playback_opt.cpp
    src/follows_event.cpp
    src/sizing_tip.cpp
    src/highlight.cpp
    src/tie_guard.cpp
  LIBS user32)
