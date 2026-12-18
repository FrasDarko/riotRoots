# Seed & Sprocket: the game. Built on Prkos Engine, playing levels authored in Foundry.
#
#   play/   the game's rules, headless: courses, batters, the Crawler, seeds, hits, controls, sessions
#   app/    process entry point
#   game/   the session: options, loaded world, camera, simulation loop and drawing
#   tests/  game.play.* (fixtures/: values recorded from the animation prototype)
#
# Sources include each other relative to this folder, e.g. #include "game/world.hpp", "play/session.hpp".

# The play library: no SDL, no drawing, no clock; deterministic like the engine's motion modules.
file(GLOB play_sources CONFIGURE_DEPENDS play/*.cpp)
add_library(seedAndSprocket_play STATIC ${play_sources})
add_library(seedAndSprocket::play ALIAS seedAndSprocket_play)
target_include_directories(seedAndSprocket_play PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(seedAndSprocket_play PUBLIC cxx_std_20)
target_link_libraries(seedAndSprocket_play
    PUBLIC prkos::animator prkos::crawler prkos::ballistics prkos::strike prkos::input prkos::collision
    PRIVATE nlohmann_json::nlohmann_json)
prkos_warnings(seedAndSprocket_play)
prkos_deterministic_math(seedAndSprocket_play)

if(NOT PRKOS_BUILD_GAME)
    return() # Puppetworks asked for the play library only
endif()

file(GLOB game_sources CONFIGURE_DEPENDS app/*.cpp game/*.cpp)
add_executable(seed-and-sprocket ${game_sources})
target_include_directories(seed-and-sprocket PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(seed-and-sprocket PRIVATE prkos::engine seedAndSprocket::play)
add_dependencies(seed-and-sprocket prkos_assets)
prkos_warnings(seed-and-sprocket)
prkos_windows_runtime(seed-and-sprocket)

if(BUILD_TESTING)
    add_test(NAME seed-and-sprocket.version COMMAND seed-and-sprocket --version)
    set_tests_properties(seed-and-sprocket.version PROPERTIES
        PASS_REGULAR_EXPRESSION "^seed-and-sprocket ${PRKOS_ENGINE_VERSION}")
    add_test(NAME seed-and-sprocket.rejects-unknown-option COMMAND seed-and-sprocket --no-such-option)
    set_tests_properties(seed-and-sprocket.rejects-unknown-option PROPERTIES
        PASS_REGULAR_EXPRESSION "unknown option '--no-such-option'")
    add_subdirectory(tests)
endif()
