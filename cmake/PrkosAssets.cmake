# Stage runtime media beside the executables.
#
# Source of truth is the repository's assets/ folder. The staged copy keeps the same relative
# paths, so code written against <executable folder>/assets works unchanged in a packaged build:
#
#     assets/shaders/*.spv          compiled from prkosEngine/render/shaders
#     assets/materials/...          the rock's tiles and the buildings' ceramic
#     assets/levels/examples/...    levels offered in Foundry's File > Examples menu
#     assets/lighting/*.json        how the insides of buildings are lit
#     assets/characters/, items/, seeds/   the skins of characters and what they hold, the seed kinds
#     assets/rhizome/               behaviours of a growing tip and experiments with it (ATLAS)
#     assets/movement/              the default movement (a link to the repository's folder)
#     assets/backdrops/             the sky and the layers behind a level (a link as well)
#     assets/director/              the numbers of the camera of play (a link too)
#     assets/licenses/              licences of what is shipped
#
# assets/history and assets/reference are development media and are never staged.
include_guard(GLOBAL)

prkos_compile_shaders(prkos_shaders "${PRKOS_STAGED_ASSETS}/shaders")

# prkos_stage_directory(<name> <relative folder>)
#   Mirror assets/<folder> into the staged tree whenever any file inside it changes.
function(prkos_stage_directory name folder)
    file(GLOB_RECURSE inputs CONFIGURE_DEPENDS "${PRKOS_ASSETS_SOURCE}/${folder}/*")
    set(stamp "${CMAKE_BINARY_DIR}/staging/${name}.stamp")
    add_custom_command(OUTPUT "${stamp}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PRKOS_ASSETS_SOURCE}/${folder}"
            "${PRKOS_STAGED_ASSETS}/${folder}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/staging"
        COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}"
        DEPENDS ${inputs} VERBATIM)
    set(PRKOS_STAGE_STAMPS ${PRKOS_STAGE_STAMPS} "${stamp}" PARENT_SCOPE)
endfunction()

set(PRKOS_STAGE_STAMPS)
prkos_stage_directory(vegetation vegetation)
add_custom_target(prkos_vegetation_assets DEPENDS ${PRKOS_STAGE_STAMPS})
set(PRKOS_STAGE_STAMPS)
prkos_stage_directory(effects effects)
add_custom_target(prkos_effect_assets DEPENDS ${PRKOS_STAGE_STAMPS})
set(PRKOS_STAGE_STAMPS)
prkos_stage_directory(materials materials)
prkos_stage_directory(examples levels/examples)
prkos_stage_directory(demos levels/demos)
prkos_stage_directory(licenses licenses)
prkos_stage_directory(lighting lighting)
prkos_stage_directory(characters characters) # the batters' and Crawlers' skins (the game, Puppetworks)
prkos_stage_directory(items items)
prkos_stage_directory(seeds seeds)
prkos_stage_directory(rhizome rhizome)

# The default movement is written too: Puppetworks exports it (seedAndSprocket/play/defaultMovement.hpp), and
# backdrops and the camera's numbers are edited while the game runs. Here the staged folders are links to the
# repository's, so that an export outlives the build folder, every build plays by it and it can be committed. A
# Windows build is a package for another computer and gets copies.
foreach(folder IN ITEMS movement backdrops director)
    if(WIN32)
        prkos_stage_directory(${folder} ${folder})
    else()
        set(stamp "${CMAKE_BINARY_DIR}/staging/${folder}.stamp")
        add_custom_command(OUTPUT "${stamp}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${PRKOS_STAGED_ASSETS}" "${CMAKE_BINARY_DIR}/staging"
            COMMAND "${CMAKE_COMMAND}" -E create_symlink "${PRKOS_ASSETS_SOURCE}/${folder}"
                "${PRKOS_STAGED_ASSETS}/${folder}"
            COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}" VERBATIM)
        list(APPEND PRKOS_STAGE_STAMPS "${stamp}")
    endif()
endforeach()

add_custom_target(prkos_assets ALL DEPENDS ${PRKOS_STAGE_STAMPS})
add_dependencies(prkos_assets prkos_shaders prkos_vegetation_assets prkos_effect_assets)

if(PRKOS_SDL3_RUNTIME_DLL)
    # Windows executables load SDL3.dll from their own folder.
    add_custom_command(TARGET prkos_assets POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PRKOS_SDL3_RUNTIME_DLL}"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/SDL3.dll" VERBATIM)
endif()
