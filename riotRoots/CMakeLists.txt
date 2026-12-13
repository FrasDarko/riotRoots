# Riot Roots: the game. Built on Riot Engine, playing levels authored in Foundry.
#
#   app/    process entry point
#   game/   the session: options, loaded world, camera, simulation loop and drawing
#
# Sources include each other relative to this folder, e.g. #include "game/world.hpp".
file(GLOB game_sources CONFIGURE_DEPENDS app/*.cpp game/*.cpp)
add_executable(riot-roots ${game_sources})
target_include_directories(riot-roots PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(riot-roots PRIVATE riot::engine)
add_dependencies(riot-roots riot_assets)
riot_warnings(riot-roots)
riot_windows_runtime(riot-roots)

if(BUILD_TESTING)
    add_test(NAME riot-roots.version COMMAND riot-roots --version)
    set_tests_properties(riot-roots.version PROPERTIES
        PASS_REGULAR_EXPRESSION "^riot-roots ${RIOT_ENGINE_VERSION}")
    add_test(NAME riot-roots.rejects-unknown-option COMMAND riot-roots --no-such-option)
    set_tests_properties(riot-roots.rejects-unknown-option PROPERTIES
        PASS_REGULAR_EXPRESSION "unknown option '--no-such-option'")
endif()
