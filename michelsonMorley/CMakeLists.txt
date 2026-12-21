# MichelsonMorley: the desktop workbench of Aether effects (authoring, preview scenes, lighting, cost).
#
#   app/      process entry point, options, the window, its workspaces and the frame loop
#   studio/   head-less, unit-tested, no SDL or ImGui: documents, history, saving, reloading, the catalog,
#             preview scenes, obstacles and their masks, the clock, the preview run on Aether, profiles,
#             comparisons, measurements, recovery and the session
#   view/     the SDL side: pictures decoded for Aether, preview images on the window's compositor
#   panels/   one file per panel or bar of the window, drawn with Dear ImGui
#   tests/    the studio's unit tests and the window's smoke test
#
# Sources include each other relative to this folder, e.g. #include "studio/effectDocument.hpp".
# Added by the workspace's CMakeLists.txt when PRKOS_BUILD_MICHELSON_MORLEY is on: see README.md.
set(MICHELSON_MORLEY_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

find_package(Threads REQUIRED)
file(GLOB michelson_morley_studio_sources CONFIGURE_DEPENDS studio/*.cpp)
# Aether's JSON Schema of effects, compiled in: the Advanced inspector reads types, ranges and enums from the
# runtime's own contract instead of a second table (studio/effectSchema.hpp).
get_target_property(michelson_morley_aether_dir prkos_aether SOURCE_DIR)
set(michelson_morley_schema "${michelson_morley_aether_dir}/schema/effect.schema.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${michelson_morley_schema}")
file(READ "${michelson_morley_schema}" MICHELSON_MORLEY_SCHEMA_TEXT)
configure_file(studio/effectSchemaText.cpp.in "${CMAKE_CURRENT_BINARY_DIR}/effectSchemaText.cpp" @ONLY)
add_library(michelson_morley_studio STATIC ${michelson_morley_studio_sources}
    "${CMAKE_CURRENT_BINARY_DIR}/effectSchemaText.cpp")
target_include_directories(michelson_morley_studio PUBLIC "${MICHELSON_MORLEY_SOURCE_DIR}")
target_link_libraries(michelson_morley_studio PUBLIC prkos::aether prkos::geometry prkos_toolkit_core
    nlohmann_json::nlohmann_json Threads::Threads)
prkos_warnings(michelson_morley_studio)

# The small player, the workbench and the compositor test use the same presentation code.
set(playback_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/app/gpuPreview.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/view/pictures.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/view/screenTexture.cpp")
add_library(michelson_morley_playback STATIC ${playback_sources})
target_link_libraries(michelson_morley_playback PUBLIC michelson_morley_studio prkos::toolkit
    prkos::platform prkos::render)
prkos_warnings(michelson_morley_playback)

file(GLOB michelson_morley_sources CONFIGURE_DEPENDS app/*.cpp view/*.cpp panels/*.cpp)
list(REMOVE_ITEM michelson_morley_sources ${playback_sources})
list(REMOVE_ITEM michelson_morley_sources "${CMAKE_CURRENT_SOURCE_DIR}/app/main.cpp")
add_library(michelson_morley_editor STATIC ${michelson_morley_sources})
target_link_libraries(michelson_morley_editor PUBLIC michelson_morley_playback)
prkos_warnings(michelson_morley_editor)
add_executable(michelson-morley app/main.cpp)
target_link_libraries(michelson-morley PRIVATE michelson_morley_editor)
# The content the tool edits by default: this checkout's assets/ (a development tool works on the sources,
# never on the staged copy beside the executable). `--content <folder>` and the session override it.
target_compile_definitions(michelson_morley_editor PRIVATE
    MICHELSON_MORLEY_CONTENT_ROOT="${PRKOS_ASSETS_SOURCE}")
prkos_warnings(michelson-morley)
prkos_windows_runtime(michelson-morley)
# The interface font and Dear ImGui's licence come with prkos_toolkit_assets; Aether's compiled shaders
# (assets/shaders/aether beside the executable, for the GPU path) with prkos_shaders.
add_dependencies(michelson-morley prkos_toolkit_assets prkos_shaders)

# A read-only player loads its scenes and effects relative to the executable.
set(PRKOS_STAGE_STAMPS)
prkos_stage_directory(aether_player_effects effects)
prkos_stage_directory(aether_player_scenes michelsonMorley/scenes)
add_custom_target(aether_player_assets DEPENDS ${PRKOS_STAGE_STAMPS})
add_executable(aether-player WIN32 app/player/main.cpp)
target_link_libraries(aether-player PRIVATE michelson_morley_playback)
prkos_warnings(aether-player)
prkos_windows_runtime(aether-player)
add_dependencies(aether-player aether_player_assets prkos_shaders)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
