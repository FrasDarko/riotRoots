# Foundry tests.
#
# Headless (run by ctest): editing sessions, undo history, room placement, save and reload.
# Probes (built, run by hand): open a real window and measure or capture the GPU renderer.
set(assets "${RIOT_ASSETS_SOURCE}")
set(level_fixtures "${RIOT_ENGINE_SOURCE_DIR}/tests/fixtures/levels")

add_test(NAME foundry.version COMMAND foundry --version)
set_tests_properties(foundry.version PROPERTIES PASS_REGULAR_EXPRESSION "^foundry ${RIOT_ENGINE_VERSION}")

add_executable(level_tests levelEditorTests.cpp)
target_link_libraries(level_tests PRIVATE foundry_editing nlohmann_json::nlohmann_json)
riot_warnings(level_tests)
riot_windows_runtime(level_tests)
add_test(NAME foundry.editing.level-and-local-edits COMMAND level_tests
    "${level_fixtures}" "${CMAKE_CURRENT_BINARY_DIR}/roundtrip.foundry.json")
add_test(NAME foundry.editing.mixed-environments COMMAND level_tests --mixed
    "${assets}/levels/geology-mixed/03-bank.json"
    "${assets}/levels/geology-automatic/01-slender-platforms.json"
    "${assets}/levels/geology-mixed/04-quarry-deck.json"
    "${assets}/levels/geology-mixed/05-quarry-crossing.json"
    "${assets}/levels/geology-automatic/02-broad-bridge.json")
add_test(NAME foundry.editing.terrain-morphology COMMAND level_tests --morphology
    "${assets}/levels/geology-strokes")

add_executable(room_tests roomTests.cpp)
target_link_libraries(room_tests PRIVATE foundry_editing)
riot_warnings(room_tests)
riot_windows_runtime(room_tests)
add_test(NAME foundry.editing.industrial-construction COMMAND room_tests
    "${assets}/levels/recorded/quay.foundry.json" --construction)
add_test(NAME foundry.editing.exterior-passages COMMAND room_tests
    "${assets}/levels/examples" --exterior-passages)
add_test(NAME foundry.editing.room-envelopes COMMAND room_tests "${assets}/levels/examples")

add_executable(history_probe EXCLUDE_FROM_ALL historyProbe.cpp)
target_link_libraries(history_probe PRIVATE foundry_editing)
riot_warnings(history_probe)

# ---- interactive GPU probes -------------------------------------------------------------------
# They use POSIX timing and an X11/Wayland desktop, so they are Linux development tools only.
if(RIOT_BUILD_PROBES AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    function(foundry_probe name)
        add_executable(${name} ${ARGN})
        target_include_directories(${name} PRIVATE "${RIOT_ENGINE_SOURCE_DIR}")
        target_link_libraries(${name} PRIVATE foundry_graphics foundry_editing nlohmann_json::nlohmann_json)
        add_dependencies(${name} foundry_assets)
        riot_warnings(${name})
    endfunction()
    foundry_probe(painter_probe probes/painterProbe.cpp "${FOUNDRY_SOURCE_DIR}/labs/labCases.cpp")
    foundry_probe(architecture_probe probes/architectureProbe.cpp)
    foundry_probe(window_pacing probes/windowPacing.cpp "${FOUNDRY_SOURCE_DIR}/labs/labCases.cpp")
    foundry_probe(terrain_probe probes/terrainProbe.cpp "${FOUNDRY_SOURCE_DIR}/view/terrainCanvas.cpp")

    # The OpenGL comparison renderer consumes the same GLSL, mechanically rewritten to core 3.3.
    set(gl_shaders)
    foreach(shader casting.vert casting.frag parity.frag)
        set(output "${RIOT_STAGED_ASSETS}/shaders/${shader}.330")
        add_custom_command(OUTPUT "${output}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${RIOT_STAGED_ASSETS}/shaders"
            COMMAND "${CMAKE_COMMAND}" "-Dinput=${RIOT_RENDER_SHADER_DIR}/${shader}" "-Doutput=${output}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/probes/backend/probeShader.cmake"
            DEPENDS "${RIOT_RENDER_SHADER_DIR}/${shader}" probes/backend/probeShader.cmake VERBATIM)
        list(APPEND gl_shaders "${output}")
    endforeach()
    foundry_probe(backend_probe probes/backend/compare.cpp probes/backend/glPainter.cpp
        "${FOUNDRY_SOURCE_DIR}/labs/labCases.cpp" ${gl_shaders})
endif()
