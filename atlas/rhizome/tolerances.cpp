#include "atlas/rhizome/tolerances.hpp"
#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>

namespace atlas::rhizome {
namespace {
constexpr double H = 1.75;
constexpr std::array all{
    Tolerance{
        "shell", .0095, "m", 2,
        "Exact on flat walls. An arc, as into the rear wall, is drawn in four flat steps: with a radius of "
        ".45 m their middles lie up to 9 mm off it."},
    Tolerance{"formula", .001 * H, "m", 1,
              "The plan: a thousandth of her height, where the surface is known."},
    Tolerance{
        "shell.rib", .0095, "m", 2,
        "Measured: the corners of the triangles a rib is drawn with lie within .9 mm of its description, "
        "their middles up to 9.1 mm inside of it, because they are flat and the rib is not."},
    Tolerance{
        "shell.joint", .013, "m", 2,
        "Measured: as on ribs, but its own mesh is flat between its corners too; these lie within 2.7 mm."},
    Tolerance{
        "shell.corner", .045, "m", 1,
        "Measured: in six corners of the greenhouse where the coves of a floor or a platform, a wall and the "
        "rear wall run into each other, over up to a tenth of a metre, the description lies up to 41 mm off "
        "the cast. Only for lines of so many branches that one gets there, and only for a small share."},
    Tolerance{"outline", .001 * H, "m", 1,
              "The plan: a thousandth of her height, off the edge of an opening."},
    Tolerance{"opening", .001 * H, "m", 1, "The plan: a thousandth of her height, into glass or an opening."},
    Tolerance{"seam", .0007 * H, "m", 2,
              "Measured: up to 1.1 mm in the greenhouse and twelve other windows, where the straight edge of "
              "a joint's triangle meets the "
              "curved end of a rib between two corners they share."},
    Tolerance{"length.flat", .001, "", 1, "The plan: a thousandth of the length on a flat surface."},
    Tolerance{"length.curved", .01, "", 1, "The plan: a hundredth of the length on an arc or a screw."},
    Tolerance{"speed", .01, "", 1, "The plan: a hundredth once nothing is owed."},
    Tolerance{"goal", .03 * H, "m", 1, "The plan: three hundredths of her height over the surface."},
};
} // namespace
std::span<const Tolerance> tolerances() {
    return all;
}
double tolerance(std::string_view name) {
    const auto found = std::ranges::find(all, name, &Tolerance::name);
    if (found == all.end()) {
        throw std::invalid_argument("there is no tolerance " + std::string(name));
    }
    return found->value;
}
} // namespace atlas::rhizome
