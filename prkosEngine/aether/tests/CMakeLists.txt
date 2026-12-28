# aether.*: Aether's rules without a window or a GPU, one test per rule.
#
#     ctest --preset release -R aether.        run them all
#     ctest --preset release -R aether.barrier run one
#
# The fixtures are small effect definitions; the GLSL is not compiled or run by these tests.
link_libraries(prkos::testing) # require(): prkosEngine/tests/support
add_executable(aether_tests aetherTests.cpp)
target_link_libraries(aether_tests PRIVATE prkos::aether)
prkos_warnings(aether_tests)
prkos_windows_runtime(aether_tests)

foreach(rule loader lifetime time collisions subemitters atlas mapping medium transmittance barrier reciprocity edges
        gatherScatter memory quality composition housing beamMouth random gpuPlan worldMasks fogEdges
        beams backdrop)
    add_test(NAME aether.${rule} COMMAND aether_tests ${rule} "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
endforeach()

# The backdrop the game starts with can be read.
add_test(NAME aether.backdrop.default COMMAND aether-backdrop
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../assets/backdrops/default.json" "${CMAKE_CURRENT_BINARY_DIR}/backdrop.ppm" w 64 h 36)

# The validator on the fixtures: valid files pass, every invalid one is refused.
add_test(NAME aether.validate.valid COMMAND aether-validate "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/valid/sparks.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/valid/explosion.json" "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/valid/lamp.json")
foreach(name unknown-field cycle frames schema sparks-broken)
    add_test(NAME aether.validate.${name} COMMAND aether-validate "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/invalid/${name}.json")
    set_tests_properties(aether.validate.${name} PROPERTIES WILL_FAIL TRUE)
endforeach()
