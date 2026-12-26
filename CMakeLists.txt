# Template: CMake + Dear ImGui + WebGPU + GLM
# Native: NuGet GLFW + FetchContent WebGPU-distribution (wgpu-native or Dawn).
# Emscripten: emdawnwebgpu (requires emsdk >= 4.0.10).
cmake_minimum_required(VERSION 3.22.0 FATAL_ERROR)
project(flightsim)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/")

# Detect Emscripten early (toolchain sets EMSCRIPTEN=1; also match em++ paths).
if(EMSCRIPTEN OR CMAKE_CXX_COMPILER MATCHES "em\\+\\+")
  set(EMSCRIPTEN_BUILD TRUE)
  set(CMAKE_CXX_COMPILER_ID "Emscripten")
  message(STATUS "C++ compiler: Emscripten")
else()
  message(STATUS "C++ compiler: ${CMAKE_CXX_COMPILER_ID}")
endif()

set(BINARY_DIR ${${PROJECT_NAME}_BINARY_DIR})
set(GLFW_VERSION "3.3.0.1")

# Default native WebGPU backend: precompiled wgpu-native (fast). Use DAWN for richer diagnostics.
# Under emcmake, force EMDAWNWEBGPU (browser implementation + Dawn port).
if(EMSCRIPTEN OR EMSCRIPTEN_BUILD OR CMAKE_CXX_COMPILER_ID STREQUAL "Emscripten")
  set(WEBGPU_BACKEND "EMDAWNWEBGPU" CACHE STRING "WebGPU backend" FORCE)
else()
  set(WEBGPU_BACKEND "WGPU" CACHE STRING "WebGPU backend: WGPU or DAWN")
endif()
set(WEBGPU_BUILD_FROM_SOURCE OFF CACHE BOOL "Build Dawn from source instead of using precompiled binaries")

# Native Windows: NuGet GLFW when not using a toolchain file.
if(MSVC_VERSION AND NOT CMAKE_TOOLCHAIN_FILE AND NOT EMSCRIPTEN_BUILD)
  find_program(NUGET nuget)
  if(NOT NUGET)
    message(FATAL_ERROR "Cannot find nuget.\nInstall with e.g. choco install nuget.commandline")
  endif()
  execute_process(COMMAND ${NUGET} install glfw -Version ${GLFW_VERSION}
    -OutputDirectory "${CMAKE_BINARY_DIR}/thirdParty")
endif()

include(FetchContent)
FetchContent_Declare(
  webgpu
  GIT_REPOSITORY https://github.com/eliemichel/WebGPU-distribution
  GIT_TAG        v0.3.0-gamma
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(webgpu)

# Esri LERC (elevation tile decode) - static lib for native + emscripten.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build shared libs" FORCE)
FetchContent_Declare(
  lerc
  GIT_REPOSITORY https://github.com/Esri/lerc.git
  GIT_TAG        v4.2.0
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(lerc)
if(TARGET Lerc)
  target_compile_definitions(Lerc PUBLIC LERC_STATIC)
endif()

# SQLite amalgamation (native persistent tile cache). WASM uses Cache Storage instead.
if(NOT EMSCRIPTEN_BUILD)
  FetchContent_Declare(
    sqlite_amalgamation
    URL https://www.sqlite.org/2026/sqlite-amalgamation-3530400.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  # 3.28+ MakeAvailable populates URL zips with no CMakeLists.txt.
  if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.28")
    FetchContent_MakeAvailable(sqlite_amalgamation)
  else()
    FetchContent_GetProperties(sqlite_amalgamation)
    if(NOT sqlite_amalgamation_POPULATED)
      FetchContent_Populate(sqlite_amalgamation)
    endif()
  endif()
  add_library(sqlite3 STATIC "${sqlite_amalgamation_SOURCE_DIR}/sqlite3.c")
  target_include_directories(sqlite3 PUBLIC "${sqlite_amalgamation_SOURCE_DIR}")
  target_compile_definitions(sqlite3 PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_DQS=0
    SQLITE_DEFAULT_MEMSTATUS=0)
  if(MSVC)
    target_compile_options(sqlite3 PRIVATE /W0)
  else()
    target_compile_options(sqlite3 PRIVATE -w)
  endif()
  set_target_properties(sqlite3 PROPERTIES
    C_STANDARD 99
    POSITION_INDEPENDENT_CODE ON)
endif()

set(IMGUI_SRCS
  third_party/imgui/imgui.cpp
  third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp
  third_party/imgui/imgui_widgets.cpp
  third_party/imgui/imgui_demo.cpp
  third_party/imgui/imgui_impl_glfw.cpp
  third_party/imgui/imgui_impl_wgpu.cpp
)

# All project sources under src/ (main.cpp is the app entry; rest go in flightsim_lib).
file(GLOB_RECURSE _flightsim_src_cpp_abs CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.cpp")
file(GLOB_RECURSE _flightsim_src_h_abs CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.h")
set(FLIGHTSIM_SRC_CPP)
set(FLIGHTSIM_SRC_H)
set(FLIGHTSIM_SRC_MAIN)
foreach(_f ${_flightsim_src_cpp_abs})
  file(RELATIVE_PATH _rel "${CMAKE_SOURCE_DIR}" "${_f}")
  if(_rel MATCHES "(^|[/\\\\])main\\.cpp$")
    set(FLIGHTSIM_SRC_MAIN "${_rel}")
  else()
    list(APPEND FLIGHTSIM_SRC_CPP "${_rel}")
  endif()
endforeach()
foreach(_f ${_flightsim_src_h_abs})
  file(RELATIVE_PATH _rel "${CMAKE_SOURCE_DIR}" "${_f}")
  list(APPEND FLIGHTSIM_SRC_H "${_rel}")
endforeach()

set(LIB_SRCS
  ${FLIGHTSIM_SRC_CPP}
  ${IMGUI_SRCS}
)

set(APP_INCLUDE_DIRS
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/third_party
  ${CMAKE_SOURCE_DIR}/third_party/imgui
  ${CMAKE_SOURCE_DIR}/third_party/glm
  ${CMAKE_SOURCE_DIR}/third_party/stb
  ${lerc_SOURCE_DIR}/src/LercLib/include
)

set(APP_COMPILE_DEFS
  GLM_ENABLE_EXPERIMENTAL
  GLM_FORCE_RADIANS
  NOMINMAX
  WIN32_LEAN_AND_MEAN
  _CRT_SECURE_NO_WARNINGS
  LERC_STATIC
  # Dev fallback so native finds DroidSans even when cwd is not the exe dir.
  "EMGUI_FONT_DIR=\"${CMAKE_SOURCE_DIR}/third_party/imgui/fonts\""
  # Dev fallback so native finds data/basemaps.json even when cwd is not the exe dir.
  "EMGUI_DATA_DIR=\"${CMAKE_SOURCE_DIR}/data\""
)

# Map WebGPU-distribution backend -> Dear ImGui wgpu backend define
if(EMSCRIPTEN_BUILD)
  # emdawnwebgpu (default under emcmake with WebGPU-distribution v0.3+)
  list(APPEND APP_COMPILE_DEFS IMGUI_IMPL_WEBGPU_BACKEND_DAWN)
elseif(WEBGPU_BACKEND STREQUAL "DAWN")
  list(APPEND APP_COMPILE_DEFS IMGUI_IMPL_WEBGPU_BACKEND_DAWN)
else()
  list(APPEND APP_COMPILE_DEFS IMGUI_IMPL_WEBGPU_BACKEND_WGPU)
endif()

source_group("imgui" FILES ${IMGUI_SRCS})
# IDE filter: every *.cpp / *.h under src/ (keeps Solution Explorer in sync with the tree).
source_group(TREE "${CMAKE_SOURCE_DIR}/src" PREFIX "src" FILES ${_flightsim_src_cpp_abs} ${_flightsim_src_h_abs})

# ---------------------------------------------------------------------------
# Emscripten (WebAssembly / WebGPU via emdawnwebgpu)
# ---------------------------------------------------------------------------
if(CMAKE_CXX_COMPILER_ID STREQUAL "Emscripten")
  if(EMSCRIPTEN_VERSION VERSION_LESS "4.0.10")
    message(FATAL_ERROR
      "flightsim requires Emscripten >= 4.0.10 for emdawnwebgpu "
      "(found ${EMSCRIPTEN_VERSION}). Upgrade emsdk, e.g.:\n"
      "  cd C:\\src\\emsdk\n"
      "  .\\emsdk install latest\n"
      "  .\\emsdk activate latest\n"
      "  . .\\emsdk_env.ps1")
  endif()

  set(CMAKE_EXECUTABLE_SUFFIX ".html")
  # WebGPU port flags come from the `webgpu` target (EMDAWNWEBGPU). GLFW via contrib port.
  set(EMGUI_EMSCRIPTEN_GLFW3 "--use-port=contrib.glfw3" CACHE STRING "Emscripten GLFW port")

  set(_em_common_link
    "${EMGUI_EMSCRIPTEN_GLFW3}"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sNO_EXIT_RUNTIME=0"
    # emdawn WaitAny (RequestAdapter/Device) needs async imports. Required for browser.
    # (JSPI is faster to link but still experimental / not everywhere.)
    "-sASYNCIFY=1"
    # Tile HTTP: Web Workers + fetch (Http_client). No pthreads / -sFETCH.
    "-sEXPORTED_RUNTIME_METHODS=['UTF8ToString']"
    # "flag=value" (not "flag" "value") so CMake doesn't collapse the two identical "--preload-file"
    # list entries down to a single flag (leaving both paths glued to it, which broke em++'s parser).
    "--preload-file=${CMAKE_SOURCE_DIR}/third_party/imgui/fonts/DroidSans.ttf@/DroidSans.ttf"
    "--preload-file=${CMAKE_SOURCE_DIR}/data/basemaps.json@/basemaps.json"
    "--preload-file=${CMAKE_SOURCE_DIR}/data/starmap@/starmap"
    "--preload-file=${CMAKE_SOURCE_DIR}/data/osm_buildings@/osm_buildings"
    "--shell-file" "${CMAKE_SOURCE_DIR}/web/shell.html"
  )

  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fexceptions -O3")
    list(APPEND _em_common_link "-sASSERTIONS=0")
  else()
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fexceptions -gsource-map -O0")
    list(APPEND _em_common_link
      "-sASSERTIONS=1"
      "-gsource-map"
      "--source-map-base" "http://localhost:8000/")
  endif()

  add_executable(${PROJECT_NAME} src/main.cpp ${LIB_SRCS})
  target_include_directories(${PROJECT_NAME} PRIVATE ${APP_INCLUDE_DIRS})
  target_compile_definitions(${PROJECT_NAME} PRIVATE ${APP_COMPILE_DEFS})
  target_sources(${PROJECT_NAME} PRIVATE ${FLIGHTSIM_SRC_H})
  set_source_files_properties(${FLIGHTSIM_SRC_H} PROPERTIES HEADER_FILE_ONLY TRUE)
  target_compile_options(${PROJECT_NAME} PRIVATE "${EMGUI_EMSCRIPTEN_GLFW3}")
  target_link_options(${PROJECT_NAME} PRIVATE ${_em_common_link})
  target_link_libraries(${PROJECT_NAME} PRIVATE webgpu Lerc)
  target_copy_webgpu_binaries(${PROJECT_NAME})

# ---------------------------------------------------------------------------
# Native (desktop)
# ---------------------------------------------------------------------------
else()
  set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/modules")

  if(MSVC_VERSION AND NOT CMAKE_TOOLCHAIN_FILE)
    set(GLFW_ROOT_DIR ${BINARY_DIR}/thirdParty/glfw.${GLFW_VERSION}/build/native)
  endif()

  find_package(GLFW3 REQUIRED)

  add_library(${PROJECT_NAME}_lib STATIC ${LIB_SRCS})
  target_include_directories(${PROJECT_NAME}_lib PUBLIC ${APP_INCLUDE_DIRS})
  target_compile_definitions(${PROJECT_NAME}_lib PUBLIC ${APP_COMPILE_DEFS})
  target_sources(${PROJECT_NAME}_lib PRIVATE ${FLIGHTSIM_SRC_H})
  set_source_files_properties(${FLIGHTSIM_SRC_H} PROPERTIES HEADER_FILE_ONLY TRUE)
  target_link_libraries(${PROJECT_NAME}_lib PUBLIC webgpu Lerc sqlite3)

  add_executable(${PROJECT_NAME} ${FLIGHTSIM_SRC_MAIN})
  target_link_libraries(${PROJECT_NAME} PRIVATE ${PROJECT_NAME}_lib)
  target_copy_webgpu_binaries(${PROJECT_NAME})

  if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /EHc /MP)
    target_compile_options(${PROJECT_NAME}_lib PRIVATE /EHc /MP)
    target_link_libraries(${PROJECT_NAME}_lib PUBLIC winhttp)
    set_property(TARGET ${PROJECT_NAME} PROPERTY
      VS_DEBUGGER_WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_CFG_INTDIR})
  endif()

  if(GLFW3_INCLUDE_PATH)
    target_include_directories(${PROJECT_NAME}_lib PUBLIC ${GLFW3_INCLUDE_PATH})
  endif()

  if(NOT MSVC)
    target_link_libraries(${PROJECT_NAME}_lib PUBLIC -Wl,--no-as-needed ${GLFW3_LIBRARY} -Wl,--as-needed)
  else()
    target_link_libraries(${PROJECT_NAME}_lib PUBLIC ${GLFW3_LIBRARY})
  endif()

  if(APPLE)
    target_link_libraries(${PROJECT_NAME}_lib PUBLIC
      "-framework Cocoa" "-framework IOKit" "-framework CoreVideo" "-framework QuartzCore" "-framework Metal")
  endif()

  # Stage DroidSans, basemap catalog, starmap, and OSM buildings next to the executable.
  add_custom_command(
    TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${CMAKE_SOURCE_DIR}/third_party/imgui/fonts/DroidSans.ttf
      $<TARGET_FILE_DIR:${PROJECT_NAME}>/DroidSans.ttf
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${CMAKE_SOURCE_DIR}/data/basemaps.json
      $<TARGET_FILE_DIR:${PROJECT_NAME}>/basemaps.json
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_SOURCE_DIR}/data/starmap
      $<TARGET_FILE_DIR:${PROJECT_NAME}>/starmap
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_SOURCE_DIR}/data/osm_buildings
      $<TARGET_FILE_DIR:${PROJECT_NAME}>/osm_buildings
    COMMENT "Copying DroidSans.ttf, basemaps.json, starmap, and osm_buildings for native run")

  if(MSVC_VERSION AND NOT CMAKE_TOOLCHAIN_FILE)
    set(_runtime_dlls
      ${BINARY_DIR}/thirdParty/glfw.${GLFW_VERSION}/build/native/bin/dynamic/v142/x64/glfw3.dll)
    set(_font_file ${CMAKE_SOURCE_DIR}/third_party/imgui/fonts/DroidSans.ttf)
    set(_basemaps_file ${CMAKE_SOURCE_DIR}/data/basemaps.json)
    set(_starmap_dir ${CMAKE_SOURCE_DIR}/data/starmap)
    set(_osm_buildings_dir ${CMAKE_SOURCE_DIR}/data/osm_buildings)
    foreach(_dll ${_runtime_dlls})
      foreach(_cfg Release RelWithDebInfo MinSizeRel Debug)
        if(EXISTS "${_dll}")
          file(COPY "${_dll}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/${_cfg}")
        endif()
      endforeach()
    endforeach()
    foreach(_cfg Release RelWithDebInfo MinSizeRel Debug)
      if(EXISTS "${_font_file}")
        file(COPY "${_font_file}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/${_cfg}")
      endif()
      if(EXISTS "${_basemaps_file}")
        file(COPY "${_basemaps_file}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/${_cfg}")
      endif()
      if(EXISTS "${_starmap_dir}")
        file(COPY "${_starmap_dir}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/${_cfg}")
      endif()
      if(EXISTS "${_osm_buildings_dir}")
        file(COPY "${_osm_buildings_dir}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/${_cfg}")
      endif()
    endforeach()
  endif()

  # Google Test (native only)
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG release-1.12.1
  )
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)

  enable_testing()

  file(GLOB TEST_SRCS CONFIGURE_DEPENDS "tests/*.cpp" "tests/*.h" "tests/*.inl")
  add_executable(${PROJECT_NAME}_tests ${TEST_SRCS})
  target_include_directories(${PROJECT_NAME}_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
  target_link_libraries(${PROJECT_NAME}_tests
    PRIVATE
      GTest::gtest_main
      GTest::gmock_main
      ${PROJECT_NAME}_lib
  )
  if(MSVC)
    target_compile_options(${PROJECT_NAME}_tests PRIVATE /EHc /MP)
  endif()
  include(GoogleTest)
  gtest_discover_tests(${PROJECT_NAME}_tests)
  target_copy_webgpu_binaries(${PROJECT_NAME}_tests)
endif()

# ---------------------------------------------------------------------------
# IDE filters: non-compiled project files (agents/, docs/, root markers)
# ---------------------------------------------------------------------------
# Attach to the executable always; also to *_lib when the native static lib exists.
set(_emgui_ide_targets ${PROJECT_NAME})
if(TARGET ${PROJECT_NAME}_lib)
  list(APPEND _emgui_ide_targets ${PROJECT_NAME}_lib)
endif()

# agents/ — conventions, drafts, templates (all files; nested folders in Solution Explorer)
file(GLOB_RECURSE EMGUI_AGENTS_FILES CONFIGURE_DEPENDS
  LIST_DIRECTORIES false
  "${CMAKE_SOURCE_DIR}/agents/*")
if(EMGUI_AGENTS_FILES)
  source_group(TREE "${CMAKE_SOURCE_DIR}/agents" PREFIX "agents" FILES ${EMGUI_AGENTS_FILES})
  set(EMGUI_AGENTS_FILES_REL)
  foreach(f ${EMGUI_AGENTS_FILES})
    file(RELATIVE_PATH f_rel "${CMAKE_SOURCE_DIR}" "${f}")
    list(APPEND EMGUI_AGENTS_FILES_REL "${f_rel}")
  endforeach()
  foreach(_t ${_emgui_ide_targets})
    target_sources(${_t} PRIVATE ${EMGUI_AGENTS_FILES_REL})
  endforeach()
  set_source_files_properties(${EMGUI_AGENTS_FILES_REL} PROPERTIES HEADER_FILE_ONLY TRUE)
endif()

# docs/ — style guides and other documentation
file(GLOB_RECURSE EMGUI_DOCS_FILES CONFIGURE_DEPENDS
  LIST_DIRECTORIES false
  "${CMAKE_SOURCE_DIR}/docs/*")
if(EMGUI_DOCS_FILES)
  source_group(TREE "${CMAKE_SOURCE_DIR}/docs" PREFIX "docs" FILES ${EMGUI_DOCS_FILES})
  set(EMGUI_DOCS_FILES_REL)
  foreach(f ${EMGUI_DOCS_FILES})
    file(RELATIVE_PATH f_rel "${CMAKE_SOURCE_DIR}" "${f}")
    list(APPEND EMGUI_DOCS_FILES_REL "${f_rel}")
  endforeach()
  foreach(_t ${_emgui_ide_targets})
    target_sources(${_t} PRIVATE ${EMGUI_DOCS_FILES_REL})
  endforeach()
  set_source_files_properties(${EMGUI_DOCS_FILES_REL} PROPERTIES HEADER_FILE_ONLY TRUE)
endif()

# src/doc: developer markdown for src modules (non-compiled; nested under src\doc in the IDE)
file(GLOB_RECURSE SRC_DOC_FILES CONFIGURE_DEPENDS
  LIST_DIRECTORIES false
  "${CMAKE_SOURCE_DIR}/src/doc/*")
if(SRC_DOC_FILES)
  source_group(TREE "${CMAKE_SOURCE_DIR}/src/doc" PREFIX "src\\doc" FILES ${SRC_DOC_FILES})
  set(SRC_DOC_FILES_REL)
  foreach(f ${SRC_DOC_FILES})
    file(RELATIVE_PATH f_rel "${CMAKE_SOURCE_DIR}" "${f}")
    list(APPEND SRC_DOC_FILES_REL "${f_rel}")
  endforeach()
  foreach(_t ${_emgui_ide_targets})
    target_sources(${_t} PRIVATE ${SRC_DOC_FILES_REL})
  endforeach()
  set_source_files_properties(${SRC_DOC_FILES_REL} PROPERTIES HEADER_FILE_ONLY TRUE)
endif()

# scripts/ — scaffold / format helpers (non-compiled)
file(GLOB_RECURSE EMGUI_SCRIPT_FILES CONFIGURE_DEPENDS
  LIST_DIRECTORIES false
  "${CMAKE_SOURCE_DIR}/scripts/*")
if(EMGUI_SCRIPT_FILES)
  source_group(TREE "${CMAKE_SOURCE_DIR}/scripts" PREFIX "scripts" FILES ${EMGUI_SCRIPT_FILES})
  set(EMGUI_SCRIPT_FILES_REL)
  foreach(f ${EMGUI_SCRIPT_FILES})
    file(RELATIVE_PATH f_rel "${CMAKE_SOURCE_DIR}" "${f}")
    list(APPEND EMGUI_SCRIPT_FILES_REL "${f_rel}")
  endforeach()
  foreach(_t ${_emgui_ide_targets})
    target_sources(${_t} PRIVATE ${EMGUI_SCRIPT_FILES_REL})
  endforeach()
  set_source_files_properties(${EMGUI_SCRIPT_FILES_REL} PROPERTIES HEADER_FILE_ONLY TRUE)
endif()

# Root markers
foreach(_doc README.md agents.md .gitignore .gitattributes .clang-format third_party/imgui/PATCHES.md)
  if(EXISTS ${CMAKE_SOURCE_DIR}/${_doc})
    source_group("" FILES ${CMAKE_SOURCE_DIR}/${_doc})
    foreach(_t ${_emgui_ide_targets})
      target_sources(${_t} PRIVATE ${_doc})
    endforeach()
    set_source_files_properties(${_doc} PROPERTIES HEADER_FILE_ONLY TRUE)
  endif()
endforeach()
