# Tests of the terrain generator (riotEngine/procgen/terrain), a port of the terrainGen reference.
#
# The fixtures in ../fixtures/terrain are recorded from the JavaScript reference implementation:
#   core-reference.json   values of the layer-0 helpers        (tools/terrain-reference/coreReference.js)
#   math-reference.json   fingerprints of the math functions   (tools/terrain-reference/mathReference.js)
#   trace-reference.json  outlines of analytic shapes          (tools/terrain-reference/traceReference.js)
#   plates-reference.json fingerprints of the plates layer     (tools/terrain-reference/platesReference.js)
#   ribs-reference.json   fingerprints of the ribs layer       (tools/terrain-reference/ribsReference.js)
#   strata-reference.json fingerprints of the strata layer     (tools/terrain-reference/strataReference.js)
#   golden/*.json         complete generator output per case   (terrainGen tests/golden)
#   pipeline-reference.json  fingerprints of the whole generator for further inputs and options
#                                                              (tools/terrain-reference/pipelineReference.js)
# See riotEngine/procgen/terrain/PORTING.md for how to regenerate them and how to debug a mismatch.
set(terrain_fixtures "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/terrain")
set(terrain_test_libs riot::terrain nlohmann_json::nlohmann_json)

# terrain_test(<program> <source> <ctest name> <argument>...)
#   A test program is registered once its source file exists, so the layers can be ported one by one.
#   An empty ctest name builds the program without registering a test (a tool run by hand).
function(terrain_test program source name)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
        return()
    endif()
    riot_engine_test_program(${program} ${source} INTERNAL
        LIBS ${terrain_test_libs} ${terrain_test_extra_libs})
    # The tests recompute reference arithmetic themselves, so they follow the module's rule.
    riot_deterministic_math(${program})
    if(name)
        add_test(NAME ${name} COMMAND ${program} ${ARGN})
    endif()
endfunction()

terrain_test(terrain_core_tests coreTests.cpp engine.terrain.core "${terrain_fixtures}/core-reference.json")
terrain_test(terrain_math_tests mathTests.cpp engine.terrain.math "${terrain_fixtures}/math-reference.json")
terrain_test(terrain_trace_tests traceTests.cpp engine.terrain.trace "${terrain_fixtures}/trace-reference.json")
terrain_test(terrain_plates_tests platesTests.cpp engine.terrain.plates "${terrain_fixtures}/plates-reference.json")
terrain_test(terrain_ribs_tests ribsTests.cpp engine.terrain.ribs "${terrain_fixtures}/ribs-reference.json")
terrain_test(terrain_strata_tests strataTests.cpp engine.terrain.strata "${terrain_fixtures}/strata-reference.json")
# Terrain description read from the golden files: JSON round trip, collider and scene order.
terrain_test(terrain_description_tests descriptionTests.cpp engine.terrain.description "${terrain_fixtures}/golden")
# The whole pipeline from curves and parameters, section by section against the golden hashes.
terrain_test(terrain_golden_tests goldenTests.cpp engine.terrain.golden "${terrain_fixtures}/golden")
# The same for inputs the golden cases do not cover: previews, build options, rib styles, world sizes.
terrain_test(terrain_pipeline_tests pipelineTests.cpp engine.terrain.pipeline
    "${terrain_fixtures}/pipeline-reference.json")

# ---- terrain painter (riotEngine/procgen/terrainPaint) ------------------------------------------
if(NOT TARGET riot::terrainPaint)
    return()
endif()
set(terrain_material "${assets}/materials/terrain/gen")
# Material colour rule and baked textures against values recorded from the reference; painted tiles.
set(terrain_test_extra_libs riot::terrainPaint Threads::Threads)
terrain_test(terrain_paint_tests paintTests.cpp engine.terrain.paint
    "${terrain_fixtures}" "${terrain_material}")
# By hand: paint a terrain description to a PNG.  terrain_paint_probe --help
set(terrain_test_extra_libs riot::terrainPaint SDL3::SDL3)
terrain_test(terrain_paint_probe paintProbe.cpp "")
unset(terrain_test_extra_libs)
