# =============================================================================
#
#  Snake - Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
#
#  You may distribute this code under the terms of the GNU LGPL license
#  (http://www.gnu.org/licenses/lgpl.html).
#
# =============================================================================
#
# The tests, with GoogleTest, run by CTest:
#
#   unit/<layer>/     unit tests, one executable per library (label "unit"):
#                     game, render (the CPU side, and the GL calls against a
#                     fake OpenGL), audio, app
#   gl/               tests against a real OpenGL 3.3 context, created
#                     headless (label "gl"): shaders compile and link, meshes
#                     upload, a whole frame renders. Skipped when no context
#                     can be created (no GPU nor Mesa, or under Wine).
#   integration/      the self test: many whole games with the auto-pilot
#                     (label "integration")
#
#   ctest -L unit          only the unit tests (the "test" phase)
#   ctest -L integration   the slow ones (the "verify" phase)
#
# Every test case is a CTest test of its own (gtest_discover_tests), and the
# results are written as JUnit XML (ctest --output-junit), like Surefire.

include(FetchContent)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK ON CACHE BOOL "" FORCE)
set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)
FetchContent_Declare(googletest
    URL      https://github.com/google/googletest/releases/download/v1.18.0/googletest-1.18.0.tar.gz
    URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5)
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

# Test support: a fake OpenGL (records the calls), a headless real context,
# and small helpers.
add_library(snake_test_support STATIC
    support/fake_gl.h
    support/fake_gl.cpp
    support/gl_context.h
    support/gl_context.cpp
    support/temp_dir.h)
target_include_directories(snake_test_support PUBLIC support ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(snake_test_support PUBLIC snake_render GTest::gtest glfw ${CMAKE_DL_LIBS})
target_compile_definitions(snake_test_support PRIVATE GLFW_INCLUDE_NONE)
snake_warnings(snake_test_support)

# A test executable: its sources, the libraries it tests, a CTest label.
function(snake_test name label)
    cmake_parse_arguments(T "" "TIMEOUT" "SOURCES;LIBS" ${ARGN})
    add_executable(${name} ${T_SOURCES})
    target_link_libraries(${name} PRIVATE ${T_LIBS} snake_test_support GTest::gmock GTest::gtest_main)
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/third_party)
    target_compile_definitions(${name} PRIVATE SNAKE_SOURCE_ROOT="${PROJECT_SOURCE_DIR}")
    snake_warnings(${name})
    snake_coverage(${name})
    snake_static_runtime(${name})
    if(NOT T_TIMEOUT)
        set(T_TIMEOUT 120)
    endif()
    if(SNAKE_COVERAGE)
        math(EXPR T_TIMEOUT "${T_TIMEOUT} * 5")   # unoptimized and instrumented: much slower
    endif()
    # PRE_TEST: the tests are listed when CTest runs, not at build time, so
    # that a cross build (Windows tests under Wine) builds without running.
    gtest_discover_tests(${name}
        DISCOVERY_MODE PRE_TEST
        DISCOVERY_TIMEOUT 60
        TEST_PREFIX "${label}."
        PROPERTIES LABELS ${label} TIMEOUT ${T_TIMEOUT})
endfunction()

snake_test(snake_test_game unit
    SOURCES
        unit/game/types_test.cpp
        unit/game/board_test.cpp
        unit/game/game_test.cpp
        unit/game/autopilot_test.cpp
        unit/game/memory_test.cpp
    LIBS snake_logic)

snake_test(snake_test_render unit
    SOURCES
        unit/render/gl_loader_test.cpp
        unit/render/shader_test.cpp
        unit/render/shaders_test.cpp
        unit/render/mesh_test.cpp
        unit/render/geometry_test.cpp
        unit/render/trees_test.cpp
        unit/render/terrain_test.cpp
        unit/render/snow_test.cpp
        unit/render/snake_path_test.cpp
        unit/render/camera_test.cpp
        unit/render/clock_test.cpp
        unit/render/wind_test.cpp
        unit/render/weather_test.cpp
        unit/render/weather_fx_test.cpp
        unit/render/wildlife_test.cpp
        unit/render/sky_life_test.cpp
        unit/render/particles_test.cpp
        unit/render/precipitation_test.cpp
        unit/render/grass_test.cpp
        unit/render/hud_test.cpp
        unit/render/post_test.cpp
        unit/render/renderer_test.cpp
        unit/render/scenery_test.cpp
        unit/render/farm_test.cpp
    LIBS snake_render)

snake_test(snake_test_audio unit
    SOURCES unit/audio/audio_test.cpp
    LIBS snake_audio)

snake_test(snake_test_app unit
    SOURCES
        unit/app/settings_test.cpp
        unit/app/options_test.cpp
        unit/app/menu_test.cpp
        unit/app/image_writer_test.cpp
        unit/app/power_test.cpp
        unit/app/gl_fallback_test.cpp
    LIBS snake_app)

snake_test(snake_test_gl gl
    SOURCES
        gl/shaders_gl_test.cpp
        gl/resources_gl_test.cpp
        gl/frame_gl_test.cpp
    LIBS snake_render snake_app
    TIMEOUT 300)

# The self test: whole games with the auto-pilot, all the map modes.
add_executable(snake_selftest integration/selftest.cpp)
target_link_libraries(snake_selftest PRIVATE snake_logic)
snake_warnings(snake_selftest)
snake_coverage(snake_selftest)
snake_static_runtime(snake_selftest)
# Games per map setup: 3, or 1 in the coverage build (an instrumented Debug
# build plays far slower, and one game already reaches all the code).
set(SNAKE_SELFTEST_GAMES 3 CACHE STRING "Games per setup in the integration test")
add_test(NAME integration.selftest COMMAND snake_selftest ${SNAKE_SELFTEST_GAMES})
if(SNAKE_COVERAGE)
    set(SNAKE_SELFTEST_TIMEOUT 5400)   # unoptimized and instrumented: about 40 minutes
else()
    set(SNAKE_SELFTEST_TIMEOUT 900)
endif()
set_tests_properties(integration.selftest PROPERTIES LABELS integration TIMEOUT ${SNAKE_SELFTEST_TIMEOUT})
