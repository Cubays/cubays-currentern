# CubaysMod.cmake - build rules shared by every mod (they live outside this tree, in ../mods).
#
#   include(<Cubays>/cmake/CubaysMod.cmake)
#   cubays_add_mod(<id> SOURCES src/a.cpp ... [LIBS user32 ...])
#
# Reads mod.json next to the calling CMakeLists.txt ("id", "version", optional "dll" / "cubase"),
# builds <id>.dll with the same ABI settings the loader uses, and stages
#   ${CUBAYS_MODS_DIST}/<id>/            mod.json, <dll>, README.md, CHANGELOG.md, CHANGELOG.zh-CN.md, skin/ and docs/ (if present)
#   ${CUBAYS_MODS_DIST}/<id>-<ver>.zip   the same folder zipped, ready for "Install .zip"
# CUBAYS_MODS_DIST defaults to <top-level source dir>/dist.

# Script-mode helper (invoked by ${id}-stage): remove stale ${id}-<ver>.zip archives in dist/
# without touching sibling mods whose id shares the same prefix (e.g. foo vs foo-2 or foo-2.0 or foo-bar).
if(DEFINED CUBAYS_CLEAN_ZIPS_DIR AND DEFINED CUBAYS_CLEAN_ZIPS_ID)
  file(GLOB _zips LIST_DIRECTORIES false "${CUBAYS_CLEAN_ZIPS_DIR}/*.zip")
  string(REGEX REPLACE "([][+.*()^$?|\\\\])" "\\\\\\1" _id_re "${CUBAYS_CLEAN_ZIPS_ID}")
  foreach(_z IN LISTS _zips)
    get_filename_component(_name "${_z}" NAME)
    if(_name MATCHES "^${_id_re}-v?[0-9]+\\.[0-9]+(\\.[0-9]+)*(-[A-Za-z][A-Za-z0-9._-]*)?\\.zip$")
      file(REMOVE "${_z}")
    endif()
  endforeach()
  if(DEFINED CUBAYS_CLEAN_ZIPS_CUR AND EXISTS "${CUBAYS_CLEAN_ZIPS_DIR}/${CUBAYS_CLEAN_ZIPS_CUR}")
    file(REMOVE "${CUBAYS_CLEAN_ZIPS_DIR}/${CUBAYS_CLEAN_ZIPS_CUR}")
  endif()
  return()
endif()

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Cubays mods target Cubase on Windows x64 and must be built with MSVC x64 "
                      "(Cubase's C++ ABI: MSVC STL, /MD, release iterator layout).")
endif()

set(_CUBAYS_MOD_CMAKE_FILE "${CMAKE_CURRENT_LIST_FILE}")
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
  if(NOT EXISTS "${dir}/mod.json")
    message(FATAL_ERROR "cubays_add_mod(${id}): missing ${dir}/mod.json")
  endif()
  if(NOT id MATCHES "^[A-Za-z0-9_-][A-Za-z0-9._-]*$" OR id STREQUAL "cubays" OR id STREQUAL "ui")
    message(FATAL_ERROR "cubays_add_mod(${id}): invalid or reserved mod id")
  endif()
  file(READ "${dir}/mod.json" manifest)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${dir}/mod.json")   # id / version / dll / cubase come from it
  string(JSON mid_type ERROR_VARIABLE no_id TYPE "${manifest}" id)
  if(no_id OR NOT mid_type STREQUAL "STRING")
    message(FATAL_ERROR "cubays_add_mod(${id}): mod.json must define a string \"id\"")
  endif()
  string(JSON mid GET "${manifest}" id)
  if(NOT mid STREQUAL "${id}")
    message(FATAL_ERROR "cubays_add_mod(${id}): mod.json \"id\" (\"${mid}\") does not match target id \"${id}\"")
  endif()
  string(JSON ver_type ERROR_VARIABLE no_ver TYPE "${manifest}" version)
  if(no_ver OR NOT ver_type STREQUAL "STRING")
    message(FATAL_ERROR "cubays_add_mod(${id}): mod.json must define a string \"version\"")
  endif()
  string(JSON ver GET "${manifest}" version)
  if(NOT ver OR ver MATCHES "[/\\\\]")
    message(FATAL_ERROR "cubays_add_mod(${id}): mod.json \"version\" (\"${ver}\") is empty or contains path separators")
  endif()
  string(JSON dll_type ERROR_VARIABLE no_dll TYPE "${manifest}" dll)
  if(NOT no_dll)
    if(NOT dll_type STREQUAL "STRING")
      message(FATAL_ERROR "cubays_add_mod(${id}): mod.json \"dll\" must be a string")
    endif()
    string(JSON dll GET "${manifest}" dll)
    if(NOT dll)
      set(dll "${id}.dll")
    elseif(dll MATCHES "[/\\\\]" OR dll MATCHES "\\.\\." OR NOT dll MATCHES "\\.dll$")
      message(FATAL_ERROR "cubays_add_mod(${id}): mod.json \"dll\" (\"${dll}\") must be a plain .dll filename")
    endif()
  else()
    set(dll "${id}.dll")
  endif()
  string(JSON cub_type ERROR_VARIABLE no_cub TYPE "${manifest}" cubase)
  if(NOT no_cub)
    if(NOT cub_type STREQUAL "ARRAY")
      message(FATAL_ERROR "cubays_add_mod(${id}): mod.json \"cubase\" must be an array of version strings")
    endif()
    string(JSON cub_len LENGTH "${manifest}" cubase)
    if(cub_len GREATER 0)
      math(EXPR cub_last "${cub_len} - 1")
      foreach(ci RANGE 0 ${cub_last})
        string(JSON ce_type TYPE "${manifest}" cubase ${ci})
        if(NOT ce_type STREQUAL "STRING")
          message(FATAL_ERROR "cubays_add_mod(${id}): mod.json \"cubase\"[${ci}] must be a string")
        endif()
        string(JSON ce GET "${manifest}" cubase ${ci})
        if(NOT ce MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+(\\.[0-9]+)?$")
          message(FATAL_ERROR "cubays_add_mod(${id}): mod.json \"cubase\"[${ci}] (\"${ce}\") must be major.minor.patch[.build]")
        endif()
      endforeach()
    endif()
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
  # No build-machine path in the DLL: the debug directory names only the PDB file (the PDB itself is still written next to the
  # DLL; a debugger finds it there or on its symbol path), and __FILE__ is cut at the source, SDK and build folders.
  # /PDBALTPATH takes the name spelled out because the NMake generator writes the linker's %_PDB% as %%_PDB%%.
  foreach(_dir "${dir}" "${CUBAYS_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_options(${id} PRIVATE $<$<COMPILE_LANGUAGE:C,CXX>:/d1trimfile:${_dir}/>)
  endforeach()
  target_link_options(${id} PRIVATE /DEBUG /OPT:REF /OPT:ICF /PDBALTPATH:$<TARGET_PDB_FILE_NAME:${id}>)

  # The staged files are link inputs too: editing only mod.json / README.md / a CHANGELOG / skin / docs relinks the DLL
  # as well, so the DLL, its staged copy and the zip always come from the same sources.
  file(GLOB_RECURSE staged CONFIGURE_DEPENDS LIST_DIRECTORIES false "${dir}/skin/*" "${dir}/docs/*")
  if(EXISTS "${dir}/README.md")
    list(APPEND staged "${dir}/README.md")
  endif()
  # The changelogs travel with the mod: Settings > Mods shows them (core 1.0.0), the release zip must carry both.
  foreach(_cl CHANGELOG.md CHANGELOG.zh-CN.md)
    if(EXISTS "${dir}/${_cl}")
      list(APPEND staged "${dir}/${_cl}")
    endif()
  endforeach()
  set_property(TARGET ${id} APPEND PROPERTY LINK_DEPENDS "${dir}/mod.json" ${staged})

  set(out "${CUBAYS_MODS_DIST}/${id}")
  # Refuse staging into an installed Cubays profile (%APPDATA%\Cubays\* or an instance's AppData\Roaming\Cubays\*):
  # ${id}-stage-prep removes ${out} before copying, so an installed mods folder must never be used as CUBAYS_MODS_DIST.
  get_filename_component(_dist_abs "${CUBAYS_MODS_DIST}" ABSOLUTE)
  string(REPLACE "\\" "/" _dist_low "${_dist_abs}")
  string(REGEX REPLACE "/+$" "" _dist_low "${_dist_low}")
  string(TOLOWER "${_dist_low}" _dist_low)
  if(_dist_low MATCHES "/appdata/(roaming|local)/cubays($|/)")
    message(FATAL_ERROR "cubays_add_mod(${id}): CUBAYS_MODS_DIST (\"${CUBAYS_MODS_DIST}\") points inside an installed Cubays profile; refused")
  endif()
  if(DEFINED ENV{APPDATA} AND NOT "$ENV{APPDATA}" STREQUAL "")
    get_filename_component(_appdata_cub "$ENV{APPDATA}/Cubays" ABSOLUTE)
    string(REPLACE "\\" "/" _appdata_low "${_appdata_cub}")
    string(REGEX REPLACE "/+$" "" _appdata_low "${_appdata_low}")
    string(TOLOWER "${_appdata_low}" _appdata_low)
    string(REGEX REPLACE "([][+.*()^$?|\\\\])" "\\\\\\1" _appdata_re "${_appdata_low}")
    if(_dist_low STREQUAL "${_appdata_low}" OR _dist_low MATCHES "^${_appdata_re}/")
      message(FATAL_ERROR "cubays_add_mod(${id}): CUBAYS_MODS_DIST (\"${CUBAYS_MODS_DIST}\") points inside %APPDATA%\\Cubays; refused")
    endif()
  endif()
  # Clean ${out} in a dedicated prep target so mods with extra asset targets (e.g. terminal-assets)
  # can depend on ${id}-stage-prep and stage into the fresh folder before ${id}-stage zips it.
  add_custom_target(${id}-stage-prep
    COMMAND ${CMAKE_COMMAND} -E remove_directory "${out}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${out}")
  set(cmds
    COMMAND ${CMAKE_COMMAND} -E make_directory "${out}"
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${id}> "${out}/"
    COMMAND ${CMAKE_COMMAND} -E copy "${dir}/mod.json" "${out}/")
  if(EXISTS "${dir}/README.md")
    list(APPEND cmds COMMAND ${CMAKE_COMMAND} -E copy "${dir}/README.md" "${out}/")
  endif()
  foreach(_cl CHANGELOG.md CHANGELOG.zh-CN.md)
    if(EXISTS "${dir}/${_cl}")
      list(APPEND cmds COMMAND ${CMAKE_COMMAND} -E copy "${dir}/${_cl}" "${out}/")
    endif()
  endforeach()
  if(IS_DIRECTORY "${dir}/skin")
    list(APPEND cmds COMMAND ${CMAKE_COMMAND} -E copy_directory "${dir}/skin" "${out}/skin")
  endif()
  # The intro page (docs/index.html + media/) travels with the mod: Settings > Mods offers it as "Introduction" (core 1.0.0), and
  # dist, installs, the release zip and updates all carry it.
  if(IS_DIRECTORY "${dir}/docs")
    list(APPEND cmds COMMAND ${CMAKE_COMMAND} -E copy_directory "${dir}/docs" "${out}/docs")
  endif()
  list(APPEND cmds
    COMMAND ${CMAKE_COMMAND}
            "-DCUBAYS_CLEAN_ZIPS_DIR=${CUBAYS_MODS_DIST}"
            "-DCUBAYS_CLEAN_ZIPS_ID=${id}"
            "-DCUBAYS_CLEAN_ZIPS_CUR=${id}-${ver}.zip"
            -P "${_CUBAYS_MOD_CMAKE_FILE}"
    COMMAND ${CMAKE_COMMAND} -E chdir "${CUBAYS_MODS_DIST}"
            ${CMAKE_COMMAND} -E tar cf "${CUBAYS_MODS_DIST}/${id}-${ver}.zip" --format=zip "${id}")
  # A target of its own (not POST_BUILD of the DLL): it runs on every build, so a change to mod.json,
  # README.md, a CHANGELOG, skin/ or docs/ alone is staged too. build-mod.ps1 -Mod builds both ${id} and ${id}-stage.
  add_custom_target(${id}-stage ALL ${cmds} COMMENT "Staging ${id} ${ver}")
  add_dependencies(${id}-stage ${id} ${id}-stage-prep)
  # The prep empties ${out}: only after the DLL and what it depends on (a parallel generator would start it at once and a
  # failed build would have lost the staged mod).
  add_dependencies(${id}-stage-prep ${id})
endfunction()
