# Engine tests. All of them but the one labelled gui are headless: no window, GPU or network is needed.
#
#     ctest --preset release                         run everything
#     ctest --preset release -R engine.snapshot      run one test
#     cmake --build --preset release --target update-snapshots     accept new generator output
#     cmake --build --preset release --target update-terrain-fixtures    the same for the terrain
#
# Test input comes from two places: small engine-only fixtures in tests/fixtures, and the shared
# media folder (levels, materials, characters) that the game and Foundry also use.
link_libraries(prkos::testing) # require(): prkosEngine/tests/support
set(PRKOS_TEST_ASSETS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../assets" CACHE PATH
    "Folder with levels/ and materials/ used as engine test input")
set(assets "${PRKOS_TEST_ASSETS_DIR}")
set(fixtures "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
set(PRKOS_ENGINE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE INTERNAL "Engine root, for tests of private headers")

if(NOT EXISTS "${assets}/levels/examples")
    message(STATUS "Prkos Engine tests skipped: no media at ${assets}")
    return()
endif()

# prkos_engine_test_program(<name> <source> [INTERNAL] LIBS <targets>...)
#   INTERNAL additionally exposes private module headers as "<module>/src/<header>".
function(prkos_engine_test_program name source)
    cmake_parse_arguments(arg "INTERNAL" "" "LIBS" ${ARGN})
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE ${arg_LIBS})
    if(arg_INTERNAL)
        target_include_directories(${name} PRIVATE "${PRKOS_ENGINE_SOURCE_DIR}")
    endif()
    prkos_warnings(${name})
    prkos_windows_runtime(${name})
endfunction()

prkos_engine_test_program(metric_tests metricTests.cpp LIBS prkos::geometry)
prkos_engine_test_program(daylight_tests daylightTests.cpp LIBS prkos::geometry)
prkos_engine_test_program(sokrat_tests sokratTests.cpp LIBS prkos::sokrat)
prkos_engine_test_program(settings_tests settingsTests.cpp LIBS prkos::settings)
add_test(NAME engine.settings COMMAND settings_tests)
prkos_engine_test_program(input_tests inputTests.cpp LIBS prkos::input)
prkos_engine_test_program(strike_tests strikeTests.cpp LIBS prkos::strike nlohmann_json::nlohmann_json)
prkos_engine_test_program(layers_tests layersTests.cpp LIBS prkos::layers)
prkos_engine_test_program(schrodinger_tests schrodingerTests.cpp LIBS prkos::schrodinger)
prkos_engine_test_program(movement_profile_tests movementProfileTests.cpp LIBS prkos::profile)
prkos_engine_test_program(playground_tests playgroundTests.cpp LIBS prkos::level)
prkos_engine_test_program(warren_tests warrenTests.cpp LIBS prkos::level)
prkos_engine_test_program(model_tests modelTests.cpp LIBS prkos::model nlohmann_json::nlohmann_json)
prkos_engine_test_program(character_tests characterTests.cpp LIBS prkos::character)
prkos_engine_test_program(biped_shell_tests bipedShellTests.cpp LIBS prkos::character nlohmann_json::nlohmann_json)
prkos_engine_test_program(figures_tests figuresTests.cpp LIBS prkos::figures)
prkos_engine_test_program(figure_skin_tests figureSkinTests.cpp LIBS prkos::character)
prkos_engine_test_program(contour_tests contourTests.cpp LIBS prkos::geometry)
prkos_engine_test_program(polygon_boolean_tests polygonBooleanTests.cpp LIBS prkos::geometry)
prkos_engine_test_program(building_tests buildingTests.cpp LIBS prkos::buildings)
prkos_engine_test_program(building_material_tests buildingMaterialTests.cpp LIBS prkos::buildings)
prkos_engine_test_program(support_tests supportTests.cpp LIBS prkos::buildings)
prkos_engine_test_program(platform_tests platformTests.cpp LIBS prkos::buildings)
prkos_engine_test_program(window_tests windowTests.cpp LIBS prkos::buildings)
prkos_engine_test_program(interiors_tests interiorsTests.cpp LIBS prkos::interiors)
prkos_engine_test_program(light_fixture_tests lightFixtureTests.cpp LIBS prkos::lightFixtures nlohmann_json::nlohmann_json)
prkos_engine_test_program(terrain_cut_tests terrainCutTests.cpp LIBS prkos::level)
prkos_engine_test_program(terrain_contact_tests terrainContactTests.cpp INTERNAL LIBS prkos::level prkos::render)
prkos_engine_test_program(backdrop_picture_tests backdropPictureTests.cpp LIBS prkos::backdrops)
add_test(NAME engine.backdrops.pictures COMMAND backdrop_picture_tests)
prkos_engine_test_program(level_terrain_tests levelTerrainTests.cpp LIBS prkos::level Threads::Threads)
prkos_engine_test_program(level_daylight_tests levelDaylightTests.cpp LIBS prkos::level)
prkos_engine_test_program(rhizome_surface_tests rhizomeSurfaceTests.cpp LIBS prkos::rhizome)
prkos_engine_test_program(rhizome_growth_tests rhizomeGrowthTests.cpp LIBS prkos::rhizome)
prkos_engine_test_program(rhizome_plant_tests rhizomePlantTests.cpp LIBS prkos::rhizome)
prkos_engine_test_program(rhizome_preference_tests rhizomePreferenceTests.cpp LIBS prkos::rhizome)
prkos_engine_test_program(rhizome_building_tests rhizomeBuildingTests.cpp LIBS prkos::level prkos::rhizome)
prkos_engine_test_program(level_buildings_tests levelBuildingsTests.cpp LIBS prkos::level)
prkos_engine_test_program(detail_tests detailTests.cpp LIBS prkos::render)
prkos_engine_test_program(engine_snapshot engineSnapshot.cpp LIBS prkos::runtime)
prkos_engine_test_program(meadow_tests meadowTests.cpp LIBS prkos::runtime)
add_test(NAME engine.vegetation.meadow COMMAND meadow_tests "${assets}")
prkos_engine_test_program(building_scene_tests buildingSceneTests.cpp LIBS prkos::runtime)
prkos_engine_test_program(level_lamps_tests levelLampsTests.cpp LIBS prkos::runtime)
prkos_engine_test_program(level_fixtures_tests levelFixturesTests.cpp LIBS prkos::runtime nlohmann_json::nlohmann_json)
prkos_engine_test_program(identity_tests identityTests.cpp LIBS prkos::runtime)

add_test(NAME engine.geometry.metric-and-camera COMMAND metric_tests)
add_test(NAME engine.geometry.daylight COMMAND daylight_tests)
foreach(rule coverage foresight lightSteps quality samples scaleSteps viewPath workPlan)
    add_test(NAME engine.sokrat.${rule} COMMAND sokrat_tests ${rule})
endforeach()
add_test(NAME engine.input.controls COMMAND input_tests)
# The swept hits recorded from the animation prototype are in the ballistics fixture.
add_test(NAME engine.strike.reference COMMAND strike_tests "${fixtures}/motion/ballistics-reference.json")
foreach(rule neutral shapes transition interrupted flight flight-to-walls leap spin balance facing swing everywhere follows limits settings files)
    add_test(NAME engine.layers.${rule} COMMAND layers_tests ${rule})
endforeach()
foreach(rule impact disc stepper aim facing ricochet steering)
    add_test(NAME engine.schrodinger.${rule} COMMAND schrodinger_tests ${rule})
endforeach()
add_test(NAME engine.profile.file COMMAND movement_profile_tests "${fixtures}/profile/sample.json"
    "${CMAKE_CURRENT_BINARY_DIR}/profile.json")
foreach(case rules terrain canyons caves tunnels single-building two-buildings bridges platforms all)
    add_test(NAME engine.playground.${case} COMMAND playground_tests ${case} "${fixtures}/profile/sample.json"
        "${CMAKE_CURRENT_BINARY_DIR}/playground-${case}.json")
endforeach()
add_test(NAME engine.warren.rules COMMAND warren_tests rules "${fixtures}/profile/leaper.json"
         "${fixtures}/profile/sample.json")
foreach(part survey lights plan)
    add_test(NAME engine.interiors.${part} COMMAND interiors_tests ${part} "${assets}/lighting/default.json")
endforeach()
foreach(part reference ranges obstacles recipes rooms surfaces sockets)
    add_test(NAME engine.lightFixtures.${part}
             COMMAND light_fixture_tests ${part} "${fixtures}/lightFixtures/reference-plans.json")
endforeach()
foreach(part files light)
    add_test(NAME engine.level.fixtures-${part} COMMAND level_fixtures_tests ${part})
endforeach()
add_test(NAME engine.model.gltf COMMAND model_tests "${assets}/characters/batter/skins/design-b/model.glb")
add_test(NAME engine.character.skins COMMAND character_tests "${assets}")
add_test(NAME engine.bipedShell.fit COMMAND biped_shell_tests "${assets}/characters/batter/skins/model-d" "${fixtures}/bipedShell")
add_test(NAME engine.character.crawler-j COMMAND figure_skin_tests "${assets}" crawler-j)
foreach(figure batter bat crawler seed)
    add_test(NAME engine.figures.${figure} COMMAND figures_tests ${figure})
endforeach()
foreach(figure batter crawler)
    add_test(NAME engine.character.${figure}-prototype COMMAND figure_skin_tests "${assets}" ${figure})
endforeach()
add_test(NAME engine.geometry.contours COMMAND contour_tests)
add_test(NAME engine.geometry.booleans COMMAND polygon_boolean_tests)
add_test(NAME engine.buildings.shapes COMMAND building_tests)
add_test(NAME engine.buildings.material COMMAND building_material_tests)
add_test(NAME engine.buildings.supports COMMAND support_tests)
add_test(NAME engine.buildings.platforms COMMAND platform_tests)
add_test(NAME engine.buildings.windows COMMAND window_tests)
add_test(NAME engine.rhizome.surfaces COMMAND rhizome_surface_tests)
add_test(NAME engine.rhizome.growth COMMAND rhizome_growth_tests)
add_test(NAME engine.rhizome.plant COMMAND rhizome_plant_tests)
add_test(NAME engine.rhizome.preferences COMMAND rhizome_preference_tests)
foreach(room examples/greenhouse:tall-house examples/greenhouse:propagation examples/windows:long-hall
             examples/windows:tower examples/windows:half-buried demos/three-rooms:hall
             examples/set-in-rock-2:tunnel-8)
    string(REPLACE ":" ";" room "${room}")
    list(GET room 0 level)
    list(GET room 1 room)
    add_test(NAME engine.rhizome.building.${room}
        COMMAND rhizome_building_tests "${assets}/levels/${level}.json" ${room})
endforeach()
add_test(NAME engine.buildings.terrain-cut COMMAND terrain_cut_tests)
add_test(NAME engine.contact.rules COMMAND terrain_contact_tests rules)
add_test(NAME engine.contact.places COMMAND terrain_contact_tests places)
add_test(NAME engine.contact.level COMMAND terrain_contact_tests level "${assets}/levels/examples/set-in-rock.json")
add_test(NAME engine.contact.seeds COMMAND terrain_contact_tests seeds "${assets}/levels/examples/set-in-rock.json")
add_test(NAME engine.level.terrain COMMAND level_terrain_tests)
add_test(NAME engine.level.daylight COMMAND level_daylight_tests "${assets}/levels/examples/set-in-rock-2.json")
add_test(NAME engine.level.buildings COMMAND level_buildings_tests)
add_test(NAME engine.runtime.building-scene COMMAND building_scene_tests "${assets}/levels/examples/set-in-rock.json")
add_test(NAME engine.runtime.level-lamps COMMAND level_lamps_tests)
foreach(place "set-in-rock:vault" "windows:half-buried")
    string(REPLACE ":" ";" place "${place}")
    list(GET place 0 level)
    list(GET place 1 room)
    add_test(NAME engine.runtime.identity-${level} COMMAND identity_tests "${assets}/levels/examples/${level}.json" ${room})
endforeach()
add_test(NAME engine.render.tile-levels COMMAND detail_tests)

# The maps of the buildings' ceramic against the rules of their folder's README.
prkos_engine_test_program(ceramic_tile_tests ceramicTileTests.cpp INTERNAL
    LIBS prkos::render nlohmann_json::nlohmann_json)
add_test(NAME engine.render.ceramic-tile COMMAND ceramic_tile_tests "${assets}/materials")

# Which tiles a resting and a moving view ask for.
prkos_engine_test_program(terrain_demand_tests terrainDemandTests.cpp INTERNAL LIBS prkos::render)
add_test(NAME engine.render.terrain-demand COMMAND terrain_demand_tests)

# Which triangles of the buildings a view is given.
prkos_engine_test_program(triangle_runs_tests triangleRunsTests.cpp INTERNAL LIBS prkos::render)
add_test(NAME engine.render.triangle-runs COMMAND triangle_runs_tests)

# The terrain's GPU shading against the painter's picture, and the sun's shadows of rock and buildings. Needs an
# SDL GPU device (no window); skipped (exit code 77) without one.
prkos_engine_test_program(terrain_shading_tests terrainShadingTests.cpp INTERNAL
    LIBS prkos::render nlohmann_json::nlohmann_json)
add_dependencies(terrain_shading_tests prkos_assets)
add_test(NAME engine.render.terrain-shading COMMAND terrain_shading_tests
    "${fixtures}/terrain" "${assets}/materials/terrain/gen" "${PRKOS_STAGED_ASSETS}")
set_tests_properties(engine.render.terrain-shading PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# What the terrain layer lists and reports while tiles are late. Needs an SDL GPU device (no window); skipped
# (exit code 77) without one.
prkos_engine_test_program(terrain_layer_tests terrainLayerTests.cpp LIBS prkos::render)
add_dependencies(terrain_layer_tests prkos_assets)
add_test(NAME engine.render.terrain-layer COMMAND terrain_layer_tests "${PRKOS_STAGED_ASSETS}")
set_tests_properties(engine.render.terrain-layer PROPERTIES SKIP_RETURN_CODE 77 LABELS gui TIMEOUT 120
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
# Aether's passes on the GPU against the CPU reference (aetherGpu.hpp); skipped without a GPU device. A
# software Vulkan driver is accepted: VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json runs it on lavapipe.
prkos_engine_test_program(aether_gpu_tests aetherGpuTests.cpp LIBS prkos::render)
add_dependencies(aether_gpu_tests prkos_shaders)
add_test(NAME engine.render.aether-gpu COMMAND aether_gpu_tests "${PRKOS_STAGED_ASSETS}"
    "${PRKOS_ENGINE_SOURCE_DIR}/aether/tests/fixtures")
set_tests_properties(engine.render.aether-gpu PROPERTIES SKIP_RETURN_CODE 77 LABELS gui TIMEOUT 300)

# A backdrop on the GPU against the same pass on the CPU.
prkos_engine_test_program(backdrop_gpu_tests backdropGpuTests.cpp LIBS prkos::render)
add_dependencies(backdrop_gpu_tests prkos_assets)
add_test(NAME engine.render.backdrop COMMAND backdrop_gpu_tests "${PRKOS_STAGED_ASSETS}")
set_tests_properties(engine.render.backdrop PROPERTIES SKIP_RETURN_CODE 77 LABELS gui TIMEOUT 60
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The textures filled again and again. Needs an SDL GPU device (no window); skipped (exit code 77) without one.
prkos_engine_test_program(texture_store_tests textureStoreTests.cpp INTERNAL LIBS prkos::render)
add_test(NAME engine.render.texture-store COMMAND texture_store_tests)
set_tests_properties(engine.render.texture-store PROPERTIES SKIP_RETURN_CODE 77 LABELS gui TIMEOUT 60
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The batter standing in a level, drawn by the renderer's model pass: by hand as PNG pictures and what the pass
# costs (model_probe <staged assets> <asset sources> <output folder> <level.json> [shot ...]); as a test, no
# model changes nothing and her pictures match golden/render.models.txt. Needs an SDL GPU device (no window);
# skipped (exit code 77) without one.
prkos_engine_test_program(model_probe modelProbe.cpp LIBS prkos::runtime prkos::character)
add_dependencies(model_probe prkos_assets)
add_test(NAME engine.render.models COMMAND model_probe "${PRKOS_STAGED_ASSETS}" "${assets}"
    "${CMAKE_CURRENT_BINARY_DIR}/model-pass" "${assets}/levels/examples/set-in-rock.json"
    --check "${CMAKE_CURRENT_SOURCE_DIR}/golden/render.models.txt")
set_tests_properties(engine.render.models PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The generated figures (the prototype skins: the batter, her bat, the Crawler) posed and drawn by the model pass
# in plain light, as PNG pictures to compare with the animation prototype's drawings (figures_probe <staged
# assets> <asset sources> <output folder>). Needs an SDL GPU device (no window); skipped (exit code 77) without
# one.
if(PRKOS_BUILD_PROBES)
    prkos_engine_test_program(figures_probe figuresProbe.cpp LIBS prkos::render prkos::character)
    add_dependencies(figures_probe prkos_assets)
    add_test(NAME engine.render.figures COMMAND figures_probe "${PRKOS_STAGED_ASSETS}" "${assets}"
        "${CMAKE_CURRENT_BINARY_DIR}/figures")
    set_tests_properties(engine.render.figures PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
        ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
    # How the buildings of a level hold each other up, as JSON for a drawing script (structure_probe
    # level.json [--ground x y ...] [--surfaces]): every support's graph, outline and what it stands on.
    prkos_engine_test_program(structure_probe structureProbe.cpp LIBS prkos::level)
endif()

add_subdirectory(terrain)
add_subdirectory(motion)

# ---- golden snapshots -------------------------------------------------------------------------
# Every level is run through all generators and compared with a committed digest.
set(snapshot_inputs)
file(GLOB level_files CONFIGURE_DEPENDS "${assets}/levels/*/*.json" "${fixtures}/levels/*.json")
foreach(file IN LISTS level_files)
    list(APPEND snapshot_inputs "level:${file}")
endforeach()
set(golden "${CMAKE_CURRENT_SOURCE_DIR}/golden")
add_test(NAME engine.snapshot COMMAND engine_snapshot check "${golden}" ${snapshot_inputs})
add_custom_target(update-snapshots
    COMMAND engine_snapshot write "${golden}" ${snapshot_inputs}
    COMMENT "Rewriting golden snapshots: review the diff before committing" VERBATIM)
prkos_engine_test_program(occlusion_tests occlusionTests.cpp LIBS prkos::sokrat)
add_test(NAME engine.sokrat.occlusion COMMAND occlusion_tests)
