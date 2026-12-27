# Seed & Sprocket: the game. Built on Prkos Engine, playing levels authored in Foundry.
#
#   play/   the game's rules, headless: courses, batters, the Crawler, seeds, hits, controls, sessions
#   puppetMaster/  what characters can do, measured on the play library or read off its tunings (headless)
#   arena/  a level's ground as the arena they are played in, and where characters start (headless)
#   enemies/  a level's enemies: how each kind moves, what a bat does to it and what it runs into (headless)
#   practice/  what --practice adds: any number of enemies, slow motion, the strike's numbers (headless)
#   director/  the camera: play, the player's own flight and staged shots (headless)
#   view/   what is worked out about a picture: panels, marks, how far loading is (headless)
#   stage/  a session shown with the renderer: skins on the GPU, characters and seeds as model instances
#   app/    process entry point
#   game/   the session: options, loaded world, simulation loop and drawing
#   tests/  game.play.* (fixtures/: values recorded from the animation prototype), game.camera.*, game.arena.*
#
# Sources include each other relative to this folder, e.g. #include "game/world.hpp", "play/session.hpp".

# The play library: no SDL, no drawing, no clock; deterministic like the engine's motion modules.
file(GLOB play_sources CONFIGURE_DEPENDS play/*.cpp)
add_library(seedAndSprocket_play STATIC ${play_sources})
add_library(seedAndSprocket::play ALIAS seedAndSprocket_play)
target_include_directories(seedAndSprocket_play PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(seedAndSprocket_play PUBLIC cxx_std_20)
target_link_libraries(seedAndSprocket_play
    PUBLIC prkos::animator prkos::layers prkos::crawler prkos::ballistics prkos::strike prkos::input prkos::collision
        prkos::profile
    PRIVATE prkos::schrodinger nlohmann_json::nlohmann_json)
prkos_warnings(seedAndSprocket_play)
prkos_deterministic_math(seedAndSprocket_play)

# The enemies: a kind's behaviour each, stepped with a session. Headless and deterministic like play.
file(GLOB enemies_sources CONFIGURE_DEPENDS enemies/*.cpp)
add_library(seedAndSprocket_enemies STATIC ${enemies_sources})
add_library(seedAndSprocket::enemies ALIAS seedAndSprocket_enemies)
target_include_directories(seedAndSprocket_enemies PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(seedAndSprocket_enemies PUBLIC cxx_std_20)
target_link_libraries(seedAndSprocket_enemies PUBLIC seedAndSprocket::play prkos::schrodinger prkos::buildings)
prkos_warnings(seedAndSprocket_enemies)
prkos_deterministic_math(seedAndSprocket_enemies)

# PuppetMaster: measures characters and reads what they can do. Used by Puppetworks and the tests; the game
# itself runs no experiment and does not link it.
file(GLOB puppet_master_sources CONFIGURE_DEPENDS puppetMaster/*.cpp)
add_library(seedAndSprocket_puppetMaster STATIC ${puppet_master_sources})
add_library(seedAndSprocket::puppetMaster ALIAS seedAndSprocket_puppetMaster)
target_include_directories(seedAndSprocket_puppetMaster PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(seedAndSprocket_puppetMaster PUBLIC cxx_std_20)
target_link_libraries(seedAndSprocket_puppetMaster PUBLIC seedAndSprocket::play prkos::profile)
prkos_warnings(seedAndSprocket_puppetMaster)
prkos_deterministic_math(seedAndSprocket_puppetMaster)

# The stage: used by the game and by Puppetworks, so it is built for either.
file(GLOB stage_sources CONFIGURE_DEPENDS stage/*.cpp)
add_library(seedAndSprocket_stage STATIC ${stage_sources})
add_library(seedAndSprocket::stage ALIAS seedAndSprocket_stage)
target_include_directories(seedAndSprocket_stage PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(seedAndSprocket_stage PUBLIC cxx_std_20)
target_link_libraries(seedAndSprocket_stage
    PUBLIC seedAndSprocket::play prkos::character prkos::figures prkos::render prkos::biped prkos::crawler)
prkos_warnings(seedAndSprocket_stage)

if(NOT PRKOS_BUILD_GAME)
    return() # Puppetworks asked for the play and stage libraries only
endif()

# A level's ground as the arena of a session: headless.
file(GLOB arena_sources CONFIGURE_DEPENDS arena/*.cpp)
add_library(seedAndSprocket_arena STATIC ${arena_sources})
add_library(seedAndSprocket::arena ALIAS seedAndSprocket_arena)
target_include_directories(seedAndSprocket_arena PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(seedAndSprocket_arena PUBLIC cxx_std_20)
target_link_libraries(seedAndSprocket_arena PUBLIC seedAndSprocket::play prkos::level)
prkos_warnings(seedAndSprocket_arena)

# The camera: headless, and it knows neither the rules of play nor a level.
file(GLOB director_sources CONFIGURE_DEPENDS director/*.cpp)
add_library(seedAndSprocket_director STATIC ${director_sources})
add_library(seedAndSprocket::director ALIAS seedAndSprocket_director)
target_include_directories(seedAndSprocket_director PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(seedAndSprocket_director PUBLIC cxx_std_20)
target_link_libraries(seedAndSprocket_director PUBLIC prkos::geometry prkos::math prkos::sokrat
    PRIVATE nlohmann_json::nlohmann_json)
prkos_warnings(seedAndSprocket_director)

# What is worked out about a picture before it is drawn: headless.
file(GLOB view_sources CONFIGURE_DEPENDS view/*.cpp)
add_library(seedAndSprocket_view STATIC ${view_sources})
add_library(seedAndSprocket::view ALIAS seedAndSprocket_view)
target_include_directories(seedAndSprocket_view PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(seedAndSprocket_view PUBLIC cxx_std_20)
target_link_libraries(seedAndSprocket_view PUBLIC prkos::geometry prkos::sokrat prkos::aether)
prkos_warnings(seedAndSprocket_view)

# Practising in the running game (--practice): headless.
file(GLOB practice_sources CONFIGURE_DEPENDS practice/*.cpp)
add_library(seedAndSprocket_practice STATIC ${practice_sources})
add_library(seedAndSprocket::practice ALIAS seedAndSprocket_practice)
target_include_directories(seedAndSprocket_practice PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(seedAndSprocket_practice PUBLIC cxx_std_20)
target_link_libraries(seedAndSprocket_practice
    PUBLIC seedAndSprocket::play seedAndSprocket::enemies seedAndSprocket::view)
prkos_warnings(seedAndSprocket_practice)

file(GLOB game_sources CONFIGURE_DEPENDS app/*.cpp game/*.cpp)
add_executable(seed-and-sprocket ${game_sources})
target_include_directories(seed-and-sprocket PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(seed-and-sprocket PRIVATE prkos::engine seedAndSprocket::play seedAndSprocket::arena
    seedAndSprocket::enemies seedAndSprocket::practice seedAndSprocket::director
    seedAndSprocket::view seedAndSprocket::stage nlohmann_json::nlohmann_json)
add_dependencies(seed-and-sprocket prkos_assets)
prkos_warnings(seed-and-sprocket)
prkos_windows_runtime(seed-and-sprocket)

if(BUILD_TESTING)
    add_test(NAME seed-and-sprocket.version COMMAND seed-and-sprocket --version)
    set_tests_properties(seed-and-sprocket.version PROPERTIES
        PASS_REGULAR_EXPRESSION "^seed-and-sprocket .*Prkos Engine ${PRKOS_ENGINE_VERSION}")
    add_test(NAME seed-and-sprocket.rejects-unknown-option COMMAND seed-and-sprocket --no-such-option)
    set_tests_properties(seed-and-sprocket.rejects-unknown-option PROPERTIES
        PASS_REGULAR_EXPRESSION "unknown option '--no-such-option'")
    add_test(NAME seed-and-sprocket.aether-rejects-unknown-edges
             COMMAND seed-and-sprocket --fog-edges missing)
    set_tests_properties(seed-and-sprocket.aether-rejects-unknown-edges PROPERTIES
        PASS_REGULAR_EXPRESSION "fog-edges needs")
    add_test(NAME seed-and-sprocket.aether-rejects-unknown-method
             COMMAND seed-and-sprocket --aether-shadows missing)
    set_tests_properties(seed-and-sprocket.aether-rejects-unknown-method PROPERTIES
        PASS_REGULAR_EXPRESSION "aether-shadows needs")
    add_test(NAME seed-and-sprocket.lantern-hall
             COMMAND seed-and-sprocket --lantern-hall --hidden
                --focus 24 -4 48 --focus-shadows --adaptive-smoke --size 640 400 --frames 5)
    set_tests_properties(seed-and-sprocket.lantern-hall PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "Aether world method=rhrc .*lights=[1-9][0-9]* capsules=[1-9]"
        FAIL_REGULAR_EXPRESSION "Aether failed")
    add_test(NAME seed-and-sprocket.lantern-hall-overview
             COMMAND seed-and-sprocket --lantern-hall --hidden
                     --focus 24 -36 480 --size 640 400 --frames 5)
    set_tests_properties(seed-and-sprocket.lantern-hall-overview PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "Aether world method=rhrc .*lights=[1-9][0-9]* capsules="
        FAIL_REGULAR_EXPRESSION "Aether failed")
    add_test(NAME seed-and-sprocket.explosion
             COMMAND seed-and-sprocket --lantern-hall --demo --built-in-movement --hidden --no-lamps --fog 0 --no-fog-shadows
                     --focus 24 -4 48 --explode 23 -.25 --size 320 180 --frames 240)
    set_tests_properties(seed-and-sprocket.explosion PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "Aether particle contacts=[1-9][0-9]* particles=0 instances=0 manual=1"
        FAIL_REGULAR_EXPRESSION "Aether failed")
    # Orbs, their light and their effects among the lamps.
    add_test(NAME seed-and-sprocket.enemies
             COMMAND seed-and-sprocket --lantern-hall --hidden --demo --built-in-movement --enemies 12
                     --size 320 180 --frames 60)
    set_tests_properties(seed-and-sprocket.enemies PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "Enemies: [1-9][0-9]* pollen orbs.*frames=60"
        FAIL_REGULAR_EXPRESSION "Aether failed")
    add_test(NAME seed-and-sprocket.explosion-light
             COMMAND seed-and-sprocket --lantern-hall --demo --built-in-movement --hidden --no-lamps --fog .2
                     --explode 22 -1 --explode 26 -1 --size 640 360 --frames 4)
    set_tests_properties(seed-and-sprocket.explosion-light PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "Aether world method=rhrc .*transfer=1 lights=2 "
        FAIL_REGULAR_EXPRESSION "Aether failed")
    add_test(NAME seed-and-sprocket.aether-world
             COMMAND seed-and-sprocket --hidden --demo --built-in-movement --meadow-lab --fog .19 --aether-shadows auto
                --day-start .06 --size 640 360 --frames 5)
    set_tests_properties(seed-and-sprocket.aether-world PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "Aether world method=local requested=auto transfer=1 lights=2 capsules=[1-9][0-9]* plants=[1-9]"
        FAIL_REGULAR_EXPRESSION "Aether failed")
    add_test(NAME seed-and-sprocket.aether-rhrc
             COMMAND seed-and-sprocket --hidden --demo --built-in-movement --fog .22 --aether-shadows rhrc --size 640 360 --frames 3)
    set_tests_properties(seed-and-sprocket.aether-rhrc PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "Aether world method=rhrc requested=rhrc transfer=1 lights=[1-9][0-9]* capsules=[1-9]"
        FAIL_REGULAR_EXPRESSION "Aether failed")
    add_test(NAME seed-and-sprocket.aether-overview
             COMMAND seed-and-sprocket --hidden --focus 32 14 64 --sweep --fog .22 --aether-shadows rhrc
                --size 1280 720 --frames 12)
    set_tests_properties(seed-and-sprocket.aether-overview PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "Aether world method=rhrc requested=rhrc transfer=1 .*grid=128x"
        FAIL_REGULAR_EXPRESSION "Aether failed")
    # Every example level with characters in it, a few frames, no window. They need a GPU (label gui).
    file(GLOB example_levels "${PROJECT_SOURCE_DIR}/assets/levels/examples/*.json")
    add_test(NAME seed-and-sprocket.meadow-lab
             COMMAND seed-and-sprocket --meadow-lab --hidden --demo --built-in-movement --no-lamps --frames 45)
    set_tests_properties(seed-and-sprocket.meadow-lab PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "Vegetation ready: .* [1-9][0-9]* flowers")
    foreach(level ${example_levels})
        get_filename_component(level_name "${level}" NAME_WE)
        add_test(NAME seed-and-sprocket.play.${level_name}
                 COMMAND seed-and-sprocket "${level}" --frames 60 --hidden)
        set_tests_properties(seed-and-sprocket.play.${level_name} PROPERTIES LABELS gui)
    endforeach()
    # The camera's fastest trips through the widest example level: never a hole in the rock, however late its
    # detail is.
    foreach(route fall44 turn20 zoom overview)
        add_test(NAME seed-and-sprocket.route.${route}
                 COMMAND seed-and-sprocket "${PROJECT_SOURCE_DIR}/assets/levels/examples/set-in-rock-2.json"
                         --focus 290 -50 8 --route ${route} --require-cover --hidden)
        set_tests_properties(seed-and-sprocket.route.${route} PROPERTIES LABELS gui)
    endforeach()
    # The same when the player changes to a character at the other end of the level and back.
    add_test(NAME seed-and-sprocket.route.switch
             COMMAND seed-and-sprocket "${PROJECT_SOURCE_DIR}/assets/levels/examples/set-in-rock-2.json"
                     --spawn 112 20 --crawler-spawn 290 20 --route switch --require-cover --hidden)
    set_tests_properties(seed-and-sprocket.route.switch PROPERTIES LABELS gui)
    # A frame rate nothing holds: what is drawn gets coarser, as far as it may.
    add_test(NAME seed-and-sprocket.quality
             COMMAND seed-and-sprocket "${PROJECT_SOURCE_DIR}/assets/levels/examples/set-in-rock-2.json" --hidden
                     --demo --built-in-movement --sync --frames 400 --target-fps 1000 --least-detail half)
    set_tests_properties(seed-and-sprocket.quality PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "Quality, (shadows|rock) full -> half")
    # Play is the same however it is drawn and wherever the camera looks.
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(NAME seed-and-sprocket.fog-actors
                 COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/compareFogActors.py"
                         "$<TARGET_FILE:seed-and-sprocket>"
                         "${PROJECT_SOURCE_DIR}/assets/levels/demos/lantern-hall.json")
        set_tests_properties(seed-and-sprocket.fog-actors PROPERTIES LABELS gui)
        add_test(NAME seed-and-sprocket.fog-lamps
                 COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/compareFogLamps.py"
                         "$<TARGET_FILE:seed-and-sprocket>"
                         "${PROJECT_SOURCE_DIR}/assets/levels/demos/lantern-hall.json")
        set_tests_properties(seed-and-sprocket.fog-lamps PROPERTIES LABELS gui)
        add_test(NAME seed-and-sprocket.play-apart-from-drawing
                 COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/comparePlay.py"
                         "$<TARGET_FILE:seed-and-sprocket>"
                         "${PROJECT_SOURCE_DIR}/assets/levels/examples/set-in-rock.json")
        set_tests_properties(seed-and-sprocket.play-apart-from-drawing PROPERTIES LABELS gui)
        # Shadows kept from frame to frame are those cast anew, in the sun, the night light and the lamps.
        add_test(NAME seed-and-sprocket.shadows-through-a-day
                 COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/compareDay.py"
                         "$<TARGET_FILE:seed-and-sprocket>"
                         "${PROJECT_SOURCE_DIR}/assets/levels/examples/set-in-rock-2.json")
        set_tests_properties(seed-and-sprocket.shadows-through-a-day PROPERTIES LABELS gui)
    endif()
    add_subdirectory(tests)
endif()

if(PRKOS_ATLAS)
    target_link_libraries(seed-and-sprocket PRIVATE atlas_ui)
endif()
if(PRKOS_ATLAS AND BUILD_TESTING)
    if(Python3_FOUND)
        add_test(NAME atlas.scenario COMMAND "${Python3_EXECUTABLE}"
                 "${PROJECT_SOURCE_DIR}/tools/atlas/scenario.py" "$<TARGET_FILE:seed-and-sprocket>")
        set_tests_properties(atlas.scenario PROPERTIES LABELS gui)
    else()
        add_test(NAME atlas.scenario COMMAND seed-and-sprocket
            --hidden --demo --built-in-movement --atlas scenario --frames 78 --size 1280 720)
        set_tests_properties(atlas.scenario PROPERTIES LABELS gui
            PASS_REGULAR_EXPRESSION "request=34 granted=4 born=4 capacity=0 policy=30")
    endif()
    add_test(NAME atlas.stress COMMAND seed-and-sprocket
        --hidden --demo --built-in-movement --atlas stress --frames 400 --size 1280 720)
    set_tests_properties(atlas.stress PROPERTIES LABELS gui
        PASS_REGULAR_EXPRESSION "ATLAS stress Complete stages=4")
endif()
