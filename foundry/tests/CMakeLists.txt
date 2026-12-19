# Foundry tests.
#
# Headless (run by ctest): editing sessions, undo history, room placement, building rooms, windows, tunnels
# and platforms, terrain editing, the look of the rock, save and reload. Interface (run by ctest, skipped
# without a desktop): the Terrain tool, the Rock look section and the camera, the Building tool and its
# Tunnel and Platform modes, and an earlier room's shape and tunnel.
# Probes (built, run by hand): open a real window and measure or capture the GPU renderer.
set(assets "${PRKOS_ASSETS_SOURCE}")
set(level_fixtures "${PRKOS_ENGINE_SOURCE_DIR}/tests/fixtures/levels")

add_test(NAME foundry.version COMMAND foundry --version)
set_tests_properties(foundry.version PROPERTIES PASS_REGULAR_EXPRESSION "^foundry ${PRKOS_ENGINE_VERSION}")

add_executable(level_tests levelEditorTests.cpp)
target_link_libraries(level_tests PRIVATE foundry_editing nlohmann_json::nlohmann_json)
prkos_warnings(level_tests)
prkos_windows_runtime(level_tests)
add_test(NAME foundry.editing.level-and-local-edits COMMAND level_tests
    "${level_fixtures}" "${CMAKE_CURRENT_BINARY_DIR}/roundtrip.foundry.json")

add_executable(room_tests roomTests.cpp)
target_link_libraries(room_tests PRIVATE foundry_editing)
prkos_warnings(room_tests)
prkos_windows_runtime(room_tests)
add_test(NAME foundry.editing.exterior-passages COMMAND room_tests
    "${assets}/levels/examples" --exterior-passages)
add_test(NAME foundry.editing.room-envelopes COMMAND room_tests "${assets}/levels/examples")

add_executable(terrain_editing_tests terrainEditingTests.cpp)
target_link_libraries(terrain_editing_tests PRIVATE foundry_editing)
prkos_warnings(terrain_editing_tests)
prkos_windows_runtime(terrain_editing_tests)
add_test(NAME foundry.editing.terrain COMMAND terrain_editing_tests "${assets}/levels/examples")

add_executable(terrain_look_tests terrainLookTests.cpp)
target_link_libraries(terrain_look_tests PRIVATE foundry_editing)
prkos_warnings(terrain_look_tests)
prkos_windows_runtime(terrain_look_tests)
add_test(NAME foundry.editing.terrain-look COMMAND terrain_look_tests)

add_executable(building_editing_tests buildingEditingTests.cpp)
target_link_libraries(building_editing_tests PRIVATE foundry_editing)
prkos_warnings(building_editing_tests)
prkos_windows_runtime(building_editing_tests)
add_test(NAME foundry.editing.buildings COMMAND building_editing_tests)

# The Terrain tool and the camera, driven through a hidden window with synthetic input. Skipped
# (exit code 77) where there is no desktop session or GPU.
add_executable(terrain_tool_tests terrainToolTests.cpp)
target_link_libraries(terrain_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(terrain_tool_tests foundry_assets)
prkos_warnings(terrain_tool_tests)
prkos_windows_runtime(terrain_tool_tests)
add_test(NAME foundry.editor.terrain-tool COMMAND terrain_tool_tests
    "${assets}/levels/examples/rock-gallery.json" "${CMAKE_CURRENT_BINARY_DIR}/terrain-tool")
# The desktop stack under SDL (D-Bus, GTK window decorations, fontconfig, the GPU driver) keeps
# allocations until exit, so the sanitizer preset checks this test for memory errors but not for
# leaks. The head-less tests above still check Foundry's own code for leaks.
set_tests_properties(foundry.editor.terrain-tool PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The Rock look section of the Terrain tab and its mask views, the same way.
add_executable(rock_look_tool_tests rockLookToolTests.cpp)
target_link_libraries(rock_look_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(rock_look_tool_tests foundry_assets)
prkos_warnings(rock_look_tool_tests)
prkos_windows_runtime(rock_look_tool_tests)
add_test(NAME foundry.editor.rock-look COMMAND rock_look_tool_tests
    "${assets}/levels/examples/rock-gallery.json" "${CMAKE_CURRENT_BINARY_DIR}/rock-look-tool")
set_tests_properties(foundry.editor.rock-look PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# A room's shape: the ROOM GEOMETRY sliders and the control points on the canvas, the same way.
add_executable(room_shape_tool_tests roomShapeToolTests.cpp)
target_link_libraries(room_shape_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(room_shape_tool_tests foundry_assets)
prkos_warnings(room_shape_tool_tests)
prkos_windows_runtime(room_shape_tool_tests)
add_test(NAME foundry.editor.room-shape COMMAND room_shape_tool_tests
    "${assets}/levels/examples/n622-asymmetric.json" "${CMAKE_CURRENT_BINARY_DIR}/room-shape-tool")
set_tests_properties(foundry.editor.room-shape PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The Building tool and the Buildings tab: rooms drawn, moved, resized and deleted, and the casting style.
add_executable(building_tool_tests buildingToolTests.cpp)
target_link_libraries(building_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(building_tool_tests foundry_assets)
prkos_warnings(building_tool_tests)
prkos_windows_runtime(building_tool_tests)
add_test(NAME foundry.editor.building COMMAND building_tool_tests
    "${assets}/levels/examples/yard.json" "${CMAKE_CURRENT_BINARY_DIR}/building-tool")
set_tests_properties(foundry.editor.building PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The traces where buildings meet the rock: shown, hidden, following a moved building, idle otherwise.
add_executable(building_contact_tests buildingContactTests.cpp)
target_link_libraries(building_contact_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(building_contact_tests foundry_assets)
prkos_warnings(building_contact_tests)
prkos_windows_runtime(building_contact_tests)
add_test(NAME foundry.editor.building-contacts COMMAND building_contact_tests
    "${assets}/levels/examples/set-in-rock.json" "${CMAKE_CURRENT_BINARY_DIR}/building-contacts")
set_tests_properties(foundry.editor.building-contacts PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The Building tool's Tunnel mode: tunnels drawn, branched, edited, deleted and their settings changed.
add_executable(building_tunnel_tool_tests buildingTunnelToolTests.cpp)
target_link_libraries(building_tunnel_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(building_tunnel_tool_tests foundry_assets)
prkos_warnings(building_tunnel_tool_tests)
prkos_windows_runtime(building_tunnel_tool_tests)
add_test(NAME foundry.editor.building-tunnel COMMAND building_tunnel_tool_tests
    "${assets}/levels/examples/yard.json" "${CMAKE_CURRENT_BINARY_DIR}/building-tunnel-tool")
set_tests_properties(foundry.editor.building-tunnel PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The Building tool's Platform mode: platforms drawn, snapped, edited, deleted and their supports switched.
add_executable(building_platform_tool_tests buildingPlatformToolTests.cpp)
target_link_libraries(building_platform_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(building_platform_tool_tests foundry_assets)
prkos_warnings(building_platform_tool_tests)
prkos_windows_runtime(building_platform_tool_tests)
add_test(NAME foundry.editor.building-platform COMMAND building_platform_tool_tests
    "${assets}/levels/examples/yard.json" "${CMAKE_CURRENT_BINARY_DIR}/building-platform-tool")
set_tests_properties(foundry.editor.building-platform PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

add_executable(tunnel_tool_tests tunnelToolTests.cpp)
target_link_libraries(tunnel_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(tunnel_tool_tests foundry_assets)
prkos_warnings(tunnel_tool_tests)
prkos_windows_runtime(tunnel_tool_tests)
add_test(NAME foundry.editor.tunnel COMMAND tunnel_tool_tests
    "${assets}/levels/examples/tunnels.json" "${CMAKE_CURRENT_BINARY_DIR}/tunnel-tool")
set_tests_properties(foundry.editor.tunnel PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

add_executable(history_probe EXCLUDE_FROM_ALL historyProbe.cpp)
target_link_libraries(history_probe PRIVATE foundry_editing)
prkos_warnings(history_probe)

# ---- interactive GPU probes -------------------------------------------------------------------
# They use POSIX timing and an X11/Wayland desktop, so they are Linux development tools only.
if(PRKOS_BUILD_PROBES AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    function(foundry_probe name)
        add_executable(${name} ${ARGN})
        target_include_directories(${name} PRIVATE "${PRKOS_ENGINE_SOURCE_DIR}")
        target_link_libraries(${name} PRIVATE foundry_graphics foundry_editing nlohmann_json::nlohmann_json)
        add_dependencies(${name} foundry_assets)
        prkos_warnings(${name})
    endfunction()
    foundry_probe(painter_probe probes/painterProbe.cpp "${FOUNDRY_SOURCE_DIR}/labs/labCases.cpp")
    foundry_probe(architecture_probe probes/architectureProbe.cpp)
    foundry_probe(window_pacing probes/windowPacing.cpp "${FOUNDRY_SOURCE_DIR}/labs/labCases.cpp")

    # The OpenGL comparison renderer consumes the same GLSL, mechanically rewritten to core 3.3.
    set(gl_shaders)
    foreach(shader casting.vert casting.frag parity.frag)
        set(output "${PRKOS_STAGED_ASSETS}/shaders/${shader}.330")
        add_custom_command(OUTPUT "${output}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${PRKOS_STAGED_ASSETS}/shaders"
            COMMAND "${CMAKE_COMMAND}" "-Dinput=${PRKOS_RENDER_SHADER_DIR}/${shader}" "-Doutput=${output}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/probes/backend/probeShader.cmake"
            DEPENDS "${PRKOS_RENDER_SHADER_DIR}/${shader}" "${PRKOS_RENDER_SHADER_DIR}/lamp.glsl"
                "${PRKOS_RENDER_SHADER_DIR}/shadow.glsl" probes/backend/probeShader.cmake VERBATIM)
        list(APPEND gl_shaders "${output}")
    endforeach()
    foundry_probe(backend_probe probes/backend/compare.cpp probes/backend/glPainter.cpp
        "${FOUNDRY_SOURCE_DIR}/labs/labCases.cpp" ${gl_shaders})
endif()
