cmake_minimum_required(VERSION 3.22)
project(riot_roots VERSION 0.2.0 LANGUAGES CXX)
set(CMAKE_CXX_EXTENSIONS OFF)

function(riot_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
endfunction()

add_library(riot_core STATIC src/build_info.cpp src/world_scale.cpp src/local_seed.cpp src/camera.cpp)
target_compile_features(riot_core PUBLIC cxx_std_20)
target_include_directories(riot_core PUBLIC include)
target_compile_definitions(riot_core PRIVATE RIOT_VERSION="${PROJECT_VERSION}")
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

add_executable(foundry apps/foundry.cpp apps/foundry/graphics.cpp apps/foundry/scene.cpp)
target_link_libraries(foundry PRIVATE riot_core SDL3::SDL3)
add_dependencies(foundry foundry_assets)
riot_warnings(foundry)
add_executable(riot-roots apps/riot_roots.cpp)
target_link_libraries(riot-roots PRIVATE riot_core)
riot_warnings(riot-roots)

find_program(CLANG_FORMAT NAMES clang-format-13 clang-format)
if(CLANG_FORMAT)
    file(GLOB_RECURSE format_inputs CONFIGURE_DEPENDS apps/*.cpp apps/*.hpp include/*.hpp src/*.cpp tests/*.cpp)
    add_custom_target(check-format COMMAND "${CLANG_FORMAT}" --dry-run --Werror ${format_inputs} VERBATIM)
endif()

include(CTest)
if(BUILD_TESTING AND (NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR))
    add_test(NAME foundry.version COMMAND foundry --version)
    add_test(NAME riot-roots.startup COMMAND riot-roots)
    set_tests_properties(foundry.version PROPERTIES PASS_REGULAR_EXPRESSION "^foundry ${PROJECT_VERSION} [(]N1[)]")
    set_tests_properties(riot-roots.startup PROPERTIES PASS_REGULAR_EXPRESSION "^riot-roots ${PROJECT_VERSION} [(]N1[)]")
    add_executable(metric_tests tests/metric_tests.cpp)
    target_link_libraries(metric_tests PRIVATE riot_core)
    riot_warnings(metric_tests)
    add_test(NAME core.metric-reference-and-camera COMMAND metric_tests)
    set(RIOT_REFERENCE_NODE "" CACHE FILEPATH "Optional Node 24 executable for live reference comparisons")
    if(RIOT_REFERENCE_NODE)
        add_test(NAME core.locked-javascript-reference
            COMMAND "${RIOT_REFERENCE_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/metric-reference.mjs" --check)
        set_tests_properties(core.locked-javascript-reference PROPERTIES ENVIRONMENT "ELECTRON_RUN_AS_NODE=1")
    endif()
endif()
