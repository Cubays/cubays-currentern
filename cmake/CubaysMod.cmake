# CubaysMod.cmake - build rules shared by every mod (they live outside this tree, in ../mods).
#
#   include(<Cubays>/cmake/CubaysMod.cmake)
#   cubays_add_mod(<id> SOURCES src/a.cpp ... [LIBS user32 ...])
#
# Reads mod.json next to the calling CMakeLists.txt ("version", optional "dll"), builds
# <id>.dll with the same ABI settings the loader uses, and stages
#   ${CUBAYS_MODS_DIST}/<id>/            mod.json, <dll>, README.md, skin/ (if present)
#   ${CUBAYS_MODS_DIST}/<id>-<ver>.zip   the same folder zipped, ready for "Install .zip"
# CUBAYS_MODS_DIST defaults to <top-level source dir>/dist.

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Cubays mods target Cubase on Windows x64 and must be built with MSVC x64 "
                      "(Cubase's C++ ABI: MSVC STL, /MD, release iterator layout).")
endif()

get_filename_component(CUBAYS_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT CUBAYS_MODS_DIST)
  set(CUBAYS_MODS_DIST "${CMAKE_SOURCE_DIR}/dist")
endif()

if(NOT TARGET cubays_sdk)
  add_library(cubays_sdk INTERFACE)
  target_include_directories(cubays_sdk INTERFACE "${CUBAYS_ROOT}/sdk/include")
endif()

# Debug info is /Z7 (below). CMake's own Debug / RelWithDebInfo flags carry /Zi, and cl warns (D9025) when both
# are given: that note went to stderr and aborted build-mod.ps1 under PowerShell 5.1 once its output was redirected.
foreach(cfg DEBUG RELWITHDEBINFO)
  foreach(lang C CXX)
    string(REGEX REPLACE "/Z[iI]" "" CMAKE_${lang}_FLAGS_${cfg} "${CMAKE_${lang}_FLAGS_${cfg}}")
  endforeach()
endforeach()

function(cubays_add_mod id)
  cmake_parse_arguments(M "" "" "SOURCES;LIBS" ${ARGN})
  if(NOT M_SOURCES)
    message(FATAL_ERROR "cubays_add_mod(${id}): SOURCES is required")
  endif()

  set(dir "${CMAKE_CURRENT_SOURCE_DIR}")
  file(READ "${dir}/mod.json" manifest)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${dir}/mod.json")   # version / dll come from it
  string(JSON ver GET "${manifest}" version)
  string(JSON dll ERROR_VARIABLE no_dll GET "${manifest}" dll)
  if(no_dll OR NOT dll)
    set(dll "${id}.dll")
  endif()
  string(REGEX REPLACE "\\.dll$" "" outname "${dll}")

  add_library(${id} SHARED ${M_SOURCES})
  target_link_libraries(${id} PRIVATE cubays_sdk ${M_LIBS})
  set_target_properties(${id} PROPERTIES
    OUTPUT_NAME "${outname}"
    CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
    MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")   # same CRT as Cubase (dynamic ucrt)
  target_compile_definitions(${id} PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _ITERATOR_DEBUG_LEVEL=0
    _WIN32_WINNT=0x0A00 WINVER=0x0A00 NTDDI_VERSION=0x0A00000C _CRT_SECURE_NO_WARNINGS)
  target_compile_options(${id} PRIVATE /utf-8 /W3 /permissive- /Z7)
  target_link_options(${id} PRIVATE /DEBUG /OPT:REF /OPT:ICF)

  # The staged files are link inputs too: editing only mod.json / README.md / skin relinks the DLL
  # as well, so the DLL, its staged copy and the zip always come from the same sources.
  file(GLOB_RECURSE staged CONFIGURE_DEPENDS LIST_DIRECTORIES false "${dir}/skin/*")
  if(EXISTS "${dir}/README.md")
    list(APPEND staged "${dir}/README.md")
  endif()
  set_property(TARGET ${id} APPEND PROPERTY LINK_DEPENDS "${dir}/mod.json" ${staged})

  set(out "${CUBAYS_MODS_DIST}/${id}")
  set(cmds
    COMMAND ${CMAKE_COMMAND} -E make_directory "${out}"
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${id}> "${out}/"
    COMMAND ${CMAKE_COMMAND} -E copy "${dir}/mod.json" "${out}/")
  if(EXISTS "${dir}/README.md")
    list(APPEND cmds COMMAND ${CMAKE_COMMAND} -E copy "${dir}/README.md" "${out}/")
  endif()
  if(IS_DIRECTORY "${dir}/skin")
    list(APPEND cmds COMMAND ${CMAKE_COMMAND} -E copy_directory "${dir}/skin" "${out}/skin")
  endif()
  list(APPEND cmds
    COMMAND ${CMAKE_COMMAND} -E chdir "${CUBAYS_MODS_DIST}"
            ${CMAKE_COMMAND} -E tar cf "${CUBAYS_MODS_DIST}/${id}-${ver}.zip" --format=zip "${id}")
  # A target of its own (not POST_BUILD of the DLL): it runs on every build, so a change to mod.json,
  # README.md or skin/ alone is staged too. build-mod.ps1 -Mod builds both ${id} and ${id}-stage.
  add_custom_target(${id}-stage ALL ${cmds} COMMENT "Staging ${id} ${ver}")
  add_dependencies(${id}-stage ${id})
endfunction()
