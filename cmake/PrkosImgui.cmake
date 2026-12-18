# Dear ImGui is used by the desktop tools (toolkit, Foundry, Puppetworks); the engine and the game never do.
include_guard(GLOBAL)
include(FetchContent)

# prkos_provide_imgui()
#   Defines the static library `prkos_imgui` (core, SDL3 platform backend, SDL_Renderer3 backend and
#   std::string helpers) and sets PRKOS_IMGUI_SOURCE_DIR for staging its font and license.
#   Source order: -DPRKOS_IMGUI_DIR=<path>, then .local/imgui-1.91.9b, then a pinned download.
function(prkos_provide_imgui)
    set(PRKOS_IMGUI_DIR "" CACHE PATH "Dear ImGui v1.91.9b source directory (downloaded when empty)")
    set(imgui_dir "${PRKOS_IMGUI_DIR}")
    if(NOT imgui_dir AND EXISTS "${CMAKE_SOURCE_DIR}/.local/imgui-1.91.9b/imgui.cpp")
        set(imgui_dir "${CMAKE_SOURCE_DIR}/.local/imgui-1.91.9b")
    endif()
    if(NOT imgui_dir)
        FetchContent_Declare(prkos_imgui_source
            URL "https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.91.9b"
            URL_HASH SHA256=8e1bbc76c71d74fef2fb85db7e7ca8eba13d6a86623c54992b60162db554ffdb
            DOWNLOAD_NAME imgui-1.91.9b.tar.gz
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
        FetchContent_MakeAvailable(prkos_imgui_source)
        set(imgui_dir "${prkos_imgui_source_SOURCE_DIR}")
    endif()
    add_library(prkos_imgui STATIC
        "${imgui_dir}/imgui.cpp" "${imgui_dir}/imgui_widgets.cpp"
        "${imgui_dir}/imgui_tables.cpp" "${imgui_dir}/imgui_draw.cpp"
        "${imgui_dir}/backends/imgui_impl_sdl3.cpp" "${imgui_dir}/backends/imgui_impl_sdlrenderer3.cpp"
        "${imgui_dir}/misc/cpp/imgui_stdlib.cpp")
    target_include_directories(prkos_imgui SYSTEM PUBLIC "${imgui_dir}")
    target_compile_features(prkos_imgui PUBLIC cxx_std_20)
    target_link_libraries(prkos_imgui PRIVATE SDL3::SDL3)
    set(PRKOS_IMGUI_SOURCE_DIR "${imgui_dir}" PARENT_SCOPE)
endfunction()
