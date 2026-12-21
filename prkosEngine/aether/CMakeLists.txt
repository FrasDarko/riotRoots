# aether: particles, flipbooks, a moving medium and light carried through one gameplay plane.
#
# Headless like every layer above `render`: definitions, lifetimes, the CPU simulation, the CPU reference of
# the light transport and the plan of the GPU passes. The GLSL in shaders/ is compiled by the build that
# registers this module (see README.md); nothing here includes SDL.
prkos_engine_module(aether DETERMINISTIC DEPENDS prkos::math prkos::geometry
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json)

# aether-validate <effect.json>...: the runtime's own validator for the files an author or a tool writes.
add_executable(aether-validate tools/validateEffect.cpp)
target_link_libraries(aether-validate PRIVATE prkos::aether)
prkos_warnings(aether-validate)
prkos_windows_runtime(aether-validate)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
