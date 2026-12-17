# render: CPU paint-mesh preparation, the SDL GPU renderer and the terrain tile layer.
prkos_engine_module(render
    DEPENDS prkos::architecture prkos::terrainPaint SDL3::SDL3
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json Threads::Threads)

# prkos_compile_shaders(<target> <output directory>)
#
#   Create a build target that compiles the engine's GLSL into SPIR-V files in the given folder.
#   The renderer loads them from <asset root>/shaders at start-up, so pass <staged assets>/shaders.
#   One fragment source is compiled twice: plain castings and rooms (transmission and skins). Every
#   source may include the shared lamp.glsl and shadow.glsl. The sun's shadows take a few small passes:
#   the depth of rock and rooms (rockDepth, castingDepth; castingCut takes the rock out of rooms dug
#   into it), then fullscreen.vert with shadowMin, shadowMarch and shadowSoften.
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
        "castingDepth.frag|castingDepth.frag|"
        "castingCut.frag|castingDepth.frag|-DCUT=1"
        "shadowMin.frag|shadowMin.frag|"
        "shadowMarch.frag|shadowMarch.frag|"
        "shadowSoften.frag|shadowSoften.frag|"
        "lampMarch.frag|lampMarch.frag|")
    foreach(variant IN LISTS variants)
        string(REPLACE "|" ";" fields "${variant}")
        list(GET fields 0 name)
        list(GET fields 1 source)
        list(GET fields 2 define)
        add_custom_command(OUTPUT "${output_dir}/${name}.spv"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_dir}"
            COMMAND "${GLSLANG_VALIDATOR}" --quiet -V ${define} "${source_dir}/${source}"
                -o "${output_dir}/${name}.spv"
            DEPENDS "${source_dir}/${source}" "${source_dir}/lamp.glsl" "${source_dir}/shadow.glsl" VERBATIM)
        list(APPEND outputs "${output_dir}/${name}.spv")
    endforeach()
    add_custom_target(${target} ALL DEPENDS ${outputs})
endfunction()
