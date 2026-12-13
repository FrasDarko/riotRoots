# Riot Roots: the game. Built on Riot Engine, playing levels authored in Foundry.
add_executable(riot-roots app/main.cpp)
target_include_directories(riot-roots PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(riot-roots PRIVATE riot::engine)
add_dependencies(riot-roots riot_assets)
riot_warnings(riot-roots)
riot_windows_runtime(riot-roots)

if(BUILD_TESTING)
    add_test(NAME riot-roots.version COMMAND riot-roots --version)
    set_tests_properties(riot-roots.version PROPERTIES
        PASS_REGULAR_EXPRESSION "^riot-roots ${RIOT_ENGINE_VERSION}")
endif()
