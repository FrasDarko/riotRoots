# game.play.*: the play library (seedAndSprocket/play) against values recorded from the animation
# prototype (fixtures/, written by the trace scripts of the port) and against its own rules.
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

foreach(part throw seeds shot hits session-pitch session-moves session-timing)
    add_test(NAME game.play.reference.${part}
             COMMAND play_reference_tests ${part} "${play_fixtures}/play-${part}.json")
endforeach()
foreach(rule players replay kinds strikeables courses presets controls sliders)
    add_test(NAME game.play.${rule} COMMAND play_rules_tests ${rule} "${PROJECT_SOURCE_DIR}/assets")
endforeach()

# game.arena.*: a level's ground as the arena of a session (seedAndSprocket/arena). Needs the game's build.
if(PRKOS_BUILD_GAME)
    add_executable(arena_tests arenaTests.cpp)
    target_link_libraries(arena_tests PRIVATE seedAndSprocket::arena)
    prkos_warnings(arena_tests)
    prkos_deterministic_math(arena_tests)
    prkos_windows_runtime(arena_tests)
    foreach(rule holes edges outline spawns chosen built buildings)
        add_test(NAME game.arena.${rule} COMMAND arena_tests ${rule} "${PROJECT_SOURCE_DIR}/assets")
    endforeach()
    add_test(NAME game.arena.levels COMMAND arena_tests level "${PROJECT_SOURCE_DIR}/assets"
             rock-gallery n623-switchhouse tunnels works set-in-rock)
    add_test(NAME game.arena.session COMMAND arena_tests session "${PROJECT_SOURCE_DIR}/assets" rock-gallery)
endif()
