# Seed & Sprocket: the game. Built on Prkos Engine, playing levels authored in Foundry.
#
#   app/    process entry point
#   game/   the session: options, loaded world, camera, simulation loop and drawing
#
# Sources include each other relative to this folder, e.g. #include "game/world.hpp".
file(GLOB game_sources CONFIGURE_DEPENDS app/*.cpp game/*.cpp)
add_executable(seed-and-sprocket ${game_sources})
target_include_directories(seed-and-sprocket PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(seed-and-sprocket PRIVATE prkos::engine)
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
endif()
