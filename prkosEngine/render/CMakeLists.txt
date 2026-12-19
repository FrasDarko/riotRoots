# render: CPU paint-mesh preparation, the SDL GPU renderer, the terrain tile layer and the model pass.
prkos_engine_module(render
    DEPENDS prkos::architecture prkos::buildings prkos::terrainContact prkos::terrainPaint prkos::model SDL3::SDL3
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json Threads::Threads)

# prkos_compile_shaders(<target> <output directory>)
#
#   Create a build target that compiles the engine's GLSL into SPIR-V files in the given folder.
#   The renderer loads them from <asset root>/shaders at start-up, so pass <staged assets>/shaders.
#   One fragment source is compiled twice: plain castings and rooms (transmission and skins). Every
#   source may include the shared lamp.glsl, shadow.glsl and surfaceLight.glsl (the light model of rooms,
#   castings and models), latticeMarch.glsl (the rays through the shadow lattice), capsules.glsl (the
#   models' shadows) and terrainCut.glsl (the rock buildings set into the terrain take). The sun's shadows
#   take a few small passes: the depth of rock, rooms and buildings (rockDepth, castingDepth,
#   buildingDepth; castingCut takes the rock out of rooms dug into it), then fullscreen.vert with
#   shadowMin, shadowMarch and shadowSoften, lampMarch for the lamps, modelShadow (and
#   lampModelShadow) laying the models' shadows over theirs, and modelSamples finding theirs on the
#   models. model.vert skins a model and places it in the level's oblique view for model.frag.
#   building.vert and building.frag draw the buildings set into the terrain against the depth rockCut
#   leaves of the rock, in the material of buildingMaterial.glsl, and buildingSkin the relief of its skin
#   into the texels building.frag looks it up in (both with the noises of spaceNoise.glsl).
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
        "casting.vert|casting.vert|"
        "casting.frag|casting.frag|"
        "parity.frag|parity.frag|"
        "room.frag|casting.frag|-DROOM_MATERIAL=1"
        "terrain.vert|terrain.vert|"
        "terrain.frag|terrain.frag|"
        "fullscreen.vert|fullscreen.vert|"
        "rockDepth.frag|rockDepth.frag|"
        "rockCut.frag|rockDepth.frag|-DBUILDINGS=1"
        "building.vert|building.vert|"
        "building.frag|building.frag|"
        "buildingSkin.frag|buildingSkin.frag|"
        "buildingSkinNone.frag|buildingSkin.frag|-DNONE=1"
        "castingDepth.frag|castingDepth.frag|"
        "castingCut.frag|castingDepth.frag|-DCUT=1"
        "buildingDepth.frag|castingDepth.frag|-DBUILDINGS=1"
        "shadowMin.frag|shadowMin.frag|"
        "shadowMarch.frag|shadowMarch.frag|"
        "shadowSoften.frag|shadowSoften.frag|"
        "lampMarch.frag|lampMarch.frag|"
        "model.vert|model.vert|"
        "model.frag|model.frag|"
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
                "${source_dir}/capsules.glsl" "${source_dir}/terrainCut.glsl"
                "${source_dir}/buildingMaterial.glsl" "${source_dir}/spaceNoise.glsl" VERBATIM)
        list(APPEND outputs "${output_dir}/${name}.spv")
    endforeach()
    add_custom_target(${target} ALL DEPENDS ${outputs})
endfunction()
