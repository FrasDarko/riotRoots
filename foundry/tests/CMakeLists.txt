# Foundry tests.
#
# Headless (run by ctest): editing sessions, undo history, building rooms, windows, tunnels, platforms and lamps,
# terrain editing, the look of the rock, the grid, a playground, save and reload. Interface (run by ctest, skipped without a
# desktop): the Terrain tool, the Rock look section and the camera, the Building tool and its Tunnel, Platform
# and Lamp modes, the rulers and the grid, the Generate Playground dialog.
link_libraries(prkos::testing) # require(): prkosEngine/tests/support
set(assets "${PRKOS_ASSETS_SOURCE}")
set(level_fixtures "${PRKOS_ENGINE_SOURCE_DIR}/tests/fixtures/levels")

add_test(NAME foundry.version COMMAND foundry --version)
set_tests_properties(foundry.version PROPERTIES PASS_REGULAR_EXPRESSION "^foundry .*Prkos Engine ${PRKOS_ENGINE_VERSION}")

add_executable(level_tests levelEditorTests.cpp)
target_link_libraries(level_tests PRIVATE foundry_editing nlohmann_json::nlohmann_json)
prkos_warnings(level_tests)
prkos_windows_runtime(level_tests)
add_test(NAME foundry.editing.level-and-local-edits COMMAND level_tests
    "${CMAKE_CURRENT_BINARY_DIR}/roundtrip.foundry.json")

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

add_executable(lamp_editing_tests lampEditingTests.cpp)
target_link_libraries(lamp_editing_tests PRIVATE foundry_editing)
prkos_warnings(lamp_editing_tests)
prkos_windows_runtime(lamp_editing_tests)
add_test(NAME foundry.editing.lamps COMMAND lamp_editing_tests)

# The rulers and the grid, in metres and in what a movement profile measured.
set(sample_profile "${PRKOS_ENGINE_SOURCE_DIR}/tests/fixtures/profile/sample.json")
add_executable(grid_tests gridTests.cpp)
target_link_libraries(grid_tests PRIVATE foundry_editing)
prkos_warnings(grid_tests)
prkos_windows_runtime(grid_tests)
add_test(NAME foundry.editing.grid COMMAND grid_tests "${sample_profile}" "${CMAKE_CURRENT_BINARY_DIR}/grid.json")

# A playground made to the profile Puppetworks exports of the real batter (puppetworks/tests).
if(PRKOS_BUILD_PUPPETWORKS)
    add_executable(playground_draft_tests playgroundTests.cpp)
    target_link_libraries(playground_draft_tests PRIVATE foundry_editing)
    prkos_warnings(playground_draft_tests)
    prkos_windows_runtime(playground_draft_tests)
    add_test(NAME foundry.editing.playground COMMAND playground_draft_tests
        "${CMAKE_BINARY_DIR}/movement-profile.json" "${CMAKE_CURRENT_BINARY_DIR}/playground")
    set_tests_properties(foundry.editing.playground PROPERTIES FIXTURES_REQUIRED movement-profile)
endif()

# The Terrain tool and the camera, driven through a hidden window with synthetic input. Skipped
# (exit code 77) where there is no desktop session or GPU.
add_executable(terrain_tool_tests terrainToolTests.cpp)
target_link_libraries(terrain_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(terrain_tool_tests prkos_assets prkos_toolkit_assets)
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
add_dependencies(rock_look_tool_tests prkos_assets prkos_toolkit_assets)
prkos_warnings(rock_look_tool_tests)
prkos_windows_runtime(rock_look_tool_tests)
add_test(NAME foundry.editor.rock-look COMMAND rock_look_tool_tests
    "${assets}/levels/examples/rock-gallery.json" "${CMAKE_CURRENT_BINARY_DIR}/rock-look-tool")
set_tests_properties(foundry.editor.rock-look PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The Building tool and the Buildings tab: rooms drawn, moved, resized and deleted, and the casting style.
add_executable(building_tool_tests buildingToolTests.cpp)
target_link_libraries(building_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(building_tool_tests prkos_assets prkos_toolkit_assets)
prkos_warnings(building_tool_tests)
prkos_windows_runtime(building_tool_tests)
add_test(NAME foundry.editor.building COMMAND building_tool_tests
    "${level_fixtures}/empty.json" "${CMAKE_CURRENT_BINARY_DIR}/building-tool")
set_tests_properties(foundry.editor.building PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The traces where buildings meet the rock: shown, hidden, following a moved building, idle otherwise.
add_executable(building_contact_tests buildingContactTests.cpp)
target_link_libraries(building_contact_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(building_contact_tests prkos_assets prkos_toolkit_assets)
prkos_warnings(building_contact_tests)
prkos_windows_runtime(building_contact_tests)
add_test(NAME foundry.editor.building-contacts COMMAND building_contact_tests
    "${assets}/levels/examples/set-in-rock.json" "${CMAKE_CURRENT_BINARY_DIR}/building-contacts")
set_tests_properties(foundry.editor.building-contacts PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The Building tool's Tunnel mode: tunnels drawn, branched, edited, deleted and their settings changed.
add_executable(building_tunnel_tool_tests buildingTunnelToolTests.cpp)
target_link_libraries(building_tunnel_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(building_tunnel_tool_tests prkos_assets prkos_toolkit_assets)
prkos_warnings(building_tunnel_tool_tests)
prkos_windows_runtime(building_tunnel_tool_tests)
add_test(NAME foundry.editor.building-tunnel COMMAND building_tunnel_tool_tests
    "${level_fixtures}/empty.json" "${CMAKE_CURRENT_BINARY_DIR}/building-tunnel-tool")
set_tests_properties(foundry.editor.building-tunnel PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The Building tool's Platform mode: platforms drawn, snapped, edited, deleted and their supports switched.
add_executable(building_platform_tool_tests buildingPlatformToolTests.cpp)
target_link_libraries(building_platform_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(building_platform_tool_tests prkos_assets prkos_toolkit_assets)
prkos_warnings(building_platform_tool_tests)
prkos_windows_runtime(building_platform_tool_tests)
add_test(NAME foundry.editor.building-platform COMMAND building_platform_tool_tests
    "${level_fixtures}/empty.json" "${CMAKE_CURRENT_BINARY_DIR}/building-platform-tool")
set_tests_properties(foundry.editor.building-platform PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The Building tool's Lamp mode: lamps hung, their mounts and contacts dragged, refused, asked about, copied.
add_executable(building_lamp_tool_tests buildingLampToolTests.cpp)
target_link_libraries(building_lamp_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(building_lamp_tool_tests prkos_assets prkos_toolkit_assets)
prkos_warnings(building_lamp_tool_tests)
prkos_windows_runtime(building_lamp_tool_tests)
add_test(NAME foundry.editor.building-lamp COMMAND building_lamp_tool_tests
    "${level_fixtures}/empty.json" "${CMAKE_CURRENT_BINARY_DIR}/building-lamp-tool")
set_tests_properties(foundry.editor.building-lamp PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# The Display tab's rulers and grid: a profile loaded, units and presets chosen, a local origin, and what
# rooms, groups and terrain points then snap to.
add_executable(grid_tool_tests gridToolTests.cpp)
target_link_libraries(grid_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(grid_tool_tests prkos_assets prkos_toolkit_assets)
prkos_warnings(grid_tool_tests)
prkos_windows_runtime(grid_tool_tests)
add_test(NAME foundry.editor.grid COMMAND grid_tool_tests
    "${level_fixtures}/empty.json" "${CMAKE_CURRENT_BINARY_DIR}/grid-tool" "${sample_profile}")
set_tests_properties(foundry.editor.grid PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

# Tools, Generate Playground: the dialog, unsaved work, one zone, the level saved and opened again.
add_executable(playground_tool_tests playgroundToolTests.cpp)
target_link_libraries(playground_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(playground_tool_tests prkos_assets prkos_toolkit_assets)
prkos_warnings(playground_tool_tests)
prkos_windows_runtime(playground_tool_tests)
add_test(NAME foundry.editor.playground COMMAND playground_tool_tests
    "${level_fixtures}/empty.json" "${CMAKE_CURRENT_BINARY_DIR}/playground-tool" "${sample_profile}")
set_tests_properties(foundry.editor.playground PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

add_executable(vegetation_tests vegetationTests.cpp)
target_link_libraries(vegetation_tests PRIVATE foundry_editing prkos::runtime)
prkos_warnings(vegetation_tests)
prkos_windows_runtime(vegetation_tests)
add_test(NAME foundry.editing.vegetation COMMAND vegetation_tests "${assets}" "${CMAKE_CURRENT_BINARY_DIR}/planted.json")

add_executable(vegetation_tool_tests vegetationToolTests.cpp)
target_link_libraries(vegetation_tool_tests PRIVATE foundry_editor nlohmann_json::nlohmann_json)
add_dependencies(vegetation_tool_tests prkos_assets prkos_toolkit_assets)
prkos_warnings(vegetation_tool_tests)
prkos_windows_runtime(vegetation_tool_tests)
add_test(NAME foundry.editor.vegetation COMMAND vegetation_tool_tests
    "${assets}/levels/examples/rock-gallery.json" "${CMAKE_CURRENT_BINARY_DIR}/vegetation-tool")
set_tests_properties(foundry.editor.vegetation PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
