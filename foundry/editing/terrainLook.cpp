#include "editing/terrainLook.hpp"

#include <stdexcept>
#include <string>

namespace foundry {
using prkos::TerrainLook;
using prkos::terrain::PaletteRole;

RockStyle rockStyle(const TerrainLook& look) {
    return look.isOchre() ? RockStyle::Ochre : RockStyle::Legacy;
}
void setRockStyle(TerrainLook& look, RockStyle style) {
    if (style != rockStyle(look)) {
        look = style == RockStyle::Ochre ? TerrainLook::ochre() : TerrainLook{};
    }
}

double lookDefault(const prkos::LookControl& control) {
    return prkos::terrain::VisualParamsV2{}.*control.field;
}
void setLookParameter(TerrainLook& look, const prkos::LookControl& control, double value) {
    look.params.*control.field = snapToControl(control, value);
}

void setLookPalette(TerrainLook& look, std::string_view name) {
    const auto index = prkos::terrain::paletteIndex(name);
    if (!index) {
        throw std::invalid_argument("unknown rock palette '" + std::string(name) + "'");
    }
    look.params.paletteId = *index;
}
void setLookColour(TerrainLook& look, PaletteRole role, prkos::terrain::Rgb8 colour) {
    resetLookColour(look, role);
    if (look.colour(role) != colour) {
        look.colours[static_cast<std::size_t>(role)] = colour;
    }
}
void resetLookColour(TerrainLook& look, PaletteRole role) {
    look.colours[static_cast<std::size_t>(role)].reset();
}

bool rebuildsRock(const TerrainLook& from, const TerrainLook& to) {
    return from.forBuild() != to.forBuild();
}
} // namespace foundry
