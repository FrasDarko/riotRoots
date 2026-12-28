# Toolkit tests: the head-less half (graph layout and hit-testing, drag limits, grid, dashes, slider rules).
link_libraries(prkos::testing) # require(): prkosEngine/tests/support
add_executable(toolkit_tests toolkitTests.cpp)
target_link_libraries(toolkit_tests PRIVATE prkos_toolkit_core)
prkos_warnings(toolkit_tests)
prkos_windows_runtime(toolkit_tests)
foreach(case graph-layout graph-hit-testing graph-drag-limits graph-grid-and-text graph-dashes graph-builder
        params-stepping params-tables)
    add_test(NAME toolkit.${case} COMMAND toolkit_tests ${case})
endforeach()
