/// @file
/// @brief The Nursery workspace. Call workbench.draw(studio, garden, title) once per frame.
#pragma once
#include "view/garden.hpp"
#include "view/grassEditor.hpp"
#include <imgui.h>

namespace nursery {
struct Workbench {
    std::string backend, notice;
    std::filesystem::path source, examples;
    int tab = 0;
    GrassEditor grass;
    bool initial = true;
    void draw(Studio& studio, Garden& garden, ImFont* title);

private:
    char path[1024]{};
    int operation = 0;
    bool overwrite = false;
    void files(Studio& studio, Meadow& meadow, Parts& parts);
};
} // namespace nursery
