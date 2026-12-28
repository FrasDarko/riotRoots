# game.play.*: the play library (seedAndSprocket/play) against values recorded from the animation
# prototype (fixtures/, written by the trace scripts of the port) and against its own rules.
link_libraries(prkos::testing) # require(): prkosEngine/tests/support
set(play_fixtures "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

function(play_test_program name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE seedAndSprocket::play nlohmann_json::nlohmann_json)
    # (the engine's helpers for comparing with recorded values: motion/reference.hpp)
    target_include_directories(${name} PRIVATE "${PRKOS_ENGINE_SOURCE_DIR}/tests")
    prkos_warnings(${name})
    prkos_deterministic_math(${name})
    prkos_windows_runtime(${name})
endfunction()

play_test_program(play_reference_tests playReferenceTests.cpp)
play_test_program(play_rules_tests playRulesTests.cpp)

# Keep the rendering test with stage. The play tests have no dependency on the renderer.
add_executable(eye_lights_tests ../stage/tests/eyeLightsTests.cpp)
target_link_libraries(eye_lights_tests PRIVATE seedAndSprocket::stage)
prkos_warnings(eye_lights_tests)
prkos_windows_runtime(eye_lights_tests)
add_test(NAME game.stage.eye-lights COMMAND eye_lights_tests
         "${PROJECT_SOURCE_DIR}/assets/characters/batter/skins/model-d")

# game.movement.*: fixed input sequences against the recordings kept in fixtures/movement.
play_test_program(movement_baseline movementBaseline.cpp)
add_test(NAME game.movement.repeats COMMAND movement_baseline twice)
# What the new wall jump and strike were not meant to change: step for step as before them, up to a slope.
add_test(NAME game.movement.unchanged
         COMMAND movement_baseline to-slopes "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/movement/before"
                 run-and-stop short-and-full-jump double-jump fall-with-roll hill steep-slide aerial
                 under-a-ceiling crawler-runs crawler-climbs)
# The build the layered animation began on: it reads how she moves and strikes, and changes none of it.
add_test(NAME game.movement.animation-only-reads
         COMMAND movement_baseline to-slopes "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/movement/mechanics")
# And from the slope on, as she goes over it since she runs up and down any of them.
add_test(NAME game.movement.slopes
         COMMAND movement_baseline compare "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/movement/slopes"
                 fall-with-roll hill steep-slide strike-rolling)
add_test(NAME game.movement.strikes-change-nothing COMMAND movement_baseline strikes)
add_test(NAME game.movement.down-only-aims COMMAND movement_baseline aims)

# game.strike.*: the swing in the fixed steps: when it hits, what, and where that goes.
play_test_program(swing_clock_tests swingClockTests.cpp)
foreach(rule window presses aim upright recoil seek zone side pace)
    add_test(NAME game.strike.${rule} COMMAND swing_clock_tests ${rule})
endforeach()

# game.layered.*: the batter's layered animation in play.
play_test_program(layered_tests layeredTests.cpp)
foreach(rule through cadence ledges sliding pops smooth slopes tops alive replay holds contact jump arms turns leaps onto-walls leaps-back ends-turns catches chain steer rolls-out rolls ready reads lands)
    add_test(NAME game.layered.${rule} COMMAND layered_tests ${rule})
endforeach()
add_test(NAME game.layered.course
         COMMAND layered_tests course "${PROJECT_SOURCE_DIR}/assets/courses/movement-level.json")
add_test(NAME game.layered.stands
         COMMAND layered_tests stands "${PROJECT_SOURCE_DIR}/assets/courses/obstacle-level.json")

foreach(part throw seeds shot hits session-pitch session-moves session-timing)
    add_test(NAME game.play.reference.${part}
             COMMAND play_reference_tests ${part} "${play_fixtures}/play-${part}.json")
endforeach()
foreach(rule players replay pace crawler kinds swinging strikeables courses presets controls handover commands sliders restart files
        default-movement)
    add_test(NAME game.play.${rule} COMMAND play_rules_tests ${rule} "${PROJECT_SOURCE_DIR}/assets")
endforeach()

# game.enemies.*: the enemies on a flat course with a real batter and her bat.
add_executable(enemies_tests enemiesTests.cpp)
target_link_libraries(enemies_tests PRIVATE seedAndSprocket::enemies)
prkos_warnings(enemies_tests)
prkos_deterministic_math(enemies_tests)
prkos_windows_runtime(enemies_tests)
foreach(rule drift follow rooms hold bat wall thin floor again row collide aim divide closed clean homes anywhere clear)
    add_test(NAME game.enemies.${rule} COMMAND enemies_tests ${rule})
endforeach()

# game.puppet-master.*: what a character can do, measured on the real controller in a session of its own, and
# read off the tunings.
add_executable(puppet_master_tests puppetMasterTests.cpp)
target_link_libraries(puppet_master_tests PRIVATE seedAndSprocket::puppetMaster)
prkos_warnings(puppet_master_tests)
prkos_deterministic_math(puppet_master_tests)
prkos_windows_runtime(puppet_master_tests)
foreach(rule measures repeats changes impossible capabilities)
    add_test(NAME game.puppet-master.${rule} COMMAND puppet_master_tests ${rule})
endforeach()
add_test(NAME game.puppet-master.default-movement
         COMMAND puppet_master_tests default-movement "${PROJECT_SOURCE_DIR}/assets")

# game.camera.travel: the camera on its way to another place; game.director.*: who leads it, how play is framed.
if(PRKOS_BUILD_GAME)
    add_executable(camera_tests cameraTests.cpp)
    target_link_libraries(camera_tests PRIVATE seedAndSprocket::director)
    prkos_warnings(camera_tests)
    prkos_windows_runtime(camera_tests)
    add_test(NAME game.camera.travel COMMAND camera_tests)
    add_executable(director_tests directorTests.cpp)
    target_link_libraries(director_tests PRIVATE seedAndSprocket::director)
    prkos_warnings(director_tests)
    prkos_windows_runtime(director_tests)
    foreach(rule ground ahead jump lands falls speed smooth flown staged switched file)
        add_test(NAME game.director.${rule} COMMAND director_tests ${rule} "${PROJECT_SOURCE_DIR}/assets")
    endforeach()
    add_executable(load_progress_tests loadProgressTests.cpp)
    target_link_libraries(load_progress_tests PRIVATE seedAndSprocket::view)
    prkos_warnings(load_progress_tests)
    prkos_windows_runtime(load_progress_tests)
    add_test(NAME game.loading.progress COMMAND load_progress_tests)
    # The sketch of a launch, against the explosion whose shards it is made of.
    add_executable(launch_sketch_tests launchSketchTests.cpp)
    target_link_libraries(launch_sketch_tests PRIVATE seedAndSprocket::view)
    prkos_warnings(launch_sketch_tests)
    prkos_windows_runtime(launch_sketch_tests)
    add_test(NAME game.launch-sketch
             COMMAND launch_sketch_tests "${PROJECT_SOURCE_DIR}/assets/effects/pollen-burst.json")
endif()

# game.practice.*: what --practice adds to the running game, without its window.
if(PRKOS_BUILD_GAME)
    add_executable(practice_tests practiceTests.cpp)
    target_link_libraries(practice_tests PRIVATE seedAndSprocket::practice)
    prkos_warnings(practice_tests)
    prkos_windows_runtime(practice_tests)
    foreach(rule enemies rooms aim numbers corner sliders)
        add_test(NAME game.practice.${rule} COMMAND practice_tests ${rule})
    endforeach()
endif()

# game.enemies.shown: no picture of an enemy without the enemy.
if(PRKOS_BUILD_GAME)
    add_executable(enemy_effects_tests enemyEffectsTests.cpp)
    target_link_libraries(enemy_effects_tests PRIVATE seedAndSprocket::arena seedAndSprocket::enemies
        seedAndSprocket::view)
    prkos_warnings(enemy_effects_tests)
    prkos_windows_runtime(enemy_effects_tests)
    add_test(NAME game.enemies.shown COMMAND enemy_effects_tests "${PROJECT_SOURCE_DIR}/assets")
endif()

# game.arena.*: a level's ground as the arena of a session (seedAndSprocket/arena). Needs the game's build.
if(PRKOS_BUILD_GAME)
    add_executable(arena_tests arenaTests.cpp)
    target_link_libraries(arena_tests PRIVATE seedAndSprocket::arena seedAndSprocket::enemies)
    prkos_warnings(arena_tests)
    prkos_deterministic_math(arena_tests)
    prkos_windows_runtime(arena_tests)
    foreach(rule holes edges outline spawns chosen built buildings round practice rooms)
        add_test(NAME game.arena.${rule} COMMAND arena_tests ${rule} "${PROJECT_SOURCE_DIR}/assets")
    endforeach()
    add_test(NAME game.arena.levels COMMAND arena_tests level "${PROJECT_SOURCE_DIR}/assets"
             rock-gallery set-in-rock set-in-rock-2 windows)
    add_test(NAME game.arena.session COMMAND arena_tests session "${PROJECT_SOURCE_DIR}/assets" rock-gallery)
endif()

# game.playground.*: the real batter, by the profile Puppetworks exports of her, on a level made to it.
if(PRKOS_BUILD_GAME AND PRKOS_BUILD_PUPPETWORKS)
    add_executable(playground_play_tests playgroundTests.cpp)
    target_link_libraries(playground_play_tests PRIVATE seedAndSprocket::arena)
    prkos_warnings(playground_play_tests)
    prkos_deterministic_math(playground_play_tests)
    prkos_windows_runtime(playground_play_tests)
    foreach(rule tests pits way)
        add_test(NAME game.playground.${rule} COMMAND playground_play_tests ${rule}
                 "${CMAKE_BINARY_DIR}/movement-profile.json" "${PROJECT_SOURCE_DIR}/assets")
        set_tests_properties(game.playground.${rule} PROPERTIES FIXTURES_REQUIRED movement-profile)
    endforeach()
endif()

# game.lantern-hall: the level --lantern-hall plays is the warren its seed gives, and she gets through it.
if(PRKOS_BUILD_GAME AND PRKOS_BUILD_PUPPETWORKS)
    add_executable(lantern_hall_tests lanternHallTests.cpp)
    target_link_libraries(lantern_hall_tests PRIVATE seedAndSprocket::arena Threads::Threads)
    prkos_warnings(lantern_hall_tests)
    prkos_deterministic_math(lantern_hall_tests)
    prkos_windows_runtime(lantern_hall_tests)
    add_test(NAME game.lantern-hall COMMAND lantern_hall_tests "${CMAKE_BINARY_DIR}/movement-profile.json"
             "${PROJECT_SOURCE_DIR}/assets")
    set_tests_properties(game.lantern-hall PROPERTIES FIXTURES_REQUIRED movement-profile)
endif()

add_executable(grass_lab_levels grassLab.cpp)
target_link_libraries(grass_lab_levels PRIVATE prkos::runtime)
prkos_warnings(grass_lab_levels)
prkos_windows_runtime(grass_lab_levels)

if(PRKOS_BUILD_GAME)
    add_test(NAME game.grass.roundtrip COMMAND seed-and-sprocket --grass-test walk
             --no-lamps --hidden --size 960 540)
    set_tests_properties(game.grass.roundtrip PROPERTIES LABELS gui
                         PASS_REGULAR_EXPRESSION "all 13 grass hashes match")
endif()
