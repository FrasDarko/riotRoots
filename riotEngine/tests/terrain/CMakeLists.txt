# Tests of the terrain generator (riotEngine/procgen/terrain), a port of the terrainGen reference.
#
# The fixtures in ../fixtures/terrain are recorded from the JavaScript reference implementation:
#   core-reference.json   values of the layer-0 helpers        (tools/terrain-reference/coreReference.js)
#   math-reference.json   fingerprints of the math functions   (tools/terrain-reference/mathReference.js)
#   golden/*.json         complete generator output per case   (terrainGen tests/golden)
# See riotEngine/procgen/terrain/PORTING.md for how to regenerate them and how to debug a mismatch.
set(terrain_fixtures "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/terrain")

# terrain_test(<program> <source> <ctest name> <argument>...)
#   A test program is registered once its source file exists, so the layers can be ported one by one.
function(terrain_test program source name)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
        return()
    endif()
    riot_engine_test_program(${program} ${source} INTERNAL LIBS riot::terrain nlohmann_json::nlohmann_json)
    add_test(NAME ${name} COMMAND ${program} ${ARGN})
endfunction()

terrain_test(terrain_core_tests coreTests.cpp engine.terrain.core "${terrain_fixtures}/core-reference.json")
terrain_test(terrain_math_tests mathTests.cpp engine.terrain.math "${terrain_fixtures}/math-reference.json")
# Terrain description read from the golden files: JSON round trip, collider and scene order.
terrain_test(terrain_description_tests descriptionTests.cpp engine.terrain.description "${terrain_fixtures}/golden")
# The whole pipeline from curves and parameters, section by section against the golden hashes.
terrain_test(terrain_golden_tests goldenTests.cpp engine.terrain.golden "${terrain_fixtures}/golden")
