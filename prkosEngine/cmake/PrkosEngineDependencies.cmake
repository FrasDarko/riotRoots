# Third-party libraries the engine needs. Each is taken from the system when present and otherwise
# downloaded once, pinned by version (and hash where the archive is stable), into the build tree.
#
#   SDL3            window, input, GPU device      system package (Linux) / official MinGW SDK (Windows)
#   nlohmann_json   level and catalog files        system package or pinned release archive
#   glslang         GLSL -> SPIR-V at build time   host tool `glslangValidator`
include_guard(GLOBAL)
include(FetchContent)

# Imported targets are made GLOBAL so that a game which adds the engine with add_subdirectory()
# can link prkos::engine from its own folder without repeating these find_package calls.

# ---- SDL3 -------------------------------------------------------------------------------------
# SDL_CreateGPURenderer, SDL_LoadPNG and GPU render states were added in SDL 3.4.
set(PRKOS_SDL_VERSION 3.4.2 CACHE STRING "SDL3 release downloaded for Windows cross builds")
set(PRKOS_SDL_MINGW_SHA256 7b8f0c5453ea68e7afc6bacb79c44b8492aa312fce712fb3be5a7b3ada393cb2 CACHE STRING
    "SHA-256 of SDL3-devel-<version>-mingw.tar.gz; update together with PRKOS_SDL_VERSION")
if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND MINGW AND NOT SDL3_DIR)
    # The official development archive carries prebuilt MinGW import libraries and SDL3.dll.
    FetchContent_Declare(prkos_sdl3_mingw
        URL "https://github.com/libsdl-org/SDL/releases/download/release-${PRKOS_SDL_VERSION}/SDL3-devel-${PRKOS_SDL_VERSION}-mingw.tar.gz"
        URL_HASH "SHA256=${PRKOS_SDL_MINGW_SHA256}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(prkos_sdl3_mingw)
    set(SDL3_DIR "${prkos_sdl3_mingw_SOURCE_DIR}/x86_64-w64-mingw32/lib/cmake/SDL3" CACHE PATH "" FORCE)
    set(PRKOS_SDL3_RUNTIME_DLL "${prkos_sdl3_mingw_SOURCE_DIR}/x86_64-w64-mingw32/bin/SDL3.dll"
        CACHE FILEPATH "SDL3.dll copied beside Windows executables" FORCE)
endif()
if(CMAKE_CROSSCOMPILING)
    find_package(SDL3 3.4 CONFIG REQUIRED GLOBAL NO_CMAKE_FIND_ROOT_PATH)
else()
    find_package(SDL3 3.4 CONFIG REQUIRED GLOBAL)
endif()

# ---- nlohmann/json ----------------------------------------------------------------------------
if(NOT CMAKE_CROSSCOMPILING)
    find_package(nlohmann_json 3.10 CONFIG QUIET GLOBAL)
endif()
if(NOT TARGET nlohmann_json::nlohmann_json)
    FetchContent_Declare(prkos_nlohmann_json
        URL "https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz"
        URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(prkos_nlohmann_json)
endif()

# ---- Threads ----------------------------------------------------------------------------------
find_package(Threads REQUIRED GLOBAL)

# ---- glslang ----------------------------------------------------------------------------------
# Shaders are compiled on the build machine, also when cross-compiling for Windows.
find_program(GLSLANG_VALIDATOR glslangValidator REQUIRED NO_CMAKE_FIND_ROOT_PATH)
