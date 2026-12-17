# Engine tests. All of them but the one labelled gui are headless: no window, GPU or network is needed.
#
#     ctest --preset release                         run everything
#     ctest --preset release -R engine.snapshot      run one test
#     cmake --build --preset release --target update-snapshots     accept new generator output
#     cmake --build --preset release --target update-terrain-fixtures    the same for the terrain
#
# Test input comes from two places: small engine-only fixtures in tests/fixtures, and the shared
# media folder (levels, material catalog) that the game and Foundry also use.
set(RIOT_TEST_ASSETS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../assets" CACHE PATH
    "Folder with levels/ and materials/ used as engine test input")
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
riot_engine_test_program(daylight_tests daylightTests.cpp LIBS riot::geometry)
riot_engine_test_program(contour_tests contourTests.cpp LIBS riot::geometry)
riot_engine_test_program(building_tests buildingTests.cpp LIBS riot::buildings)
riot_engine_test_program(organic_tests organicTests.cpp LIBS riot::structure)
riot_engine_test_program(organic_probe organicProbe.cpp INTERNAL LIBS riot::level)
riot_engine_test_program(architecture_tests architectureTests.cpp LIBS riot::level nlohmann_json::nlohmann_json)
riot_engine_test_program(advanced_authoring advancedAuthoring.cpp LIBS riot::level)
riot_engine_test_program(spatial_probe spatialProbe.cpp LIBS riot::level)
riot_engine_test_program(ground_survey_tests groundSurveyTests.cpp LIBS riot::level)
riot_engine_test_program(room_shape_tests roomShapeTests.cpp LIBS riot::level)
riot_engine_test_program(level_terrain_tests levelTerrainTests.cpp LIBS riot::level Threads::Threads)
riot_engine_test_program(level_daylight_tests levelDaylightTests.cpp LIBS riot::level)
riot_engine_test_program(level_buildings_tests levelBuildingsTests.cpp LIBS riot::level)
riot_engine_test_program(painter_tests painterTests.cpp LIBS riot::runtime)
riot_engine_test_program(engine_snapshot engineSnapshot.cpp LIBS riot::runtime)

add_test(NAME engine.geometry.metric-and-camera COMMAND metric_tests)
add_test(NAME engine.geometry.daylight COMMAND daylight_tests)
add_test(NAME engine.geometry.contours COMMAND contour_tests)
add_test(NAME engine.buildings.shapes COMMAND building_tests)
add_test(NAME engine.structure.invariants COMMAND organic_tests)
add_test(NAME engine.architecture.reference COMMAND architecture_tests "${fixtures}/architecture.json")
add_test(NAME engine.level.ground-survey COMMAND ground_survey_tests)
add_test(NAME engine.architecture.room-shapes COMMAND room_shape_tests)
add_test(NAME engine.level.terrain COMMAND level_terrain_tests)
add_test(NAME engine.level.daylight COMMAND level_daylight_tests "${assets}/levels")
add_test(NAME engine.level.buildings COMMAND level_buildings_tests)
add_test(NAME engine.level.advanced-yard COMMAND advanced_authoring "${assets}/levels/advanced-yard")
set(survey_examples)
foreach(sample rounded bridge tower yard hall works gallery)
    list(APPEND survey_examples "${assets}/levels/examples/${sample}.json")
endforeach()
add_test(NAME engine.level.survey-examples COMMAND spatial_probe --check ${survey_examples})
add_test(NAME engine.render.paint-meshes COMMAND painter_tests
    "${assets}/materials" "${CMAKE_CURRENT_BINARY_DIR}/painter-roundtrip.foundry.json")

# The terrain's GPU shading against the painter's picture, and the sun's shadows of rock and rooms. Needs an SDL GPU device (no window); skipped
# (exit code 77) without one.
riot_engine_test_program(terrain_shading_tests terrainShadingTests.cpp INTERNAL
    LIBS riot::render nlohmann_json::nlohmann_json)
add_dependencies(terrain_shading_tests riot_assets)
add_test(NAME engine.render.terrain-shading COMMAND terrain_shading_tests
    "${fixtures}/terrain" "${assets}/materials/terrain/gen" "${RIOT_STAGED_ASSETS}")
set_tests_properties(engine.render.terrain-shading PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

add_subdirectory(terrain)

# ---- golden snapshots -------------------------------------------------------------------------
# Every level is run through all generators and compared with a committed digest.
set(snapshot_inputs)
file(GLOB level_files CONFIGURE_DEPENDS "${assets}/levels/*/*.json" "${fixtures}/levels/*.json")
foreach(file IN LISTS level_files)
    list(APPEND snapshot_inputs "level:${file}")
endforeach()
set(golden "${CMAKE_CURRENT_SOURCE_DIR}/golden")
set(catalog "${assets}/materials/catalog.json")
add_test(NAME engine.snapshot COMMAND engine_snapshot check "${golden}" "${catalog}" ${snapshot_inputs})
add_custom_target(update-snapshots
    COMMAND engine_snapshot write "${golden}" "${catalog}" ${snapshot_inputs}
    COMMENT "Rewriting golden snapshots: review the diff before committing" VERBATIM)
