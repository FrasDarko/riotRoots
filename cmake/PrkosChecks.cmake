# Source hygiene targets. None of them is part of the default build.
#
#     cmake --build --preset release --target format         rewrite sources with clang-format
#     cmake --build --preset release --target check-format   fail if any source needs formatting
#     cmake --build --preset release --target check-layers   verify module dependency rules
#     cmake --build --preset release --target check-tidy     clang-tidy naming and braces policy
include_guard(GLOBAL)

file(GLOB_RECURSE prkos_sources CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/tools/atlas/*.cpp"
    "${CMAKE_SOURCE_DIR}/atlas/*.cpp" "${CMAKE_SOURCE_DIR}/atlas/*.hpp"
    "${CMAKE_SOURCE_DIR}/prkosEngine/*.cpp" "${CMAKE_SOURCE_DIR}/prkosEngine/*.hpp"
    "${CMAKE_SOURCE_DIR}/foundry/*.cpp" "${CMAKE_SOURCE_DIR}/foundry/*.hpp"
    "${CMAKE_SOURCE_DIR}/seedAndSprocket/*.cpp" "${CMAKE_SOURCE_DIR}/seedAndSprocket/*.hpp"
    "${CMAKE_SOURCE_DIR}/toolkit/*.cpp" "${CMAKE_SOURCE_DIR}/toolkit/*.hpp"
    "${CMAKE_SOURCE_DIR}/nursery/*.cpp" "${CMAKE_SOURCE_DIR}/nursery/*.hpp"
    "${CMAKE_SOURCE_DIR}/puppetworks/*.cpp" "${CMAKE_SOURCE_DIR}/puppetworks/*.hpp")

find_program(CLANG_FORMAT NAMES clang-format)
if(CLANG_FORMAT)
    add_custom_target(format COMMAND "${CLANG_FORMAT}" -i ${prkos_sources} VERBATIM)
    add_custom_target(check-format COMMAND "${CLANG_FORMAT}" --dry-run --Werror ${prkos_sources} VERBATIM)
endif()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_custom_target(check-layers
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/checkLayers.py" "${CMAKE_SOURCE_DIR}"
        VERBATIM)
    add_custom_target(check-links
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/checkLinks.py" "${CMAKE_SOURCE_DIR}"
        VERBATIM)
    if(BUILD_TESTING)
        add_test(NAME workspace.layers
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/checkLayers.py" "${CMAKE_SOURCE_DIR}")
        add_test(NAME workspace.links
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/checkLinks.py" "${CMAKE_SOURCE_DIR}")
    endif()
endif()

find_program(CLANG_TIDY NAMES clang-tidy)
if(CLANG_TIDY AND NOT CMAKE_CROSSCOMPILING)
    file(GLOB_RECURSE prkos_translation_units CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/prkosEngine/*.cpp" "${CMAKE_SOURCE_DIR}/foundry/*.cpp"
        "${CMAKE_SOURCE_DIR}/seedAndSprocket/*.cpp" "${CMAKE_SOURCE_DIR}/toolkit/*.cpp"
        "${CMAKE_SOURCE_DIR}/puppetworks/*.cpp" "${CMAKE_SOURCE_DIR}/nursery/*.cpp")
    # One process per translation unit keeps each diagnostic attached to its own file.
    set(tidy_commands)
    foreach(source IN LISTS prkos_translation_units)
        list(APPEND tidy_commands COMMAND "${CLANG_TIDY}" --quiet -p "${CMAKE_BINARY_DIR}" "${source}")
    endforeach()
    add_custom_target(check-tidy ${tidy_commands} VERBATIM)
endif()
