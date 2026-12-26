# buildInfo: the engine's version and the number of every component, read from git. Depends on nothing.
#
# A library of its own, linked by programs only: its content changes with every commit, and whatever links
# it is linked again.
prkos_engine_module(buildInfo)
target_include_directories(prkos_buildInfo PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# The components registered by the time configuration ends, one "group|name|folder" per line.
set(components "${CMAKE_CURRENT_BINARY_DIR}/components.txt")
file(GENERATE OUTPUT "${components}"
    CONTENT "$<JOIN:$<TARGET_PROPERTY:prkos_buildInfo,PRKOS_COMPONENTS>,\n>\n")

# Runs on every build, because a commit changes no source file. The output is rewritten only when it differs.
find_package(Git QUIET)
add_custom_target(prkos_version_data
    COMMAND "${CMAKE_COMMAND}" "-DGIT=${GIT_EXECUTABLE}" "-DENGINE=${CMAKE_CURRENT_SOURCE_DIR}/.."
        "-DCOMPONENTS=${components}" "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/generated/versionData.inc"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/writeVersionData.cmake"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/generated/versionData.inc"
    COMMENT "Reading versions from git" VERBATIM)
add_dependencies(prkos_buildInfo prkos_version_data)

if(BUILD_TESTING AND GIT_EXECUTABLE)
    add_test(NAME engine.buildInfo.numbers
        COMMAND "${CMAKE_COMMAND}" "-DGIT=${GIT_EXECUTABLE}" "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}/scratch"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/numbersTest.cmake")
endif()
