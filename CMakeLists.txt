cmake_minimum_required(VERSION 3.22)
project(riot_roots VERSION 0.17.0 LANGUAGES CXX)
set(RIOT_PHASE "G9")
set(CMAKE_CXX_EXTENSIONS OFF)

function(riot_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
endfunction()

add_library(riot_core STATIC src/buildInfo.cpp src/worldScale.cpp src/localSeed.cpp src/camera.cpp
    src/organic/contours.cpp src/organic/planner.cpp src/organic/sections.cpp
    src/terrain/rockSegmentation.cpp src/terrain/plateMorphology.cpp src/terrain/geologicalPlan.cpp src/terrain/geologicalLayout.cpp src/terrain/rockComposition.cpp src/terrain/compositionShape.cpp src/terrain/rockStem.cpp src/terrain/land.cpp src/terrain/geometry.cpp src/terrain/windErosion.cpp src/terrain/bearings.cpp src/levelDocument.cpp src/constructionIslands.cpp src/mixedEnvironment.cpp src/spatialSurvey.cpp src/spatialEvidence.cpp src/architecture/skins.cpp src/architecture/faceSockets.cpp src/architecture/organization.cpp
    src/architecture/infill.cpp src/architecture/connections.cpp src/architecture/enclosure.cpp
    src/architecture/organicEnvelope.cpp src/architecture/wallGeometry.cpp src/architecture/roomSupport.cpp src/architecture/roomBoundaries.cpp
    src/terrain/roomExcavation.cpp)
find_package(nlohmann_json 3.10.5 EXACT CONFIG REQUIRED HINTS "${CMAKE_CURRENT_SOURCE_DIR}/.local/tools/usr/lib/cmake/nlohmann_json")
target_link_libraries(riot_core PRIVATE nlohmann_json::nlohmann_json)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(riot_core PRIVATE -ffp-contract=off)
endif()
target_compile_features(riot_core PUBLIC cxx_std_20)
target_include_directories(riot_core PUBLIC include)
set_property(SOURCE src/buildInfo.cpp PROPERTY COMPILE_DEFINITIONS
    RIOT_VERSION="${PROJECT_VERSION}" RIOT_PHASE="${RIOT_PHASE}")
riot_warnings(riot_core)

find_package(SDL3 3.4.2 EXACT CONFIG REQUIRED)
find_program(GLSLANG_VALIDATOR glslangValidator REQUIRED)
set(asset_dir "${CMAKE_CURRENT_BINARY_DIR}/assets")
add_custom_command(OUTPUT "${asset_dir}/sprite.spv" "${asset_dir}/foot-plate.png"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${asset_dir}"
    COMMAND "${GLSLANG_VALIDATOR}" -V "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sprite.frag" -o "${asset_dir}/sprite.spv"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/assets/foot-plate.png" "${asset_dir}/foot-plate.png"
    DEPENDS shaders/sprite.frag assets/foot-plate.png VERBATIM)
add_custom_target(foundry_assets DEPENDS "${asset_dir}/sprite.spv" "${asset_dir}/foot-plate.png")

file(GLOB material_files CONFIGURE_DEPENDS assets/materials/* assets/materials/geology/* assets/materials/skins/*)
foreach(shader casting.vert casting.frag parity.frag)
    add_custom_command(OUTPUT "${asset_dir}/${shader}.spv"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${asset_dir}"
        COMMAND "${GLSLANG_VALIDATOR}" -V "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}" -o "${asset_dir}/${shader}.spv"
        DEPENDS "shaders/${shader}" VERBATIM)
    list(APPEND painter_assets "${asset_dir}/${shader}.spv")
endforeach()
add_custom_command(OUTPUT "${asset_dir}/materials.stamp"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets/materials" "${asset_dir}/materials"
    COMMAND "${CMAKE_COMMAND}" -E touch "${asset_dir}/materials.stamp" DEPENDS ${material_files} VERBATIM)
# Build the room transmission variant from the same registered material shader. Historical
# castings retain their original shader binary, including diagnostic-channel rounding.
add_custom_command(OUTPUT "${asset_dir}/room.frag.spv"
    COMMAND "${GLSLANG_VALIDATOR}" -V -DROOM_MATERIAL=1
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/casting.frag" -o "${asset_dir}/room.frag.spv"
    DEPENDS shaders/casting.frag VERBATIM)
list(APPEND painter_assets "${asset_dir}/room.frag.spv")
# Compile the geological material branch from the same pigment, normal and lighting shader.
foreach(stage vert frag)
    add_custom_command(OUTPUT "${asset_dir}/geology.${stage}.spv"
        COMMAND "${GLSLANG_VALIDATOR}" -V -DTERRAIN_MATERIAL=1
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/casting.${stage}" -o "${asset_dir}/geology.${stage}.spv"
        DEPENDS "shaders/casting.${stage}" VERBATIM)
    list(APPEND painter_assets "${asset_dir}/geology.${stage}.spv")
endforeach()
add_custom_target(painter_assets DEPENDS ${painter_assets} "${asset_dir}/materials.stamp")
add_library(riot_render STATIC src/render/skinLibrary.cpp src/render/materials.cpp src/render/geologyMesh.cpp src/render/facadeMesh.cpp src/render/painterlyMesh.cpp src/render/paintLayout.cpp
    src/render/gpuResources.cpp src/render/painterlyRenderer.cpp)
find_package(Threads REQUIRED)
target_link_libraries(riot_core PRIVATE Threads::Threads)
target_link_libraries(riot_render PUBLIC riot_core SDL3::SDL3 PRIVATE nlohmann_json::nlohmann_json Threads::Threads)
riot_warnings(riot_render)
add_dependencies(riot_render painter_assets)

set(RIOT_IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.local/imgui-1.91.9b" CACHE PATH "Pinned Dear ImGui v1.91.9b source directory")
if(NOT EXISTS "${RIOT_IMGUI_DIR}/imgui.cpp")
    message(FATAL_ERROR "Provide Dear ImGui v1.91.9b using tools/bootstrap-imgui.sh or RIOT_IMGUI_DIR")
endif()
add_library(foundry_imgui STATIC
    "${RIOT_IMGUI_DIR}/imgui.cpp" "${RIOT_IMGUI_DIR}/imgui_widgets.cpp"
    "${RIOT_IMGUI_DIR}/imgui_tables.cpp" "${RIOT_IMGUI_DIR}/imgui_draw.cpp"
    "${RIOT_IMGUI_DIR}/backends/imgui_impl_sdl3.cpp" "${RIOT_IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp"
    "${RIOT_IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp")
target_include_directories(foundry_imgui SYSTEM PUBLIC "${RIOT_IMGUI_DIR}")
target_link_libraries(foundry_imgui PRIVATE SDL3::SDL3)
file(MAKE_DIRECTORY "${asset_dir}/licenses")
configure_file("${RIOT_IMGUI_DIR}/LICENSE.txt" "${asset_dir}/licenses/Dear-ImGui-MIT.txt" COPYONLY)
configure_file("docs/g8/layouts/05-quarry-crossing.json" "${asset_dir}/examples/quarry.json" COPYONLY)
configure_file("docs/g6-g7/layouts/06-horizontal-landscape.json" "${asset_dir}/examples/geology.json" COPYONLY)
configure_file("docs/g9/levels/06-landscape.json" "${asset_dir}/examples/geological-strokes.json" COPYONLY)
foreach(sample rounded bridge hall tower works gallery yard n62-workshop n62-adjacent n62-multilevel n62-hall n62-asymmetric n62-embedded n62-switchhouse n621-wall-platform n621-nickel-platform n621-floor n621-clerestory
               n622-asymmetric n622-vault n622-connected n622-landings n623-switchhouse)
    configure_file("assets/examples/${sample}.json" "${asset_dir}/examples/${sample}.json" COPYONLY)
endforeach()
foreach(fixture land ravine escarpment rift needles shelter)
    configure_file("assets/terrain/${fixture}.json" "${asset_dir}/terrain/${fixture}.json" COPYONLY)
endforeach()
configure_file(assets/licenses/Roboto-Apache-2.0.txt "${asset_dir}/licenses/Roboto-Apache-2.0.txt" COPYONLY)
configure_file("${RIOT_IMGUI_DIR}/misc/fonts/Roboto-Medium.ttf" "${asset_dir}/Roboto-Medium.ttf" COPYONLY)
add_executable(foundry apps/foundry.cpp apps/foundry/graphics.cpp apps/foundry/scene.cpp
    apps/foundry/lab.cpp apps/foundry/labCases.cpp apps/foundry/organicView.cpp
    apps/foundry/editSession.cpp apps/foundry/levelEditor.cpp apps/foundry/editorUi.cpp apps/foundry/workspace.cpp
    apps/foundry/inspector.cpp apps/foundry/morphologyInspector.cpp apps/foundry/roomPlacement.cpp apps/foundry/surveyPanel.cpp apps/foundry/regionInspector.cpp apps/foundry/terrainCanvas.cpp apps/foundry/terrainLab.cpp apps/foundry/stemLab.cpp apps/foundry/compositionLab.cpp)
target_link_libraries(foundry PRIVATE riot_render foundry_imgui)
add_dependencies(foundry foundry_assets)
riot_warnings(foundry)
add_executable(riot-roots apps/riotRoots.cpp)
target_link_libraries(riot-roots PRIVATE riot_core)
riot_warnings(riot-roots)

find_program(CLANG_FORMAT NAMES clang-format-13 clang-format)
if(CLANG_FORMAT)
    file(GLOB_RECURSE format_inputs CONFIGURE_DEPENDS apps/*.cpp apps/*.hpp include/*.hpp src/*.cpp src/*.hpp tests/*.cpp tests/*.hpp)
    add_custom_target(check-format COMMAND "${CLANG_FORMAT}" --dry-run --Werror ${format_inputs} VERBATIM)
endif()

include(CTest)
find_program(CLANG_TIDY NAMES clang-tidy-13 clang-tidy)
if(CLANG_TIDY AND NOT CMAKE_CROSSCOMPILING)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    set_target_properties(riot_core riot_render foundry riot-roots PROPERTIES EXPORT_COMPILE_COMMANDS ON)
    file(GLOB_RECURSE analysis_inputs CONFIGURE_DEPENDS src/*.cpp apps/*.cpp)
    if(BUILD_TESTING)
        file(GLOB_RECURSE test_analysis_inputs CONFIGURE_DEPENDS tests/*.cpp)
        if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
            list(FILTER test_analysis_inputs EXCLUDE REGEX "tests/(backend/|(windowPacing|architectureProbe)[.]cpp)")
        endif()
        list(APPEND analysis_inputs ${test_analysis_inputs})
    endif()
    # Isolate each translation unit. LLVM 13 can exhaust its diagnostic state when processing all
    # native and test compile commands in one process, hiding the original source location.
    set(analysis_commands)
    foreach(source IN LISTS analysis_inputs)
        list(APPEND analysis_commands COMMAND "${CLANG_TIDY}" -p "${CMAKE_BINARY_DIR}" "${source}")
    endforeach()
    add_custom_target(check-style ${analysis_commands} VERBATIM)
endif()

if(BUILD_TESTING AND (NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR))
    add_test(NAME foundry.version COMMAND foundry --version)
    add_test(NAME riot-roots.startup COMMAND riot-roots)
    set_tests_properties(foundry.version PROPERTIES PASS_REGULAR_EXPRESSION "^foundry ${PROJECT_VERSION} [(]${RIOT_PHASE}[)]")
    set_tests_properties(riot-roots.startup PROPERTIES PASS_REGULAR_EXPRESSION "^riot-roots ${PROJECT_VERSION} [(]${RIOT_PHASE}[)]")
    add_executable(painter_tests tests/painterTests.cpp)
    target_link_libraries(painter_tests PRIVATE riot_render)
    riot_warnings(painter_tests)
    add_test(NAME painter.metric-registration-and-reconstruction COMMAND painter_tests
        "${asset_dir}/materials" "${CMAKE_CURRENT_BINARY_DIR}/painter-roundtrip.foundry.json")
    add_executable(painter_probe tests/painterProbe.cpp apps/foundry/labCases.cpp apps/foundry/graphics.cpp)
    target_link_libraries(painter_probe PRIVATE riot_render)
    add_dependencies(painter_probe foundry_assets)
    riot_warnings(painter_probe)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        foreach(shader casting.vert casting.frag parity.frag)
            set(gl_shader "${asset_dir}/${shader}.330")
            add_custom_command(OUTPUT "${gl_shader}"
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${asset_dir}"
                COMMAND "${CMAKE_COMMAND}" "-Dinput=${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}"
                    "-Doutput=${gl_shader}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/probeShader.cmake"
                DEPENDS "shaders/${shader}" cmake/probeShader.cmake VERBATIM)
            list(APPEND gl_probe_assets "${gl_shader}")
        endforeach()
        add_executable(architecture_probe tests/architectureProbe.cpp apps/foundry/graphics.cpp)
        target_link_libraries(architecture_probe PRIVATE riot_render nlohmann_json::nlohmann_json)
        add_dependencies(architecture_probe foundry_assets)
        riot_warnings(architecture_probe)
        add_executable(window_pacing tests/windowPacing.cpp apps/foundry/editSession.cpp
            apps/foundry/graphics.cpp apps/foundry/labCases.cpp)
        target_link_libraries(window_pacing PRIVATE riot_render)
        add_dependencies(window_pacing foundry_assets)
        riot_warnings(window_pacing)
        add_executable(backend_probe tests/backend/compare.cpp tests/backend/glPainter.cpp
            apps/foundry/graphics.cpp apps/foundry/labCases.cpp ${gl_probe_assets})
        target_link_libraries(backend_probe PRIVATE riot_render)
        add_dependencies(backend_probe foundry_assets)
        riot_warnings(backend_probe)
    endif()
    add_executable(spatial_probe tests/spatialProbe.cpp)
    target_link_libraries(spatial_probe PRIVATE riot_core)
    riot_warnings(spatial_probe)
    foreach(sample rounded bridge tower yard hall works gallery)
        list(APPEND native_examples "${asset_dir}/examples/${sample}.json")
    endforeach()
    add_test(NAME survey.bundled-examples COMMAND spatial_probe --check ${native_examples})
    add_executable(room_tests tests/roomTests.cpp apps/foundry/editSession.cpp)
    target_link_libraries(room_tests PRIVATE riot_core)
    riot_warnings(room_tests)
    add_test(NAME foundry.industrial-construction COMMAND room_tests "${CMAKE_CURRENT_SOURCE_DIR}/docs/n6-3/quay.foundry.json" --construction)
    add_test(NAME foundry.exterior-passages COMMAND room_tests "${CMAKE_CURRENT_SOURCE_DIR}/assets/examples" --exterior-passages)
    add_test(NAME foundry.room-envelopes COMMAND room_tests "${CMAKE_CURRENT_SOURCE_DIR}/assets/examples")
    add_executable(architecture_tests tests/architectureTests.cpp)
    target_link_libraries(architecture_tests PRIVATE riot_core nlohmann_json::nlohmann_json)
    riot_warnings(architecture_tests)
    add_test(NAME architecture.reference-4.6.1 COMMAND architecture_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/architecture.json")
    add_executable(advanced_authoring tests/advancedAuthoring.cpp)
    target_link_libraries(advanced_authoring PRIVATE riot_core)
    riot_warnings(advanced_authoring)
    add_test(NAME foundry.recorded-advanced-yard COMMAND advanced_authoring "${CMAKE_CURRENT_SOURCE_DIR}/docs/n6")
    add_executable(history_probe EXCLUDE_FROM_ALL tests/historyProbe.cpp apps/foundry/editSession.cpp)
    target_link_libraries(history_probe PRIVATE riot_core)
    riot_warnings(history_probe)
    add_executable(level_tests tests/levelEditorTests.cpp apps/foundry/editSession.cpp)
    target_link_libraries(level_tests PRIVATE riot_core nlohmann_json::nlohmann_json)
    riot_warnings(level_tests)
    add_test(NAME foundry.level-and-local-edits COMMAND level_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/levels" "${CMAKE_CURRENT_BINARY_DIR}/roundtrip.foundry.json")
    add_executable(composition_tests tests/compositionTests.cpp)
    target_link_libraries(composition_tests PRIVATE riot_core)
    riot_warnings(composition_tests)
    add_test(NAME foundry.mixed-environments COMMAND level_tests --mixed
        "${CMAKE_CURRENT_SOURCE_DIR}/docs/g8/layouts/03-bank.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/docs/g6-g7/layouts/01-slender-platforms.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/docs/g8/layouts/04-quarry-deck.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/docs/g8/layouts/05-quarry-crossing.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/docs/g6-g7/layouts/02-broad-bridge.json")
    add_test(NAME foundry.terrain-morphology COMMAND level_tests --morphology "${CMAKE_CURRENT_SOURCE_DIR}/docs/g9/levels")
    add_test(NAME terrain.stroke-composition COMMAND composition_tests --strokes "${CMAKE_CURRENT_SOURCE_DIR}/docs/g9/levels")
    add_test(NAME terrain.automatic-geology COMMAND composition_tests --automatic "${CMAKE_CURRENT_SOURCE_DIR}/docs/g6-g7/layouts")
    add_test(NAME terrain.geological-composition COMMAND composition_tests "${CMAKE_CURRENT_SOURCE_DIR}/docs/g3-g5/studies")
    add_executable(stem_tests tests/stemTests.cpp)
    target_link_libraries(stem_tests PRIVATE riot_core)
    riot_warnings(stem_tests)
    add_test(NAME terrain.parametric-stems COMMAND stem_tests "${CMAKE_CURRENT_SOURCE_DIR}/docs/g1-g2/inputs")
    add_executable(terrain_tests tests/terrainTests.cpp)
    target_link_libraries(terrain_tests PRIVATE riot_core)
    riot_warnings(terrain_tests)
    add_test(NAME terrain.metric-grammar-and-grounding COMMAND terrain_tests
        "${asset_dir}/terrain/land.json" "${asset_dir}/terrain/ravine.json")
    add_test(NAME terrain.advanced-geology COMMAND terrain_tests --geology
        "${asset_dir}/terrain/land.json" "${asset_dir}/terrain/rift.json" "${asset_dir}/terrain/needles.json")
    add_executable(terrain_probe tests/terrainProbe.cpp apps/foundry/terrainCanvas.cpp)
    target_link_libraries(terrain_probe PRIVATE riot_core SDL3::SDL3 nlohmann_json::nlohmann_json)
    riot_warnings(terrain_probe)
    add_executable(metric_tests tests/metricTests.cpp)
    target_link_libraries(metric_tests PRIVATE riot_core)
    riot_warnings(metric_tests)
    add_test(NAME core.metric-reference-and-camera COMMAND metric_tests)
    set(RIOT_REFERENCE_NODE "" CACHE FILEPATH "Optional Node 24 executable for live reference comparisons")
    add_executable(organic_tests tests/organicTests.cpp)
    target_link_libraries(organic_tests PRIVATE riot_core)
    riot_warnings(organic_tests)
    add_test(NAME organic.native-invariants COMMAND organic_tests)
    add_executable(organic_probe tests/organicProbe.cpp)
    target_link_libraries(organic_probe PRIVATE riot_core)
    riot_warnings(organic_probe)
    if(RIOT_REFERENCE_NODE)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        add_test(NAME survey.integrated-reference COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/spatialParity.py" --node "${RIOT_REFERENCE_NODE}"
            $<TARGET_FILE:spatial_probe> ${native_examples}
            "${CMAKE_CURRENT_SOURCE_DIR}/docs/n5/nested-yard.foundry.json"
            "${CMAKE_CURRENT_SOURCE_DIR}/docs/n5/bearing-yard.foundry.json"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/levels/platform.json"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/levels/workshop.json"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/levels/survey-yard.json")
        add_test(NAME survey.locked-reference COMMAND "${RIOT_REFERENCE_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/spatial-reference.cjs")
        set_tests_properties(survey.locked-reference PROPERTIES ENVIRONMENT "ELECTRON_RUN_AS_NODE=1")
        foreach(stage sections plan full extended levels)
            add_test(NAME organic.reference-${stage} COMMAND "${RIOT_REFERENCE_NODE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/organic-parity.mjs" $<TARGET_FILE:organic_probe> "${stage}")
            set_tests_properties(organic.reference-${stage} PROPERTIES ENVIRONMENT "ELECTRON_RUN_AS_NODE=1")
        endforeach()
        add_test(NAME core.locked-javascript-reference
            COMMAND "${RIOT_REFERENCE_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/metric-reference.mjs" --check)
        set_tests_properties(core.locked-javascript-reference PROPERTIES ENVIRONMENT "ELECTRON_RUN_AS_NODE=1")
    endif()
endif()

# Golden-output regression tool (see tests/engineSnapshot.cpp).
if(BUILD_TESTING)
    add_executable(engine_snapshot tests/engineSnapshot.cpp)
    target_link_libraries(engine_snapshot PRIVATE riot_render)
    riot_warnings(engine_snapshot)
endif()
