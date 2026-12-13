# Compiler settings and the module helper shared by every Riot Engine layer.
include_guard(GLOBAL)

option(RIOT_WARNINGS_AS_ERRORS "Fail the build on any first-party compiler warning" OFF)

# riot_warnings(<target>)
#   Enable the project warning set privately, so third-party code is never affected.
function(riot_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
        if(RIOT_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            # GCC's heuristic flags every `const T& x = find(owner, "key")` whose argument is a
            # temporary, although the result refers into `owner`. It has no true positives here.
            target_compile_options(${target} PRIVATE -Wno-dangling-reference)
        endif()
        if(MINGW)
            # MinGW checks SDL's printf-style functions against the old Microsoft runtime, which
            # lacks %zu, although SDL formats text itself. The Linux build checks the same calls.
            target_compile_options(${target} PRIVATE -Wno-format -Wno-format-extra-args)
        endif()
        if(RIOT_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

# riot_deterministic_math(<target>)
#   Generated geometry must be bit-identical between build types and machines. Forbid the compiler
#   from fusing a*b+c into one FMA instruction, which changes the last bit of the result.
function(riot_deterministic_math target)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -ffp-contract=off)
    elseif(MSVC)
        target_compile_options(${target} PRIVATE /fp:precise)
    endif()
endfunction()

# riot_windows_runtime(<target>)
#   Make a MinGW executable self-contained: no libstdc++/libgcc/winpthread DLLs beside the .exe.
function(riot_windows_runtime target)
    if(MINGW)
        target_link_options(${target} PRIVATE -static)
    endif()
endfunction()

# riot_engine_module(<name> [DETERMINISTIC] [DEPENDS <targets>...] [PRIVATE_DEPENDS <targets>...])
#
#   Declare one engine layer from the calling directory:
#       include/riot/...   public headers, visible to every module that lists this one in DEPENDS
#       src/               implementation and private headers, invisible to other modules
#
#   Creates the static library `riot_<name>` and the alias `riot::<name>`. A module with no sources
#   becomes a header-only INTERFACE library. Listing dependencies here is what enforces the layer
#   order: a module can only include headers of the modules it names.
#
#   Example (riotEngine/geometry/CMakeLists.txt):
#       riot_engine_module(geometry DETERMINISTIC DEPENDS riot::core)
function(riot_engine_module name)
    cmake_parse_arguments(arg "DETERMINISTIC" "" "DEPENDS;PRIVATE_DEPENDS" ${ARGN})
    file(GLOB sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
    set(target riot_${name})
    if(sources)
        add_library(${target} STATIC ${sources})
        target_include_directories(${target}
            PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
            PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_features(${target} PUBLIC cxx_std_20)
        target_link_libraries(${target} PUBLIC ${arg_DEPENDS} PRIVATE ${arg_PRIVATE_DEPENDS})
        riot_warnings(${target})
        if(arg_DETERMINISTIC)
            riot_deterministic_math(${target})
        endif()
    else()
        add_library(${target} INTERFACE)
        target_include_directories(${target}
            INTERFACE "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
        target_compile_features(${target} INTERFACE cxx_std_20)
        target_link_libraries(${target} INTERFACE ${arg_DEPENDS})
    endif()
    add_library(riot::${name} ALIAS ${target})
endfunction()
