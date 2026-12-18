# =============================================================================
#
#  Snake - Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
#
#  You may distribute this code under the terms of the GNU LGPL license
#  (http://www.gnu.org/licenses/lgpl.html).
#
# =============================================================================

cmake_minimum_required(VERSION 3.21)

project(Snake
    VERSION 2.3.0
    DESCRIPTION "A 3D snake game in modern OpenGL"
    HOMEPAGE_URL "https://www.niceideas.ch"
    LANGUAGES C CXX)

# The version shown by the game and in the package names. Between two
# releases it is the next one with "-SNAPSHOT", as with Maven.
set(SNAKE_VERSION "2.3-SNAPSHOT")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Fully static MSVC runtime: the resulting snake.exe runs without any DLL.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Put the binaries in <build>/bin whatever the generator.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER ${cfg} CFG)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${CFG} ${CMAKE_BINARY_DIR}/bin)
endforeach()

# -----------------------------------------------------------------------------
# Third party libraries (downloaded on first configure, pinned and verified)
# -----------------------------------------------------------------------------
include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

set(GLFW_BUILD_DOCS     OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL        OFF CACHE BOOL "" FORCE)
# X11 works everywhere on Linux (natively or through XWayland) and keeps the
# list of required -dev packages short.
set(GLFW_BUILD_WAYLAND  OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS   OFF CACHE BOOL "" FORCE)

FetchContent_Declare(glfw
    URL      https://github.com/glfw/glfw/releases/download/3.4/glfw-3.4.zip
    URL_HASH SHA256=b5ec004b2712fd08e8861dc271428f048775200a2df719ccf575143ba749a3e9)

# glm is header-only: SOURCE_SUBDIR points to a folder without CMakeLists.txt
# so that it is only downloaded, never added as a sub-project.
FetchContent_Declare(glm
    URL      https://github.com/g-truc/glm/archive/refs/tags/1.0.1.tar.gz
    URL_HASH SHA256=9f3174561fd26904b23f0db5e560971cbf9b3cbda0b280f04d5c379d03bf234c
    SOURCE_SUBDIR do-not-build)

# Sound output (the sounds themselves are synthesized by the game).
FetchContent_Declare(miniaudio
    URL      https://github.com/mackron/miniaudio/archive/refs/tags/0.11.22.tar.gz
    URL_HASH SHA256=bcb07bfb27e6fa94d34da73ba2d5642d4940b208ec2a660dbf4e52e6b7cd492f
    SOURCE_SUBDIR do-not-build)

FetchContent_MakeAvailable(glfw glm miniaudio)

add_library(glm_headers INTERFACE)
target_include_directories(glm_headers SYSTEM INTERFACE ${glm_SOURCE_DIR})
target_compile_definitions(glm_headers INTERFACE GLM_ENABLE_EXPERIMENTAL)

# -----------------------------------------------------------------------------
# Optimized builds (Release, RelWithDebInfo): link-time optimization, and a
# modern instruction set baseline on x86-64 (SSE4.2: every x86-64 processor
# since about 2009, and what Windows 11 requires). Neither changes a result:
# no fast-math, no fused multiply-add.
# -----------------------------------------------------------------------------
option(SNAKE_LTO "Link-time optimization in the optimized builds" ON)
set(SNAKE_ARCH "x86-64-v2" CACHE STRING "Instruction set baseline (GCC, Clang on x86-64; empty: the compiler's default)")
if(SNAKE_LTO AND NOT SNAKE_COVERAGE)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT SNAKE_IPO_OK OUTPUT SNAKE_IPO_WHY LANGUAGES C CXX)
    if(SNAKE_IPO_OK)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)
    else()
        message(STATUS "Link-time optimization not available: ${SNAKE_IPO_WHY}")
    endif()
endif()
if(SNAKE_ARCH AND NOT MSVC AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
    add_compile_options($<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:-march=${SNAKE_ARCH}>)
endif()

# -----------------------------------------------------------------------------
# Common warnings
# -----------------------------------------------------------------------------
function(snake_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8
            /wd4244 /wd4267 /wd4305)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()
endfunction()

# -----------------------------------------------------------------------------
# Options
# -----------------------------------------------------------------------------
option(SNAKE_BUILD_TESTS "Build the unit and integration tests" ${PROJECT_IS_TOP_LEVEL})
option(SNAKE_COVERAGE "Instrument the code for coverage reports (GCC / Clang)" OFF)

# Coverage instrumentation, for the libraries and the tests (not the deps).
function(snake_coverage target)
    if(SNAKE_COVERAGE AND NOT MSVC)
        target_compile_options(${target} PRIVATE --coverage -fprofile-update=atomic)
        target_link_options(${target} PRIVATE --coverage)
    endif()
endfunction()

# Static runtime on Windows: the executables need no DLL besides the system's.
function(snake_static_runtime target)
    if(MINGW)
        target_link_options(${target} PRIVATE -static -static-libgcc
            $<$<CXX_COMPILER_ID:GNU>:-static-libstdc++>)
    endif()
endfunction()

find_package(Threads REQUIRED)

# The code is split in libraries along its layers, so that each one is unit
# tested on its own; only the executable knows about GLFW and the window.

# -----------------------------------------------------------------------------
# Game logic: pure C++, no OpenGL.
# -----------------------------------------------------------------------------
add_library(snake_logic STATIC
    src/game/types.h
    src/game/game.h
    src/game/board.h
    src/game/board.cpp
    src/game/game.cpp
    src/game/autopilot.h
    src/game/autopilot.cpp
    src/game/memory.h
    src/game/memory.cpp)
target_include_directories(snake_logic PUBLIC src)
snake_warnings(snake_logic)
snake_coverage(snake_logic)

# -----------------------------------------------------------------------------
# Rendering: OpenGL 3.3 core through our own loader (no GL library to link:
# the entry points are given by whoever creates the context).
# -----------------------------------------------------------------------------
add_library(snake_render STATIC
    src/render/gl.h
    src/render/gl.cpp
    src/render/shader.h
    src/render/shader.cpp
    src/render/shaders.h
    src/render/shaders.cpp
    src/render/mesh.h
    src/render/mesh.cpp
    src/render/geometry.h
    src/render/geometry.cpp
    src/render/snake_path.h
    src/render/snake_path.cpp
    src/render/camera.h
    src/render/camera.cpp
    src/render/particles.h
    src/render/particles.cpp
    src/render/hud.h
    src/render/hud.cpp
    src/render/renderer.h
    src/render/renderer_internal.h
    src/render/renderer.cpp
    src/render/renderer_world.cpp
    src/render/renderer_life.cpp
    src/render/renderer_snake.cpp
    src/render/renderer_rope.cpp
    src/render/renderer_hud.cpp
    src/render/renderer_scenery.cpp
    src/render/renderer_farm.cpp
    src/render/renderer_weather.cpp
    src/render/scenery.h
    src/render/scenery.cpp
    src/render/farm.h
    src/render/farm.cpp
    src/render/wind.h
    src/render/wind.cpp
    src/render/trees.h
    src/render/trees.cpp
    src/render/terrain.h
    src/render/terrain.cpp
    src/render/snow.h
    src/render/snow.cpp
    src/render/weather.h
    src/render/weather.cpp
    src/render/weather_fx.h
    src/render/weather_fx.cpp
    src/render/precipitation.h
    src/render/precipitation.cpp
    src/render/clock.h
    src/render/clock.cpp
    src/render/wildlife.h
    src/render/wildlife.cpp
    src/render/sky_life.h
    src/render/sky_life.cpp
    src/render/night_life.h
    src/render/night_life.cpp
    src/render/renderer_night.cpp
    src/render/grass.h
    src/render/grass.cpp
    src/render/post.h
    src/render/gpu_profile.h
    src/render/post.cpp)
target_include_directories(snake_render PUBLIC src)
target_include_directories(snake_render PRIVATE third_party)
target_link_libraries(snake_render PUBLIC snake_logic glm_headers Threads::Threads)
snake_warnings(snake_render)
snake_coverage(snake_render)

# -----------------------------------------------------------------------------
# Sound: synthesized effects and music, played through miniaudio.
# -----------------------------------------------------------------------------
add_library(snake_audio STATIC
    src/audio/audio.h
    src/audio/audio.cpp
    src/audio/miniaudio_impl.c)
target_include_directories(snake_audio PUBLIC src)
target_include_directories(snake_audio SYSTEM PRIVATE ${miniaudio_SOURCE_DIR})
target_link_libraries(snake_audio PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX AND NOT APPLE)
    target_link_libraries(snake_audio PUBLIC m)
endif()
# Third party code: its warnings are not ours.
if(MSVC)
    set_source_files_properties(src/audio/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "/w")
else()
    set_source_files_properties(src/audio/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
endif()
snake_warnings(snake_audio)
snake_coverage(snake_audio)

# -----------------------------------------------------------------------------
# Application services without a window: settings, command line, menus,
# screenshots, power profile.
# -----------------------------------------------------------------------------
add_library(snake_app STATIC
    src/app/options.h
    src/app/options.cpp
    src/app/power.h
    src/app/power.cpp
    src/app/gl_fallback.h
    src/app/gl_fallback.cpp
    src/app/image_writer.h
    src/app/image_writer.cpp
    src/app/settings.h
    src/app/settings.cpp
    src/app/menu.h
    src/app/menu.cpp)
target_include_directories(snake_app PUBLIC src)
target_include_directories(snake_app PRIVATE third_party)
target_link_libraries(snake_app PUBLIC glm_headers)
target_compile_definitions(snake_app PRIVATE SNAKE_VERSION="${SNAKE_VERSION}")
snake_warnings(snake_app)
snake_coverage(snake_app)

# -----------------------------------------------------------------------------
# The game
# -----------------------------------------------------------------------------
add_executable(snake
    src/app/app.h
    src/app/app.cpp
    src/app/app_menus.cpp
    src/app/app_input.cpp
    src/app/recorder.h
    src/app/recorder.cpp
    src/app/main.cpp)
target_include_directories(snake PRIVATE src third_party)
target_link_libraries(snake PRIVATE snake_app snake_render snake_audio snake_logic glfw glm_headers)
target_compile_definitions(snake PRIVATE GLFW_INCLUDE_NONE
    SNAKE_VERSION="${SNAKE_VERSION}")
snake_warnings(snake)
snake_coverage(snake)
snake_static_runtime(snake)

if(WIN32)
    # A real windowed application (no console window popping up).
    set_target_properties(snake PROPERTIES WIN32_EXECUTABLE ON)
    if(MSVC)
        target_link_options(snake PRIVATE /ENTRY:mainCRTStartup)
    endif()
endif()

# -----------------------------------------------------------------------------
# Windows: Mesa's OpenGL, the fallback for computers whose graphics driver has
# no OpenGL 3.3 (see src/app/gl_fallback.h). From the Mesa builds for Windows
# of github.com/pal1000/mesa-dist-win; three of its DLLs go to bin/mesa and
# into the package.
if(WIN32)
    option(SNAKE_BUNDLE_MESA "Ship Mesa's OpenGL as a fallback (Windows)" ON)
endif()
if(WIN32 AND SNAKE_BUNDLE_MESA)
    set(SNAKE_MESA_VERSION 26.3.1)
    set(mesa_name mesa3d-${SNAKE_MESA_VERSION}-release-msvc.7z)
    set(mesa_sha256 64e84cf13d67dd354640bf443ed0445e6a83afd06a5729f0750b3744d633b3f1)
    set(mesa_archive ${CMAKE_SOURCE_DIR}/.tools/downloads/${mesa_name})
    if(NOT EXISTS ${mesa_archive})
        set(mesa_archive ${CMAKE_BINARY_DIR}/_deps/${mesa_name})
    endif()
    if(NOT EXISTS ${mesa_archive})
        message(STATUS "Downloading Mesa ${SNAKE_MESA_VERSION} for Windows (about 60 MB)")
        file(DOWNLOAD
            https://github.com/pal1000/mesa-dist-win/releases/download/${SNAKE_MESA_VERSION}/${mesa_name}
            ${mesa_archive} EXPECTED_HASH SHA256=${mesa_sha256} TLS_VERIFY ON STATUS mesa_status)
        list(GET mesa_status 0 mesa_code)
        if(NOT mesa_code EQUAL 0)
            file(REMOVE ${mesa_archive})
            message(FATAL_ERROR "Cannot download Mesa: ${mesa_status} (or configure with -DSNAKE_BUNDLE_MESA=OFF)")
        endif()
    endif()
    set(SNAKE_MESA_DLLS opengl32.dll libgallium_wgl.dll dxil.dll)
    set(mesa_unpacked ${CMAKE_BINARY_DIR}/_deps/mesa-${SNAKE_MESA_VERSION})
    if(NOT EXISTS ${mesa_unpacked}/x64/libgallium_wgl.dll)
        file(ARCHIVE_EXTRACT INPUT ${mesa_archive} DESTINATION ${mesa_unpacked}
            PATTERNS x64/opengl32.dll x64/libgallium_wgl.dll x64/dxil.dll)
    endif()
    set(SNAKE_MESA_FILES)
    foreach(dll IN LISTS SNAKE_MESA_DLLS)
        list(APPEND SNAKE_MESA_FILES ${mesa_unpacked}/x64/${dll})
    endforeach()
    file(COPY ${SNAKE_MESA_FILES} packaging/windows/mesa/README.txt DESTINATION ${CMAKE_BINARY_DIR}/bin/mesa)
endif()

# -----------------------------------------------------------------------------
# Tests (see tests/CMakeLists.txt) and packages (see cmake/Packaging.cmake)
# -----------------------------------------------------------------------------
if(SNAKE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

include(cmake/Packaging.cmake)
