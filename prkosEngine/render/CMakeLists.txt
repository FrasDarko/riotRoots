# render: the SDL GPU renderer, the terrain tile layer, the model pass and Aether's passes (aetherGpu.hpp).
prkos_engine_module(render
    DEPENDS prkos::vegetation prkos::sokrat prkos::buildings prkos::terrainContact prkos::terrainPaint prkos::model prkos::aether
        SDL3::SDL3
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json Threads::Threads)

# prkos_compile_shaders(<target> <output directory>)
#
#   Create a build target that compiles the engine's GLSL into SPIR-V files in the given folder.
#   The renderer loads them from <asset root>/shaders at start-up, so pass <staged assets>/shaders.
#   Every source may include the shared lamp.glsl, shadow.glsl and surfaceLight.glsl (the light model of
#   models), latticeDepth.glsl and latticeMarch.glsl (what the shadow lattice holds and the rays through
#   it), capsules.glsl (the models' shadows),
#   rearWindows.glsl (light from behind through the windows)
#   daylight.glsl (where day comes) and terrainCut.glsl (the rock buildings set into the terrain take). The sun's shadows take a few small
#   passes: the depth of rock and buildings (rockDepth, buildingDepth), then fullscreen.vert with shadowMin,
#   shadowMarch and shadowSoften, lampMarch for the lamps, modelShadow (and lampModelShadow) laying the
#   models' shadows over theirs, and modelSamples finding theirs on the models. model.vert skins a model and
#   places it in the level's oblique view for model.frag. building.vert and building.frag draw the buildings
#   set into the terrain against the depth rockCut leaves of the rock, in the material of
#   buildingMaterial.glsl, and buildingSkin the relief of its skin into the texels building.frag looks it up
#   in (both with the noises of spaceNoise.glsl); fixture.glsl holds the metal and the glass of the lamps
#   cast into them; glass.frag blends their roof windows over them.
#   lampBody.vert and lampBody.frag draw the lights themselves, strip.glsl holds what makes a lamp a strip.
#   surfaceLine.vert and surfaceLine.frag draw lines on the buildings against the depths depthOnly.frag leaves.
#
#   Aether's passes (prkosEngine/aether/shaders, with shared GLSL includes) go to <output>/aether/
#   for the game and effect workbench (see prkosEngine/aether/README.md).
#
#   Example:
#       prkos_compile_shaders(game_shaders "${CMAKE_BINARY_DIR}/bin/assets/shaders")
#       add_dependencies(myGame game_shaders)
set(PRKOS_RENDER_SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders" CACHE INTERNAL "Engine GLSL sources")
function(prkos_compile_shaders target output_dir)
    set(source_dir "${PRKOS_RENDER_SHADER_DIR}")
    set(outputs)
    # output name | source file | extra preprocessor definition
    set(variants
        "terrain.vert|terrain.vert|"
        "terrain.frag|terrain.frag|"
        "fullscreen.vert|fullscreen.vert|"
        "underlay.frag|underlay.frag|"
        "rockDepth.frag|rockDepth.frag|"
        "rockCut.frag|rockDepth.frag|-DBUILDINGS=1"
        "building.vert|building.vert|"
        "building.frag|building.frag|"
        "glass.frag|glass.frag|"
        "buildingSkin.frag|buildingSkin.frag|"
        "buildingSkinNone.frag|buildingSkin.frag|-DNONE=1"
        "buildingDepth.frag|buildingDepth.frag|"
        "shadowMin.frag|shadowMin.frag|"
        "shadowMarch.frag|shadowMarch.frag|"
        "shadowSoften.frag|shadowSoften.frag|"
        "lampMarch.frag|lampMarch.frag|"
        "lampBody.vert|lampBody.vert|"
        "surfaceLine.vert|surfaceLine.vert|"
        "surfaceLine.frag|surfaceLine.frag|"
        "depthOnly.frag|depthOnly.frag|"
        "lampBody.frag|lampBody.frag|"
        "plant.vert|plant.vert|"
        "plant.frag|plant.frag|"
        "grass.vert|grass.vert|"
        "grass.frag|grass.frag|"
        "field.vert|field.vert|"
        "fieldSection.vert|field.vert|-DSECTION=1"
        "fieldFlower.vert|field.vert|-DFLOWER=1"
        "field.frag|field.frag|"
        "model.vert|model.vert|"
        "model.frag|model.frag|"
        "modelOpaque.frag|model.frag|-DOPAQUE_SURFACE=1"
        "modelShadow.frag|modelShadow.frag|"
        "lampModelShadow.frag|modelShadow.frag|-DLAMPS=1"
        "modelSamples.frag|modelSamples.frag|")
    foreach(variant IN LISTS variants)
        string(REPLACE "|" ";" fields "${variant}")
        list(GET fields 0 name)
        list(GET fields 1 source)
        list(GET fields 2 define)
        add_custom_command(OUTPUT "${output_dir}/${name}.spv"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_dir}"
            COMMAND "${GLSLANG_VALIDATOR}" --quiet -V ${define} "${source_dir}/${source}"
                -o "${output_dir}/${name}.spv"
            DEPENDS "${source_dir}/${source}" "${source_dir}/lamp.glsl" "${source_dir}/shadow.glsl"
                "${source_dir}/surfaceLight.glsl" "${source_dir}/latticeMarch.glsl"
                "${source_dir}/latticeDepth.glsl"
                "${source_dir}/capsules.glsl" "${source_dir}/strip.glsl" "${source_dir}/terrainCut.glsl"
                "${source_dir}/buildingMaterial.glsl" "${source_dir}/spaceNoise.glsl"
                "${source_dir}/rearWindows.glsl" "${source_dir}/daylight.glsl"
                "${source_dir}/fixture.glsl" VERBATIM)
        list(APPEND outputs "${output_dir}/${name}.spv")
    endforeach()
    if(PRKOS_AETHER_SHADER_DIR)
        file(GLOB aether_sources CONFIGURE_DEPENDS "${PRKOS_AETHER_SHADER_DIR}/*.vert"
            "${PRKOS_AETHER_SHADER_DIR}/*.frag" "${PRKOS_AETHER_SHADER_DIR}/*.comp")
        foreach(source IN LISTS aether_sources)
            get_filename_component(name "${source}" NAME)
            add_custom_command(OUTPUT "${output_dir}/aether/${name}.spv"
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_dir}/aether"
                COMMAND "${GLSLANG_VALIDATOR}" --quiet -V "${source}" -o "${output_dir}/aether/${name}.spv"
                DEPENDS "${source}" "${PRKOS_AETHER_SHADER_DIR}/aetherRandom.glsl"
                    "${PRKOS_AETHER_SHADER_DIR}/rhrc.glsl" "${PRKOS_AETHER_SHADER_DIR}/boundary.glsl" VERBATIM)
            list(APPEND outputs "${output_dir}/aether/${name}.spv")
        endforeach()
        foreach(name IN ITEMS sprite composite)
            set(overlay "${output_dir}/aether/${name}Overlay.frag.spv")
            add_custom_command(OUTPUT "${overlay}"
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_dir}/aether"
                COMMAND "${GLSLANG_VALIDATOR}" --quiet -V -DOVERLAY=1
                    "${PRKOS_AETHER_SHADER_DIR}/${name}.frag" -o "${overlay}"
                DEPENDS "${PRKOS_AETHER_SHADER_DIR}/${name}.frag" "${PRKOS_AETHER_SHADER_DIR}/boundary.glsl" VERBATIM)
            list(APPEND outputs "${overlay}")
        endforeach()
    endif()
    add_custom_target(${target} ALL DEPENDS ${outputs})
endfunction()
