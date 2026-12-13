# Engine tests. All of them are headless: no window, GPU or network is needed.
#
#     ctest --preset release                         run everything
#     ctest --preset release -R engine.snapshot      run one test
#     cmake --build --preset release --target update-snapshots     accept new generator output
#
# Test input comes from two places: small engine-only fixtures in tests/fixtures, and the shared
# media folder (levels, terrain studies, material catalog) that the game and Foundry also use.
set(RIOT_TEST_ASSETS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../assets" CACHE PATH
    "Folder with levels/, terrain/ and materials/ used as engine test input")
set(assets "${RIOT_TEST_ASSETS_DIR}")
set(fixtures "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
set(RIOT_ENGINE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE INTERNAL "Engine root, for tests of private headers")

if(NOT EXISTS "${assets}/materials/catalog.json")
    message(STATUS "Riot Engine tests skipped: no media at ${assets}")
    return()
endif()

# riot_engine_test_program(<name> <source> [INTERNAL] LIBS <targets>...)
#   INTERNAL additionally exposes private module headers as "<module>/src/<header>".
function(riot_engine_test_program name source)
    cmake_parse_arguments(arg "INTERNAL" "" "LIBS" ${ARGN})
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE ${arg_LIBS})
    if(arg_INTERNAL)
        target_include_directories(${name} PRIVATE "${RIOT_ENGINE_SOURCE_DIR}")
    endif()
    riot_warnings(${name})
    riot_windows_runtime(${name})
endfunction()

riot_engine_test_program(metric_tests metricTests.cpp LIBS riot::geometry)
riot_engine_test_program(organic_tests organicTests.cpp LIBS riot::structure)
riot_engine_test_program(organic_probe organicProbe.cpp INTERNAL LIBS riot::level)
riot_engine_test_program(stem_tests stemTests.cpp LIBS riot::legacyTerrain)
riot_engine_test_program(terrain_tests terrainTests.cpp LIBS riot::legacyTerrain)
riot_engine_test_program(composition_tests compositionTests.cpp LIBS riot::level)
riot_engine_test_program(architecture_tests architectureTests.cpp LIBS riot::level nlohmann_json::nlohmann_json)
riot_engine_test_program(advanced_authoring advancedAuthoring.cpp LIBS riot::level)
riot_engine_test_program(spatial_probe spatialProbe.cpp LIBS riot::level)
riot_engine_test_program(painter_tests painterTests.cpp INTERNAL LIBS riot::runtime)
riot_engine_test_program(engine_snapshot engineSnapshot.cpp INTERNAL LIBS riot::runtime)

add_test(NAME engine.geometry.metric-and-camera COMMAND metric_tests)
add_test(NAME engine.structure.invariants COMMAND organic_tests)
add_test(NAME engine.terrain.stems COMMAND stem_tests "${assets}/terrain/stems")
add_test(NAME engine.terrain.land-grammar COMMAND terrain_tests
    "${assets}/terrain/land.json" "${assets}/terrain/ravine.json")
add_test(NAME engine.terrain.advanced-geology COMMAND terrain_tests --geology
    "${assets}/terrain/land.json" "${assets}/terrain/rift.json" "${assets}/terrain/needles.json")
add_test(NAME engine.terrain.compositions COMMAND composition_tests "${assets}/terrain/compositions")
add_test(NAME engine.level.geology-strokes COMMAND composition_tests --strokes
    "${assets}/levels/geology-strokes")
add_test(NAME engine.level.geology-automatic COMMAND composition_tests --automatic
    "${assets}/levels/geology-automatic")
add_test(NAME engine.architecture.reference COMMAND architecture_tests "${fixtures}/architecture.json")
add_test(NAME engine.level.advanced-yard COMMAND advanced_authoring "${assets}/levels/advanced-yard")
set(survey_examples)
foreach(sample rounded bridge tower yard hall works gallery)
    list(APPEND survey_examples "${assets}/levels/examples/${sample}.json")
endforeach()
add_test(NAME engine.level.survey-examples COMMAND spatial_probe --check ${survey_examples})
add_test(NAME engine.render.paint-meshes COMMAND painter_tests
    "${assets}/materials" "${CMAKE_CURRENT_BINARY_DIR}/painter-roundtrip.foundry.json")

add_subdirectory(terrain)

# ---- golden snapshots -------------------------------------------------------------------------
# Every level and terrain study is run through all generators and compared with a committed digest.
set(snapshot_inputs)
file(GLOB level_files CONFIGURE_DEPENDS "${assets}/levels/*/*.json" "${fixtures}/levels/*.json")
file(GLOB land_files CONFIGURE_DEPENDS "${assets}/terrain/*.json")
file(GLOB stem_files CONFIGURE_DEPENDS "${assets}/terrain/stems/*.json")
file(GLOB composition_files CONFIGURE_DEPENDS "${assets}/terrain/compositions/*.json")
foreach(kind level land stem composition)
    foreach(file IN LISTS ${kind}_files)
        list(APPEND snapshot_inputs "${kind}:${file}")
    endforeach()
endforeach()
set(golden "${CMAKE_CURRENT_SOURCE_DIR}/golden")
set(catalog "${assets}/materials/catalog.json")
add_test(NAME engine.snapshot COMMAND engine_snapshot check "${golden}" "${catalog}" ${snapshot_inputs})
add_custom_target(update-snapshots
    COMMAND engine_snapshot write "${golden}" "${catalog}" ${snapshot_inputs}
    COMMENT "Rewriting golden snapshots: review the diff before committing" VERBATIM)
