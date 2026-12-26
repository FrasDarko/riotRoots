/// @file
/// @brief The way a strike's barrel takes between two moments, to find what of the seeds it meets.
/// @details The strike's plan (`prkos::biped::swingPlanBat`) says where the barrel is at a time of the
/// strike. Between two drawn frames it can turn by 60 degrees and more, so the way is cut into pieces no
/// longer than a fixed step, each swept straight (`prkos::strike`). Only pieces of the hitting part count.
///
/// Units: game units (4 cm, y down), seconds.
///
/// @code
///   const BarrelSweep sweep(rig, swing, state.strike, lastFrame, thisFrame, projection);
///   if (const auto at = sweep.meets(seedBefore, seedNow, radius)) { /* at: the seed's centre at the hit */ }
/// @endcode
#pragma once
#include "prkos/math/oblique.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/swing.hpp"

#include <array>
#include <optional>

namespace seedAndSprocket::play {

/// @brief A moment of a strike.
struct BarrelMoment {
    double seconds = 0; ///< Into the strike.
    prkos::biped::SwingFrame frame{};
};

class BarrelSweep {
public:
    /// @param from,to Of the same strike, `to` not earlier.
    BarrelSweep(const prkos::biped::Body& rig, const prkos::biped::SwingTuning& swing,
                const prkos::biped::StrikePlan& plan, const BarrelMoment& from, const BarrelMoment& to,
                const prkos::math::ObliqueProjection& projection);

    /// @brief The first meeting with a disc that goes straight from `start` to `end` in the same time.
    /// @return The disc's centre then.
    std::optional<prkos::math::Vec2> meets(prkos::math::Vec2 start, prkos::math::Vec2 end,
                                           double radius) const;

private:
    static constexpr int most = 16;
    std::array<prkos::biped::SwingBatPlan, most + 1> bats_{};
    int pieces_ = 0;
    prkos::math::ObliqueProjection projection_;
};

} // namespace seedAndSprocket::play
