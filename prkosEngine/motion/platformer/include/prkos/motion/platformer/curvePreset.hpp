/// @file
/// @brief A named shape for one part of an editable two-part curve (the speed curves, the jump curves).
/// @details An editor shows presets as buttons: pressing one replaces the handles of the part being
/// edited, the rising or the falling one.
///
/// @code
///   for (const prkos::platformer::CurvePreset& preset : prkos::platformer::speedCurvePresets()) {
///       if (button(preset.label, preset.title)) { profile.rise = preset.rising; }
///   }
/// @endcode
#pragma once
#include "prkos/math/unitCurve.hpp"

#include <string_view>

namespace prkos::platformer {

/// @brief A preset shape: the handles of a rising part (0 -> 1) and of the matching falling part.
struct CurvePreset {
    std::string_view key;           ///< Stable identifier, for files and tests.
    std::string_view label;         ///< The button's caption.
    std::string_view title;         ///< What the shape means, for a tooltip.
    math::UnitCurveHandles rising;  ///< Handles for a part from (0, 0) to (1, 1).
    math::UnitCurveHandles falling; ///< Handles for a part from (0, 1) to (1, 0).
};

} // namespace prkos::platformer
