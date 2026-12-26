# Puppetworks: the character and movement workbench.
#
#   app/        process entry point, options, the window's loop and its pages' tabs
#   workbench/  what the pages edit and run, head-less (no SDL, no ImGui): the rig bench, the movement's
#               numbers and charts, the playground, the view's geometry. Tests link this library.
#   view/       the character view: the batter's skins on the GPU, the view's picture and its overlay
#   pages/      one file per tab: Course, Rig, Curves (and the movement cards the last two share)
#   tests/      the workbench's unit tests and the window's smoke tests
#
# Sources include each other relative to this folder, e.g. #include "workbench/rigBench.hpp".
set(PUPPETWORKS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

find_package(Threads REQUIRED)
file(GLOB puppetworks_workbench_sources CONFIGURE_DEPENDS workbench/*.cpp)
add_library(puppetworks_workbench STATIC ${puppetworks_workbench_sources})
target_include_directories(puppetworks_workbench PUBLIC "${PUPPETWORKS_SOURCE_DIR}")
target_link_libraries(puppetworks_workbench PUBLIC prkos::animator prkos::biped prkos::platformer prkos::input
    prkos::model prkos_toolkit_core seedAndSprocket::play seedAndSprocket::puppetMaster Threads::Threads)
prkos_warnings(puppetworks_workbench)

file(GLOB puppetworks_sources CONFIGURE_DEPENDS app/*.cpp pages/*.cpp view/*.cpp)
add_executable(puppetworks ${puppetworks_sources})
target_link_libraries(puppetworks PRIVATE prkos::buildInfo puppetworks_workbench prkos::toolkit seedAndSprocket::stage prkos::character prkos::render
    prkos::platform)
prkos_warnings(puppetworks)
prkos_windows_runtime(puppetworks)

# ---- Staged media: the courses (the skins and the seed kinds are staged for everyone, prkos_assets)
# (The interface font and Dear ImGui's licence come with prkos_toolkit_assets.)
set(PRKOS_STAGE_STAMPS)
prkos_stage_directory(puppetworks-courses courses)
add_custom_target(puppetworks_assets ALL DEPENDS ${PRKOS_STAGE_STAMPS})
add_dependencies(puppetworks_assets prkos_assets prkos_toolkit_assets)
add_dependencies(puppetworks puppetworks_assets)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
