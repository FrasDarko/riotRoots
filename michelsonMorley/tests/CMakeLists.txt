# MichelsonMorley tests.
#
# Head-less (run by ctest): every MM_TEST case of the files below becomes its own test,
# michelsonMorley.studio.<case>, found by reading the sources at configure time, so adding a case needs no
# edit here. Interface (run by ctest, skipped without a desktop): the window for some frames in each
# workspace and in the scripted first and second flows, the version, an unknown option or demo refused.
set(michelson_morley_test_files)
file(GLOB michelson_morley_test_files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*Tests.cpp")
add_executable(michelson_morley_tests testing.cpp ${michelson_morley_test_files})
target_link_libraries(michelson_morley_tests PRIVATE michelson_morley_studio)
target_compile_definitions(michelson_morley_tests PRIVATE
    MICHELSON_MORLEY_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
    MICHELSON_MORLEY_AETHER_FIXTURES="${PRKOS_ASSETS_SOURCE}/../prkosEngine/aether/tests/fixtures")
prkos_warnings(michelson_morley_tests)
prkos_windows_runtime(michelson_morley_tests)
foreach(file IN LISTS michelson_morley_test_files)
    file(STRINGS "${file}" cases REGEX "^MM_TEST\\([A-Za-z0-9_]+\\)")
    foreach(line IN LISTS cases)
        string(REGEX REPLACE "^MM_TEST\\(([A-Za-z0-9_]+)\\).*" "\\1" case "${line}")
        add_test(NAME michelsonMorley.studio.${case} COMMAND michelson_morley_tests ${case})
        set_tests_properties(michelsonMorley.studio.${case} PROPERTIES
            ENVIRONMENT "MICHELSON_MORLEY_TEST_SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/scratch")
    endforeach()
endforeach()

# Navigate real workspaces and edit a document in ImGui without requiring a desktop or a GPU.
add_executable(michelson_morley_workflow_test ../app/tests/workflow.cpp)
target_link_libraries(michelson_morley_workflow_test PRIVATE michelson_morley_editor)
prkos_warnings(michelson_morley_workflow_test)
prkos_windows_runtime(michelson_morley_workflow_test)
add_dependencies(michelson_morley_workflow_test prkos_toolkit_assets)
add_test(NAME michelsonMorley.workflow COMMAND michelson_morley_workflow_test)

# Exercise the GPU worker and the SDL compositor together, including the final texture copy.
add_executable(michelson_morley_display_test ../app/tests/gpuDisplay.cpp)
target_link_libraries(michelson_morley_display_test PRIVATE michelson_morley_playback)
prkos_warnings(michelson_morley_display_test)
prkos_windows_runtime(michelson_morley_display_test)
add_dependencies(michelson_morley_display_test prkos_shaders)
add_test(NAME michelsonMorley.gui.gpu-display COMMAND michelson_morley_display_test)
set_tests_properties(michelsonMorley.gui.gpu-display PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    RUN_SERIAL TRUE ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

add_test(NAME michelsonMorley.version COMMAND michelson-morley --version)
add_test(NAME michelsonMorley.gui.aether-player
    COMMAND aether-player --hidden --scene night-sequence --step 36 --frames 3)
add_test(NAME michelsonMorley.gui.aether-player-hd
    COMMAND aether-player --hidden --scene fog-chamber --slits --resolution 1920x1080 --frames 1)
add_test(NAME michelsonMorley.gui.aether-player-detail
    COMMAND aether-player --hidden --scene crawler-beam --detail --resolution 960x540 --frames 1)
set_tests_properties(michelsonMorley.gui.aether-player michelsonMorley.gui.aether-player-hd
    michelsonMorley.gui.aether-player-detail PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    RUN_SERIAL TRUE TIMEOUT 60 ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
set_tests_properties(michelsonMorley.gui.aether-player PROPERTIES
    PASS_REGULAR_EXPRESSION "Aether Player: (GPU|CPU) 480x270,")
set_tests_properties(michelsonMorley.gui.aether-player-hd PROPERTIES
    PASS_REGULAR_EXPRESSION "Aether Player: (GPU 1920x1080, per-pixel shadows|CPU 1920x1080,)")
set_tests_properties(michelsonMorley.gui.aether-player-detail PROPERTIES
    PASS_REGULAR_EXPRESSION "Aether Player: (GPU|CPU) 960x540, light grid 512x")
add_test(NAME michelsonMorley.aether-player-invalid-resolution
    COMMAND aether-player --hidden --resolution 0x0 --frames 1)
set_tests_properties(michelsonMorley.aether-player-invalid-resolution PROPERTIES WILL_FAIL TRUE)
set_tests_properties(michelsonMorley.version PROPERTIES PASS_REGULAR_EXPRESSION "^michelson-morley .*Prkos Engine ${PRKOS_ENGINE_VERSION}")
add_test(NAME michelsonMorley.unknown-option COMMAND michelson-morley --no-such-option)
set_tests_properties(michelsonMorley.unknown-option PROPERTIES WILL_FAIL TRUE)
# The window for some frames in each workspace, hidden, with no session (nothing of the user's is read or
# written). Skipped (exit code 77) where there is no desktop session. Run them one at a time on the CPU
# Vulkan driver: ctest -L gui -j 1.
foreach(workspace effect scene lighting performance)
    add_test(NAME michelsonMorley.gui.${workspace}
        COMMAND michelson-morley --no-session --hidden --frames 30 --workspace ${workspace})
    set_tests_properties(michelsonMorley.gui.${workspace} PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
        RUN_SERIAL TRUE ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endforeach()
# The first flow scripted: open furnace-burst, Preview Solo, the flash, a parameter changed.
add_test(NAME michelsonMorley.gui.effect-demo
    COMMAND michelson-morley --no-session --hidden --frames 60 --demo effect)
set_tests_properties(michelsonMorley.gui.effect-demo PROPERTIES SKIP_RETURN_CODE 77 LABELS gui RUN_SERIAL TRUE
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
# The second flow scripted (Scene workspace): the Fog Chamber at the flash, a Slit Wall added and moved while
# paused (Inspect Lighting); and the scene tree with an obstacle selected.
foreach(demo slit-wall scene)
    add_test(NAME michelsonMorley.gui.${demo}-demo
        COMMAND michelson-morley --no-session --hidden --frames 120 --demo ${demo})
    set_tests_properties(michelsonMorley.gui.${demo}-demo PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
        RUN_SERIAL TRUE ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endforeach()
# The Lighting workspace scripted: the probe behind the slit wall, A/B of ambient fog and R-HRC, the first
# experiment's steps 1 and 2.
foreach(demo lighting compare experiment)
    add_test(NAME michelsonMorley.gui.${demo}-demo
        COMMAND michelson-morley --no-session --hidden --frames 120 --demo ${demo})
    set_tests_properties(michelsonMorley.gui.${demo}-demo PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
        RUN_SERIAL TRUE ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endforeach()
# The Performance workspace scripted: the Medium profile with a memory budget Aether answers with a smaller
# transfer (the passes table); a short Performance Lab series on its own thread (quitting before it ends
# cancels and joins it).
foreach(demo profile lab)
    add_test(NAME michelsonMorley.gui.${demo}-demo
        COMMAND michelson-morley --no-session --hidden --frames 120 --demo ${demo})
    set_tests_properties(michelsonMorley.gui.${demo}-demo PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
        RUN_SERIAL TRUE ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endforeach()
# The graphics device events (pushed by the demos, as a driver would send them): a reset makes the textures
# again; a loss stops drawing and writes the modified document as a recovery draft before quitting.
add_test(NAME michelsonMorley.gui.device-reset-demo
    COMMAND michelson-morley --no-session --hidden --frames 90 --demo device-reset)
add_test(NAME michelsonMorley.gui.device-lost-demo
    COMMAND michelson-morley --no-session --hidden --frames 90 --demo device-lost)
set_tests_properties(michelsonMorley.gui.device-reset-demo PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    RUN_SERIAL TRUE ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0"
    PASS_REGULAR_EXPRESSION "graphics device reset: textures made again")
set_tests_properties(michelsonMorley.gui.device-lost-demo PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    RUN_SERIAL TRUE ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0"
    PASS_REGULAR_EXPRESSION "recovery drafts on disk: 1")
add_test(NAME michelsonMorley.unknown-demo COMMAND michelson-morley --no-session --demo no-such-demo)
set_tests_properties(michelsonMorley.unknown-demo PROPERTIES WILL_FAIL TRUE)
