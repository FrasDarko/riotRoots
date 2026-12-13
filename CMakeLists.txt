# RIOT ROOTS workspace: Riot Engine, the Foundry level editor and the Riot Roots game.
#
#   riotEngine/   reusable engine (static libraries, one per layer)
#   foundry/      procedural level editor built on the engine
#   riotRoots/    the game, built on the engine and on levels authored in Foundry
#   assets/       all media: materials, levels, terrain studies, source art, history
#
# Quick start:   cmake --workflow --preset check      (configure + build + test, Release)
# See docs/DEVELOPMENT.md for the full workflow.
cmake_minimum_required(VERSION 3.25)
project(riotRoots VERSION 0.18.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(RIOT_WARNINGS_AS_ERRORS "Fail the build on any first-party compiler warning" OFF)
option(RIOT_BUILD_FOUNDRY "Build the Foundry level editor" ON)
option(RIOT_BUILD_GAME "Build the Riot Roots game" ON)
option(RIOT_BUILD_PROBES "Build interactive GPU measurement tools (Linux desktop only)" ON)
option(RIOT_ENABLE_LTO "Link-time optimization for shipping builds" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Every executable lands in one folder and finds its media in <that folder>/assets.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(RIOT_STAGED_ASSETS "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets")
set(RIOT_ASSETS_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/assets")

if(RIOT_ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT riot_ipo_supported OUTPUT riot_ipo_message)
    if(riot_ipo_supported)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    else()
        message(WARNING "Link-time optimization unavailable: ${riot_ipo_message}")
    endif()
endif()

include(CTest)

add_subdirectory(riotEngine)
include(RiotAssets)
if(RIOT_BUILD_FOUNDRY)
    add_subdirectory(foundry)
endif()
if(RIOT_BUILD_GAME)
    add_subdirectory(riotRoots)
endif()
include(RiotChecks)
