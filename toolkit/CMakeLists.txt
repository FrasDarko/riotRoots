# Toolkit: what the desktop tools (Foundry, Puppetworks) share on top of the engine.
#
#   include/toolkit/   public headers, included as "toolkit/<name>.hpp"
#   src/               their implementations
#   tests/             unit tests of the head-less part (toolkit.*)
#
# Two libraries:
#   prkos_toolkit_core  head-less: graph descriptions, value/pixel mapping, hit-testing, slider rules
#                       (graph.hpp, params.hpp). A tool's head-less core may link this one only.
#   prkos_toolkit       the Dear ImGui side: the interface's lifetime (uiContext.hpp), the numeric
#                       input, the graph editor and the parameter panel. Stages the interface font and
#                       Dear ImGui's licence into the asset folder.
include(PrkosImgui)
prkos_provide_imgui()

add_library(prkos_toolkit_core STATIC src/graph.cpp src/params.cpp)
add_library(prkos::toolkit_core ALIAS prkos_toolkit_core)
target_include_directories(prkos_toolkit_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(prkos_toolkit_core PUBLIC prkos::math)
prkos_warnings(prkos_toolkit_core)

add_library(prkos_toolkit STATIC src/fileDialog.cpp src/grassPlan.cpp src/uiContext.cpp src/graphEditor.cpp src/paramPanel.cpp)
add_library(prkos::toolkit ALIAS prkos_toolkit)
target_link_libraries(prkos_toolkit PUBLIC prkos_toolkit_core prkos_imgui prkos::platform prkos::vegetation)
prkos_warnings(prkos_toolkit)

# ---- Staged media of every tool's interface ------------------------------------------------------
set(ui_font "${PRKOS_STAGED_ASSETS}/fonts/Roboto-Medium.ttf")
set(ui_license "${PRKOS_STAGED_ASSETS}/licenses/Dear-ImGui-MIT.txt")
add_custom_command(OUTPUT "${ui_font}" "${ui_license}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PRKOS_IMGUI_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf" "${ui_font}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PRKOS_IMGUI_SOURCE_DIR}/LICENSE.txt" "${ui_license}"
    VERBATIM)
add_custom_target(prkos_toolkit_assets ALL DEPENDS "${ui_font}" "${ui_license}")
add_dependencies(prkos_toolkit_assets prkos_assets)
add_dependencies(prkos_toolkit prkos_toolkit_assets)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
