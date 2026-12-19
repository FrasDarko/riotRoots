/// @file
/// @brief The edits of the inspector's Rock look section: the style of the rock, its parameters, palette and
/// colours.
/// @details Each function changes a prkos::TerrainLook and keeps it valid. The editor applies them to a draft
/// of the terrain and commits the draft as one undo step. What an edit costs follows from the look alone:
/// rebuildsRock() tells an edit that changes the openings, which generates every piece of the terrain again,
/// from one that only paints the rock, which generates none.
///
/// @code
///   prkos::TerrainBrief brief = *session.document().terrain;
///   foundry::setRockStyle(brief.look, foundry::RockStyle::Ochre);      // a level from before OchreV1
///   foundry::setLookPalette(brief.look, "slate");
///   foundry::setLookParameter(brief.look, prkos::terrainLookControls[0], 0.8);
///   session.setTerrain(brief);                                         // one undo step
/// @endcode
#pragma once
#include "prkos/level/levelTerrain.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace foundry {
/// @return `value` on the lattice of a control (prkos::TerrainControl or prkos::LookControl) and within its
/// range. Free of the last digits binary fractions add, so a slider moved back to a default gives the
/// default, and a level file reads 0.35 and not 0.35000000000000003.
template <class Control> double snapToControl(const Control& control, double value) {
    const double steps = std::round((value - control.minimum) / control.step);
    const double snapped = std::round((control.minimum + steps * control.step) * 1e6) / 1e6;
    return std::clamp(snapped, control.minimum, control.maximum);
}

/// @brief Which visual procedure builds and paints the rock (prkos::terrain::VisualParamsV2::visualVersion).
enum class RockStyle { Legacy, Ochre };
/// @return The style of a look.
RockStyle rockStyle(const prkos::TerrainLook& look);
/// @brief Give the rock a style: OchreV1 as a new level has it, with every parameter at its default, or
/// Legacy, which has no parameters and drops those of OchreV1. Choosing the style it has changes nothing.
void setRockStyle(prkos::TerrainLook& look, RockStyle style);

/// @return The default of a parameter of the OchreV1 look.
double lookDefault(const prkos::LookControl& control);
/// @brief Set a parameter of the OchreV1 look, snapped to the control's step and range.
void setLookParameter(prkos::TerrainLook& look, const prkos::LookControl& control, double value);

/// @brief Choose a colour preset by its name in prkos::terrain::PALETTES. The designer's own colours of
/// single roles stay.
/// @throws std::invalid_argument for a name that is not there.
void setLookPalette(prkos::TerrainLook& look, std::string_view name);
/// @brief Give a role of the palette a colour of the designer's; the preset's own colour takes it back.
void setLookColour(prkos::TerrainLook& look, prkos::terrain::PaletteRole role, prkos::terrain::Rgb8 colour);
/// @brief Give a role the colour of the preset again.
void resetLookColour(prkos::TerrainLook& look, prkos::terrain::PaletteRole role);

/// @return Whether going from one look to the other generates rock again; otherwise it is only painted.
bool rebuildsRock(const prkos::TerrainLook& from, const prkos::TerrainLook& to);
} // namespace foundry
