# aether: particles, flipbooks, a moving medium and light carried through one gameplay plane.
#
# Headless like every layer above `render`: definitions, lifetimes, the CPU simulation, the CPU reference of
# the light transport and the plan of the GPU passes. The GLSL in shaders/ is compiled with the renderer's
# shaders (prkos_compile_shaders in render/); nothing here includes SDL.
prkos_engine_module(aether DETERMINISTIC DEPENDS prkos::math prkos::geometry prkos::backdrops
    PRIVATE_DEPENDS prkos::schrodinger nlohmann_json::nlohmann_json)
# The GLSL of the GPU passes; prkos_compile_shaders (render/) compiles it next to the renderer's own.
set(PRKOS_AETHER_SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders" CACHE INTERNAL "Aether GLSL sources")

# aether-validate <effect.json>...: the runtime's own validator for the files an author or a tool writes.
add_executable(aether-validate tools/validateEffect.cpp)
target_link_libraries(aether-validate PRIVATE prkos::aether)
prkos_warnings(aether-validate)
prkos_windows_runtime(aether-validate)

# aether-backdrop <backdrop.json> <out.ppm>: a backdrop as a picture, to work on it without the game.
add_executable(aether-backdrop tools/drawBackdrop.cpp)
target_link_libraries(aether-backdrop PRIVATE prkos::aether)
prkos_warnings(aether-backdrop)
prkos_windows_runtime(aether-backdrop)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

if(PRKOS_ATLAS)
    # The optional observer changes EffectSystem's layout, including for all its clients.
    target_compile_definitions(prkos_aether PUBLIC PRKOS_EFFECT_INSPECTION)
endif()
