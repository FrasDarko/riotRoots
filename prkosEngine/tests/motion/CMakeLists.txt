# Tests of everything that moves characters: maths, collision queries, skeletons, generators.
#
# Most compare the engine with values recorded once from the JavaScript prototype these modules were
# ported from (fixtures in ../fixtures/motion, loaded through reference.hpp). The fixtures are fixed:
# they are not rewritten when the engine changes. A test whose behaviour is meant to move away from the
# prototype drops its comparison and checks the new rule instead.
set(motion_fixtures "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/motion")

# motion_test(<program> <source> <ctest name> <fixture file or ""> LIBS <targets>...)
function(motion_test program source name fixture)
    cmake_parse_arguments(PARSE_ARGV 4 test "" "" "LIBS")
    prkos_engine_test_program(${program} ${source} INTERNAL LIBS ${test_LIBS} nlohmann_json::nlohmann_json)
    if(fixture)
        add_test(NAME ${name} COMMAND ${program} "${motion_fixtures}/${fixture}")
    else()
        add_test(NAME ${name} COMMAND ${program})
    endif()
endfunction()

motion_test(math_reference_tests mathTests.cpp engine.math.reference math-reference.json LIBS prkos::math)
motion_test(surface_tests surfaceTests.cpp engine.collision.surface surface-reference.json LIBS prkos::collision)

# Each module's tests are listed in a file of its own.
include(rig.cmake)
include(biped.cmake)
include(crawler.cmake)
include(platformer.cmake)
include(animator.cmake)
include(ballistics.cmake)
