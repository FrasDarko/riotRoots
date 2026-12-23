# Tests of the terrain generator (prkosEngine/procgen/terrain) and its painter (procgen/terrainPaint).
#
# Each test compares what the code computes with a fixture in ../fixtures/terrain:
#   core-reference.json      values of the layer-0 helpers (random numbers, hashes, noise)
#   math-reference.json      fingerprints of the jsm math functions
#   trace-reference.json     outlines of analytic shapes
#   plates-reference.json    fingerprints of the plates layer
#   ribs-reference.json      fingerprints of the ribs layer
#   strata-reference.json    fingerprints of the strata layer
#   golden/*.json            complete generator output for eight cases, with a hash per section
#   pipeline-reference.json  fingerprints of the whole generator for further inputs and options
#   paint-reference.json     material tables, baked textures and colours of the painter
# (engine.terrain.scale and engine.terrain.curve-params need none: they check rules, the size limits of
# SCALE and the reach of the parameters a curve sets, CurveParams, in layout.hpp.)
# The first two are fixed: they define the arithmetic every terrain is made of. The others record
# the generator as it is; when a change of output is intended, rewrite them with
#     cmake --build --preset release --target update-terrain-fixtures
# and review the diff before committing it with the change that caused it. See
# prkosEngine/procgen/terrain/DETERMINISM.md, also for how to find the cause of an unintended change.
set(terrain_fixtures "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/terrain")
set(terrain_test_libs prkos::terrain nlohmann_json::nlohmann_json)
set(terrain_record_commands "")

# terrain_test(<program> <source> <ctest name> [RECORD] <argument>...)
#   An empty ctest name builds the program without registering a test (a tool run by hand).
#   RECORD: started with `--record` before its arguments, the program rewrites its fixture with what it
#   computes (fixture.hpp); update-terrain-fixtures runs it that way.
function(terrain_test program source name)
    cmake_parse_arguments(PARSE_ARGV 3 test "RECORD" "" "")
    prkos_engine_test_program(${program} ${source} INTERNAL
        LIBS ${terrain_test_libs} ${terrain_test_extra_libs})
    # The tests recompute the generator's arithmetic themselves, so they follow the module's rule.
    prkos_deterministic_math(${program})
    if(name)
        add_test(NAME ${name} COMMAND ${program} ${test_UNPARSED_ARGUMENTS})
    endif()
    if(test_RECORD)
        set(terrain_record_commands ${terrain_record_commands}
            COMMAND ${program} --record ${test_UNPARSED_ARGUMENTS} PARENT_SCOPE)
    endif()
endfunction()

terrain_test(terrain_core_tests coreTests.cpp engine.terrain.core "${terrain_fixtures}/core-reference.json")
terrain_test(terrain_math_tests mathTests.cpp engine.terrain.math "${terrain_fixtures}/math-reference.json")
terrain_test(terrain_trace_tests traceTests.cpp engine.terrain.trace RECORD
    "${terrain_fixtures}/trace-reference.json")
terrain_test(terrain_plates_tests platesTests.cpp engine.terrain.plates RECORD
    "${terrain_fixtures}/plates-reference.json")
terrain_test(terrain_ribs_tests ribsTests.cpp engine.terrain.ribs RECORD
    "${terrain_fixtures}/ribs-reference.json")
terrain_test(terrain_strata_tests strataTests.cpp engine.terrain.strata RECORD
    "${terrain_fixtures}/strata-reference.json")
# Terrain description read from the golden files: JSON round trip, collider and scene order.
terrain_test(terrain_description_tests descriptionTests.cpp engine.terrain.description "${terrain_fixtures}/golden")
# The whole pipeline from curves and parameters, section by section against the golden hashes.
terrain_test(terrain_golden_tests goldenTests.cpp engine.terrain.golden RECORD "${terrain_fixtures}/golden")
# The same for inputs the golden cases do not cover: previews, build options, rib styles, world sizes.
terrain_test(terrain_pipeline_tests pipelineTests.cpp engine.terrain.pipeline RECORD
    "${terrain_fixtures}/pipeline-reference.json")
# Rock 25 to 120 m tall keeps coves, arches, legs and galleries of the size the generator was tuned on.
terrain_test(terrain_scale_tests scaleTests.cpp engine.terrain.scale)
# A curve's own parameters shape the rock under it and leave the other curves' as they were.
terrain_test(terrain_curve_params_tests curveParamsTests.cpp engine.terrain.curve-params)
# A wall higher than TIERS.minDrop is a staircase of cliffs and walkable benches.
terrain_test(terrain_tiers_tests tiersTests.cpp engine.terrain.tiers)
# A drop between cave floors opens a shaft; a floor curve gives its gallery values of its own.
terrain_test(terrain_caves_tests cavesTests.cpp engine.terrain.caves)
# Terrains generated side by side join into one: parts moved, curves numbered, ground and walk lines whole.
terrain_test(terrain_merge_tests mergeTests.cpp engine.terrain.merge)
# The OchreV1 look (visual.hpp, palette.hpp): noise and hash against independent values, the world frame,
# when the look is on, the palettes, and what it adds to a description and to its merge.
terrain_test(terrain_visual_tests visualTests.cpp engine.terrain.visual)
terrain_test(terrain_ochre_tests ochreTests.cpp engine.terrain.ochre)
# Its cap: lower joints off the cap's joints, the jump edges, the fills behind the joints only on rock.
terrain_test(terrain_ochre_plates_tests ochrePlatesTests.cpp engine.terrain.ochre-plates)

# ---- terrain painter (prkosEngine/procgen/terrainPaint) ------------------------------------------
if(TARGET prkos::terrainPaint)
    set(terrain_material "${assets}/materials/terrain/gen")
    # Material colour rule and baked textures against the fixture; painted tiles.
    set(terrain_test_extra_libs prkos::terrainPaint Threads::Threads)
    terrain_test(terrain_paint_tests paintTests.cpp engine.terrain.paint RECORD
        "${terrain_fixtures}" "${terrain_material}")
    # The OchreV1 look: palettes, masks that do not follow the palette, threads, the seam of two pieces,
    # opaque blind cavities, the surface lit again.
    terrain_test(terrain_ochre_paint_tests ochrePaintTests.cpp engine.terrain.ochre-paint)
    # Its weathering: the visual erosion of the body's front face, and the peeled rock (its profile, how much
    # of the rock is bare over 20 seeds, what the light, the palette and the tiles do to it).
    terrain_test(terrain_ochre_erosion_tests ochreErosionTests.cpp engine.terrain.ochre-erosion)
    terrain_test(terrain_ochre_peel_tests ochrePeelTests.cpp engine.terrain.ochre-peel)
    # The whole look, from the layout to the picture: on one, three and all threads, and far from the
    # level's origin.
    terrain_test(terrain_ochre_build_tests ochreBuildTests.cpp engine.terrain.ochre-build)
    # By hand: paint a terrain description to a PNG.  terrain_paint_probe --help
    set(terrain_test_extra_libs prkos::terrainPaint SDL3::SDL3)
    terrain_test(terrain_paint_probe paintProbe.cpp "")
    # A standalone PNG preview only needs SDL's image I/O. Keep the full asset staging target optional.
    if(PRKOS_SDL3_RUNTIME_DLL)
        add_custom_command(TARGET terrain_paint_probe POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PRKOS_SDL3_RUNTIME_DLL}"
                "$<TARGET_FILE_DIR:terrain_paint_probe>" VERBATIM)
    endif()
    unset(terrain_test_extra_libs)
endif()

add_custom_target(update-terrain-fixtures ${terrain_record_commands}
    COMMENT "Rewriting the terrain fixtures: review the diff before committing" VERBATIM)
