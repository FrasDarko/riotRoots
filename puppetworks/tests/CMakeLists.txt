# Puppetworks tests.
#
# Head-less (run by ctest): the workbench - the movement's numbers and its three charts, the rig bench, its
# self tests, the view's geometry and the playground (workbenchTests.cpp), and the Course page's editor, camera,
# reaction test, texts, players and playfield (playTests.cpp). Interface (run by ctest, skipped without a desktop):
# each page opened in a hidden window for some frames, the version, an unknown option refused.
link_libraries(prkos::testing) # require(): prkosEngine/tests/support
add_executable(puppetworks_workbench_tests workbenchTests.cpp)
target_link_libraries(puppetworks_workbench_tests PRIVATE puppetworks_workbench)
prkos_warnings(puppetworks_workbench_tests)
prkos_windows_runtime(puppetworks_workbench_tests)
add_executable(puppetworks_play_tests playTests.cpp)
target_link_libraries(puppetworks_play_tests PRIVATE puppetworks_workbench)
prkos_warnings(puppetworks_play_tests)
prkos_windows_runtime(puppetworks_play_tests)
foreach(case course-editing freehand course-view triangles reaction-test play-info players playfield
        shared-tuning swing-marks movement-analysis export-default layers-as-played)
    add_test(NAME puppetworks.workbench.${case} COMMAND puppetworks_play_tests ${case})
endforeach()
# What Puppetworks exports of the real batter: Foundry's and the game's playground tests read this file.
add_test(NAME puppetworks.workbench.movement-export
    COMMAND puppetworks_play_tests movement-export "${CMAKE_BINARY_DIR}/movement-profile.json")
set_tests_properties(puppetworks.workbench.movement-export PROPERTIES FIXTURES_SETUP movement-profile)
foreach(case movement-tuning speed-chart jump-chart climb-chart rig-bench rig-checks layer-bench layer-strip
        viewing playground playback)
    add_test(NAME puppetworks.workbench.${case} COMMAND puppetworks_workbench_tests ${case})
endforeach()

add_test(NAME puppetworks.version COMMAND puppetworks --version)
set_tests_properties(puppetworks.version PROPERTIES PASS_REGULAR_EXPRESSION "^puppetworks .*Prkos Engine ${PRKOS_ENGINE_VERSION}")
add_test(NAME puppetworks.unknown-option COMMAND puppetworks --no-such-option)
set_tests_properties(puppetworks.unknown-option PROPERTIES WILL_FAIL TRUE)

# The pages in a hidden window. Skipped (exit code 77) where there is no desktop session. The desktop stack
# keeps allocations until exit (see foundry/tests), so the sanitizer checks these for memory errors only.
foreach(page course layers rig curves)
    add_test(NAME puppetworks.gui.${page} COMMAND puppetworks --page ${page} --frames 30 --hidden)
    set_tests_properties(puppetworks.gui.${page} PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
        ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endforeach()
add_test(NAME puppetworks.gui.layers-strike COMMAND puppetworks --page layers --demo --speed 0.25 --frames 30
    --hidden)
add_test(NAME puppetworks.unknown-speed COMMAND puppetworks --speed 3)
set_tests_properties(puppetworks.unknown-speed PROPERTIES WILL_FAIL TRUE)
add_test(NAME puppetworks.gui.layers-strip COMMAND puppetworks --demo --strip
    "${CMAKE_CURRENT_BINARY_DIR}/strip.png" --frames 30 --hidden)
set_tests_properties(puppetworks.gui.layers-strip PROPERTIES FAIL_REGULAR_EXPRESSION "puppetworks: [^s]")
set_tests_properties(puppetworks.gui.layers-strike puppetworks.gui.layers-strip PROPERTIES SKIP_RETURN_CODE 77
    LABELS gui ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
