# Stage runtime media beside the executables.
#
# Source of truth is the repository's assets/ folder. The staged copy keeps the same relative
# paths, so code written against <executable folder>/assets works unchanged in a packaged build:
#
#     assets/shaders/*.spv          compiled from riotEngine/render/shaders (and foundry/shaders)
#     assets/materials/...          material catalog, maps and skins
#     assets/levels/examples/...    levels offered in Foundry's File > Examples menu
#     assets/terrain/...            terrain study inputs
#     assets/sprites/, licenses/    small fixed media
#
# assets/history, assets/source and assets/reference are development media and are never staged.
include_guard(GLOBAL)

riot_compile_shaders(riot_shaders "${RIOT_STAGED_ASSETS}/shaders")

# riot_stage_directory(<name> <relative folder>)
#   Mirror assets/<folder> into the staged tree whenever any file inside it changes.
function(riot_stage_directory name folder)
    file(GLOB_RECURSE inputs CONFIGURE_DEPENDS "${RIOT_ASSETS_SOURCE}/${folder}/*")
    set(stamp "${CMAKE_BINARY_DIR}/staging/${name}.stamp")
    add_custom_command(OUTPUT "${stamp}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${RIOT_ASSETS_SOURCE}/${folder}"
            "${RIOT_STAGED_ASSETS}/${folder}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/staging"
        COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}"
        DEPENDS ${inputs} VERBATIM)
    set(RIOT_STAGE_STAMPS ${RIOT_STAGE_STAMPS} "${stamp}" PARENT_SCOPE)
endfunction()

set(RIOT_STAGE_STAMPS)
riot_stage_directory(materials materials)
riot_stage_directory(examples levels/examples)
riot_stage_directory(terrain terrain)
riot_stage_directory(sprites sprites)
riot_stage_directory(licenses licenses)

# Three showcase levels live with their study collections and are offered under shorter names.
set(showcase_levels
    "levels/geology-mixed/05-quarry-crossing.json|quarry.json"
    "levels/geology-automatic/06-horizontal-landscape.json|geology.json"
    "levels/geology-strokes/06-landscape.json|geological-strokes.json")
foreach(entry IN LISTS showcase_levels)
    string(REPLACE "|" ";" fields "${entry}")
    list(GET fields 0 source)
    list(GET fields 1 name)
    set(output "${RIOT_STAGED_ASSETS}/levels/examples/${name}")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RIOT_ASSETS_SOURCE}/${source}" "${output}"
        DEPENDS "${RIOT_ASSETS_SOURCE}/${source}" VERBATIM)
    list(APPEND RIOT_STAGE_STAMPS "${output}")
endforeach()

add_custom_target(riot_assets ALL DEPENDS ${RIOT_STAGE_STAMPS})
add_dependencies(riot_assets riot_shaders)

if(RIOT_SDL3_RUNTIME_DLL)
    # Windows executables load SDL3.dll from their own folder.
    add_custom_command(TARGET riot_assets POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RIOT_SDL3_RUNTIME_DLL}"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/SDL3.dll" VERBATIM)
endif()
