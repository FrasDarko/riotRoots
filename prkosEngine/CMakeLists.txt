# Prkos Engine: a layered 2D engine with procedural asset generation.
#
# Builds as part of the Seed & Sprocket workspace or on its own for a different game:
#
#     add_subdirectory(prkosEngine)
#     target_link_libraries(myGame PRIVATE prkos::engine)      # everything
#     target_link_libraries(myTool PRIVATE prkos::level)       # or only the layers you need
#
# Layers, lowest first. Each one may include only the layers listed after the arrow.
#
#     buildInfo      version of the engine and every component     -> (nothing)
#     core           identity, deterministic seeds                  -> (nothing)
#     math           3D vectors, quaternions, easing, springs       -> (nothing)
#     collision      a level's solid and its surface, by probing    -> math
#     rig            skeletons, poses, forward and inverse kinematics -> math
#     biped          a two-legged body and its motion on the rig    -> math, collision, rig
#     crawler        a walking machine carried by its legs          -> math, collision
#     platformer     a platformer character's body and its curves   -> math, collision
#     animator       the animation driver of a biped on a platformer body -> math, collision, rig, biped, platformer
#     layers         a biped's pose put together from layers        -> math, rig, biped, platformer, animator
#     ballistics     thrown and struck things against a level       -> math, collision, schrodinger
#     schrodinger    physics: moving bodies, contacts, impacts      -> math, collision
#     profile        what a character can do, measured, as a file   -> (nothing)
#     strike         a striker swept against round and capsule targets -> math
#     input          actions, bindings, a player's controls         -> (nothing)
#     model          3D models as data, read from glTF binary       -> math
#     vegetation     procedural plants and habitat queries          -> core, math, construction
#     construction   shared surfaces and materials             -> math, model
#     figures        the prototype's figures as skinned models      -> math, model, rig, biped, crawler
#     bipedShell     editable biped skins from sections           -> construction, math, model, rig, biped
#     character      models that follow a rig's pose; skins on disk -> math, model, rig, biped, crawler, figures, bipedShell
#     geometry       metric shapes, curves, camera projection       -> core
#     sokrat         what to prepare, show and give up in play    -> geometry
#     backdrops      pictures of what lies far behind a level      -> (nothing)
#     terrain        procedural rock terrain from walk curves       -> (nothing)
#     terrainPaint   paints terrain scenes into pictures on the CPU -> terrain
#     buildings      buildings cast in one piece from rectangles    -> geometry
#     lightFixtures  lamps cast into the rooms of buildings       -> buildings
#     rhizome        what grows over the surfaces of buildings     -> math, geometry, buildings
#     terrainContact what buildings set into the rock leave on it  -> buildings, terrain
#     level          level document, its terrain and buildings      -> buildings, terrain
#     render         terrain tiles, buildings, models on SDL GPU    -> sokrat, buildings, terrainContact, terrainPaint, model
#     runtime        level -> render scene assembly                 -> level, render
#     platform       window, GPU device, input devices (SDL)        -> geometry, input
cmake_minimum_required(VERSION 3.25)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(prkosEngine LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    include(CTest)
endif()
# The engine's version, raised by hand in version.txt; buildInfo/ adds what git knows.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS version.txt)
file(STRINGS version.txt prkos_version LIMIT_COUNT 1)
set(PRKOS_ENGINE_VERSION "${prkos_version}" CACHE INTERNAL "Prkos Engine version, major.minor")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(PrkosEngineBuild)
include(PrkosEngineDependencies)

if(BUILD_TESTING)
    # What every test program may include (tests/support). A folder of tests asks for it with link_libraries.
    add_library(prkos_testing INTERFACE)
    target_include_directories(prkos_testing INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/tests/support")
    add_library(prkos::testing ALIAS prkos_testing)
endif()

add_subdirectory(buildInfo) # first: the other modules register with it
add_subdirectory(core)
add_subdirectory(math)
add_subdirectory(settings)
add_subdirectory(collision)
add_subdirectory(motion/rig)
add_subdirectory(motion/biped)
add_subdirectory(motion/crawler)
add_subdirectory(motion/platformer)
add_subdirectory(motion/animator)
add_subdirectory(motion/layers)
add_subdirectory(motion/ballistics)
add_subdirectory(schrodinger)
add_subdirectory(motion/profile)
add_subdirectory(strike)
add_subdirectory(input)
add_subdirectory(model)
add_subdirectory(procgen/construction)
add_subdirectory(procgen/vegetation)
add_subdirectory(procgen/figures)
add_subdirectory(procgen/bipedShell)
add_subdirectory(character)
add_subdirectory(geometry)
add_subdirectory(sokrat)
add_subdirectory(procgen/backdrops)
add_subdirectory(aether)
add_subdirectory(procgen/terrain)
add_subdirectory(procgen/terrainPaint)
add_subdirectory(procgen/buildings)
add_subdirectory(procgen/interiors)
add_subdirectory(procgen/lightFixtures)
add_subdirectory(procgen/terrainContact)
add_subdirectory(procgen/playground)
add_subdirectory(procgen/warren)
add_subdirectory(rhizome)
add_subdirectory(level)
add_subdirectory(render)
add_subdirectory(runtime)
add_subdirectory(platform)

# One name for games that want the whole engine.
add_library(prkos_engine INTERFACE)
target_link_libraries(prkos_engine INTERFACE
    prkos::buildInfo prkos::core prkos::math prkos::settings prkos::collision prkos::rig prkos::biped prkos::crawler prkos::platformer prkos::animator prkos::layers prkos::ballistics prkos::schrodinger prkos::profile prkos::strike
    prkos::input prkos::model prkos::construction prkos::vegetation prkos::figures prkos::bipedShell prkos::character prkos::geometry prkos::sokrat prkos::backdrops prkos::terrain prkos::terrainPaint
    prkos::buildings prkos::interiors prkos::lightFixtures prkos::terrainContact prkos::rhizome prkos::level prkos::render prkos::runtime prkos::platform prkos::aether)
add_library(prkos::engine ALIAS prkos_engine)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
