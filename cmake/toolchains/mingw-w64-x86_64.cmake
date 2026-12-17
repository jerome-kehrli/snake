# =============================================================================
#
#  Snake - Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
#
#  You may distribute this code under the terms of the GNU LGPL license
#  (http://www.gnu.org/licenses/lgpl.html).
#
# =============================================================================
#
# Cross compilation from Linux to Windows 64 bit with MinGW-w64.
#
# Works with either
#   - llvm-mingw (clang, as downloaded by ./snakew into .tools/llvm-mingw), or
#   - the GCC cross compiler of the distribution (x86_64-w64-mingw32-g++,
#     the "posix" thread model variant is preferred: std::thread needs it).
#
# Set SNAKE_MINGW_ROOT (CMake variable or environment) to the toolchain folder
# to choose one; otherwise the PATH is searched.
#
# The tests run through Wine when it is found (SNAKE_WINE, or `wine` on the
# PATH): CTest then starts every Windows test as `wine <test>.exe`.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(_triple x86_64-w64-mingw32)
if(NOT SNAKE_MINGW_ROOT AND DEFINED ENV{SNAKE_MINGW_ROOT})
    set(SNAKE_MINGW_ROOT "$ENV{SNAKE_MINGW_ROOT}")
endif()
set(_hints)
if(SNAKE_MINGW_ROOT)
    # (also for the test projects CMake builds while configuring, such as the
    # link-time optimization check: they read the environment)
    set(ENV{SNAKE_MINGW_ROOT} "${SNAKE_MINGW_ROOT}")
    set(_hints HINTS "${SNAKE_MINGW_ROOT}/bin" "${SNAKE_MINGW_ROOT}/usr/bin" NO_DEFAULT_PATH)
endif()

# Remember the choices for try_compile() projects.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES SNAKE_MINGW_ROOT SNAKE_WINE)

find_program(_snake_cc NAMES ${_triple}-clang ${_triple}-gcc-posix ${_triple}-gcc ${_hints})
find_program(_snake_cxx NAMES ${_triple}-clang++ ${_triple}-g++-posix ${_triple}-g++ ${_hints})
find_program(_snake_rc NAMES ${_triple}-windres ${_hints})
if(NOT _snake_cc OR NOT _snake_cxx)
    message(FATAL_ERROR "No MinGW-w64 cross compiler found. Run ./snakew (it downloads one), "
        "or install the mingw-w64 package of your distribution, or set SNAKE_MINGW_ROOT.")
endif()
set(CMAKE_C_COMPILER "${_snake_cc}")
set(CMAKE_CXX_COMPILER "${_snake_cxx}")
if(_snake_rc)
    set(CMAKE_RC_COMPILER "${_snake_rc}")
endif()

get_filename_component(_bin "${_snake_cxx}" DIRECTORY)
get_filename_component(_root "${_bin}" DIRECTORY)
set(CMAKE_FIND_ROOT_PATH "${_root}/${_triple}" "/usr/${_triple}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Wine, to run the tests.
if(NOT SNAKE_WINE AND DEFINED ENV{SNAKE_WINE})
    set(SNAKE_WINE "$ENV{SNAKE_WINE}")
endif()
if(NOT SNAKE_WINE)
    find_program(SNAKE_WINE NAMES wine wine64)
endif()
if(SNAKE_WINE)
    set(CMAKE_CROSSCOMPILING_EMULATOR "${SNAKE_WINE}")
endif()
