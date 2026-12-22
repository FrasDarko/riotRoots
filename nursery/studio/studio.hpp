/// @file
/// @brief Editable flower and the four local habitat experiments, independent of the window.
/// @code
///   nursery::Studio studio;
///   studio.open("flower.plant.json");
///   studio.wall = .21;
///   studio.rebuild();
/// @endcode
#pragma once
#include "prkos/procgen/vegetation/plant.hpp"

namespace nursery {
namespace veg = prkos::vegetation;
/// @brief Each specimen owns its snapshot. The renderer tracks revision for mesh uploads.
struct Specimen {
    veg::Species species;
    veg::Habitat habitat;
    veg::Selection selection;
    veg::Mesh mesh, reduced;
};
enum class Mode { Habitats, Forms, Seeds };
struct Studio {
    veg::Species species;
    std::array<Specimen, 4> plants;
    std::uint64_t revision = 0;
    int selected = 0;
    Mode mode = Mode::Habitats;
    bool locked = true;
    double wall = .14, platform = .30, ceiling = .94, width = .41, depth = 0, light = .75, gradient = 0,
           moisture = .60;
    bool support = true, allowed = true, reserved = false;
    veg::Frame frame;
    bool paused = false;
    double duration = 2.5;
    void open(const std::filesystem::path& path);
    void rebuild();
    void recolour();
    void advance(double seconds);
    void exportSelected(const std::filesystem::path& path) const;
};
inline constexpr const char* habitats[] = {"Open ground", "Wall", "Platform", "Alcove"};
} // namespace nursery
