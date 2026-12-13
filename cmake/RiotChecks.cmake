# Source hygiene targets. None of them is part of the default build.
#
#     cmake --build --preset release --target format         rewrite sources with clang-format
#     cmake --build --preset release --target check-format   fail if any source needs formatting
#     cmake --build --preset release --target check-layers   verify module dependency rules
#     cmake --build --preset release --target check-tidy     clang-tidy naming and braces policy
include_guard(GLOBAL)

file(GLOB_RECURSE riot_sources CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/riotEngine/*.cpp" "${CMAKE_SOURCE_DIR}/riotEngine/*.hpp"
    "${CMAKE_SOURCE_DIR}/foundry/*.cpp" "${CMAKE_SOURCE_DIR}/foundry/*.hpp"
    "${CMAKE_SOURCE_DIR}/riotRoots/*.cpp" "${CMAKE_SOURCE_DIR}/riotRoots/*.hpp")

find_program(CLANG_FORMAT NAMES clang-format)
if(CLANG_FORMAT)
    add_custom_target(format COMMAND "${CLANG_FORMAT}" -i ${riot_sources} VERBATIM)
    add_custom_target(check-format COMMAND "${CLANG_FORMAT}" --dry-run --Werror ${riot_sources} VERBATIM)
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
    file(GLOB_RECURSE riot_translation_units CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/riotEngine/*.cpp" "${CMAKE_SOURCE_DIR}/foundry/*.cpp"
        "${CMAKE_SOURCE_DIR}/riotRoots/*.cpp")
    # One process per translation unit keeps each diagnostic attached to its own file.
    set(tidy_commands)
    foreach(source IN LISTS riot_translation_units)
        list(APPEND tidy_commands COMMAND "${CLANG_TIDY}" --quiet -p "${CMAKE_BINARY_DIR}" "${source}")
    endforeach()
    add_custom_target(check-tidy ${tidy_commands} VERBATIM)
endif()
