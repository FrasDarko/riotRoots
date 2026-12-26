# Seed & Sprocket workspace: Prkos Engine, the Foundry level editor and the Seed & Sprocket game.
#
#   prkosEngine/      reusable engine (static libraries, one per layer)
#   foundry/          procedural level editor built on the engine
#   seedAndSprocket/  the game, built on the engine and on levels authored in Foundry
#   toolkit/          what the desktop tools share: Dear ImGui lifetime, graph editor, parameter panel
#   puppetworks/      character and movement workbench (rig, curves) built on the engine and the toolkit
#   michelsonMorley/  workbench of Aether effects (authoring, preview scenes, lighting, cost) on the engine
#   nursery/           procedural plant workbench
#   assets/           all media: materials, levels, terrain studies, source art, history
#
# Quick start:   cmake --workflow --preset check      (configure + build + test, Release)
# See docs/DEVELOPMENT.md for the full workflow.
cmake_minimum_required(VERSION 3.25)
project(seedAndSprocket LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PRKOS_WARNINGS_AS_ERRORS "Fail the build on any first-party compiler warning" OFF)
option(PRKOS_BUILD_FOUNDRY "Build the Foundry level editor" ON)
option(PRKOS_BUILD_GAME "Build the Seed & Sprocket game" ON)
option(PRKOS_BUILD_PUPPETWORKS "Build the Puppetworks character and movement workbench" ON)
option(PRKOS_BUILD_MICHELSON_MORLEY "Build the MichelsonMorley workbench of Aether effects" ON)
option(PRKOS_BUILD_NURSERY "Build the Nursery plant workbench" ON)
option(PRKOS_BUILD_PROBES "Build interactive GPU measurement tools (Linux desktop only)" ON)
option(PRKOS_ENABLE_LTO "Link-time optimization for shipping builds" OFF)

option(PRKOS_SHIPPING "Exclude development instrumentation" OFF)
option(PRKOS_ATLAS "Build the in-game ATLAS console" OFF)
option(PRKOS_ATLAS_DEEP "Enable time-limited visual diagnostics" OFF)
option(PRKOS_ATLAS_BRIDGE "Enable read-only runtime snapshot export" OFF)
if(PRKOS_SHIPPING OR NOT PRKOS_BUILD_GAME)
    set(PRKOS_ATLAS OFF)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Every executable lands in one folder and finds its media in <that folder>/assets.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(PRKOS_STAGED_ASSETS "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets")
set(PRKOS_ASSETS_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/assets")

if(PRKOS_ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT prkos_ipo_supported OUTPUT prkos_ipo_message)
    if(prkos_ipo_supported)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    else()
        message(WARNING "Link-time optimization unavailable: ${prkos_ipo_message}")
    endif()
endif()

include(CTest)

add_subdirectory(prkosEngine)
if(PRKOS_ATLAS)
    target_compile_definitions(prkos_sokrat PUBLIC PRKOS_INSPECT_VIEW)
endif()
include(PrkosAssets)

# Numbers of the programs and shared libraries beside the engine, for --version.
prkos_version_component(foundry "${CMAKE_CURRENT_SOURCE_DIR}/foundry")
prkos_version_component(seed-and-sprocket "${CMAKE_CURRENT_SOURCE_DIR}/seedAndSprocket")
prkos_version_component(puppetworks "${CMAKE_CURRENT_SOURCE_DIR}/puppetworks")
prkos_version_component(michelson-morley "${CMAKE_CURRENT_SOURCE_DIR}/michelsonMorley")
prkos_version_component(nursery "${CMAKE_CURRENT_SOURCE_DIR}/nursery")
prkos_version_component(toolkit "${CMAKE_CURRENT_SOURCE_DIR}/toolkit")
prkos_version_component(atlas "${CMAKE_CURRENT_SOURCE_DIR}/atlas")

if(PRKOS_BUILD_FOUNDRY OR PRKOS_BUILD_PUPPETWORKS OR PRKOS_BUILD_MICHELSON_MORLEY OR PRKOS_BUILD_NURSERY OR PRKOS_ATLAS)
    add_subdirectory(toolkit)
endif()
if(PRKOS_ATLAS)
    add_subdirectory(atlas)
endif()
if(PRKOS_BUILD_FOUNDRY)
    add_subdirectory(foundry)
endif()
if(PRKOS_BUILD_GAME OR PRKOS_BUILD_PUPPETWORKS)
    add_subdirectory(seedAndSprocket) # the play library; the game itself only with PRKOS_BUILD_GAME
endif()
if(PRKOS_BUILD_PUPPETWORKS)
    add_subdirectory(puppetworks)
endif()
if(PRKOS_BUILD_MICHELSON_MORLEY)
    add_subdirectory(michelsonMorley)
endif()
if(PRKOS_BUILD_NURSERY)
    add_subdirectory(nursery)
endif()
include(PrkosChecks)
