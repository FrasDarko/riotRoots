# MichelsonMorley tests.
#
# Head-less (run by ctest): every MM_TEST case of the files below becomes its own test,
# michelsonMorley.studio.<case>, found by reading the sources at configure time, so adding a case needs no
# edit here. Interface (run by ctest, skipped without a desktop): the window for some frames, the version,
# an unknown option refused.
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

add_test(NAME michelsonMorley.version COMMAND michelson-morley --version)
set_tests_properties(michelsonMorley.version PROPERTIES PASS_REGULAR_EXPRESSION "^michelson-morley ")
add_test(NAME michelsonMorley.unknown-option COMMAND michelson-morley --no-such-option)
set_tests_properties(michelsonMorley.unknown-option PROPERTIES WILL_FAIL TRUE)
# The window for some frames, hidden. Skipped (exit code 77) where there is no desktop session.
add_test(NAME michelsonMorley.gui.window COMMAND michelson-morley --frames 30 --hidden)
set_tests_properties(michelsonMorley.gui.window PROPERTIES SKIP_RETURN_CODE 77 LABELS gui
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
