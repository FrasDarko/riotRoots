# Foundry: the procedural level editor.
#
#   app/        process entry point and the event loop
#   graphics/   Foundry's graphics shell on top of the engine's platform layer
#   editing/    document editing, undo history and placement logic (no window, no UI: unit-testable)
#   editor/     the level editor workspace: tools, canvas, inspectors
#   ui/         Dear ImGui lifetime and shared widgets
#   view/       drawing primitives shared by the editor and the labs
#   labs/       stand-alone study modes for single generators
#   tests/      headless editing tests and interactive GPU probes
#
# Sources include each other relative to this folder, e.g. #include "editing/editSession.hpp".
include(PrkosImgui)
prkos_provide_imgui()

set(FOUNDRY_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

# Everything that changes a level without drawing anything. Tests link this library directly.
add_library(foundry_editing STATIC editing/boxEditing.cpp editing/editSession.cpp editing/roomPlacement.cpp
    editing/terrainCurves.cpp editing/terrainPreview.cpp editing/tunnelEditing.cpp)
find_package(Threads REQUIRED)
target_include_directories(foundry_editing PUBLIC "${FOUNDRY_SOURCE_DIR}")
target_link_libraries(foundry_editing PUBLIC prkos::level Threads::Threads)
prkos_warnings(foundry_editing)

add_library(foundry_graphics STATIC graphics/graphics.cpp)
target_include_directories(foundry_graphics PUBLIC "${FOUNDRY_SOURCE_DIR}")
target_link_libraries(foundry_graphics PUBLIC prkos::runtime prkos::platform)
prkos_warnings(foundry_graphics)

# The editor workspace and its widgets. A library so that interface tests can drive it.
file(GLOB foundry_editor_sources CONFIGURE_DEPENDS editor/*.cpp ui/*.cpp view/*.cpp)
add_library(foundry_editor STATIC ${foundry_editor_sources})
target_link_libraries(foundry_editor PUBLIC foundry_editing foundry_graphics prkos_imgui)
prkos_warnings(foundry_editor)

file(GLOB foundry_sources CONFIGURE_DEPENDS app/*.cpp labs/*.cpp)
add_executable(foundry ${foundry_sources})
target_link_libraries(foundry PRIVATE foundry_editor)
prkos_warnings(foundry)
prkos_windows_runtime(foundry)

# ---- Foundry-only staged media ----------------------------------------------------------------
set(sprite_shader "${PRKOS_STAGED_ASSETS}/shaders/sprite.spv")
add_custom_command(OUTPUT "${sprite_shader}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${PRKOS_STAGED_ASSETS}/shaders"
    COMMAND "${GLSLANG_VALIDATOR}" --quiet -V "${FOUNDRY_SOURCE_DIR}/shaders/sprite.frag" -o "${sprite_shader}"
    DEPENDS shaders/sprite.frag VERBATIM)
set(ui_font "${PRKOS_STAGED_ASSETS}/fonts/Roboto-Medium.ttf")
set(ui_license "${PRKOS_STAGED_ASSETS}/licenses/Dear-ImGui-MIT.txt")
add_custom_command(OUTPUT "${ui_font}" "${ui_license}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PRKOS_IMGUI_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf" "${ui_font}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PRKOS_IMGUI_SOURCE_DIR}/LICENSE.txt" "${ui_license}"
    VERBATIM)
add_custom_target(foundry_assets ALL DEPENDS "${sprite_shader}" "${ui_font}" "${ui_license}")
add_dependencies(foundry_assets prkos_assets)
add_dependencies(foundry foundry_assets)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
