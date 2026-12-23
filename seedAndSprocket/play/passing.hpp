/// @file
/// @brief Body travel and two alternating footfalls for passing another character in depth.
/// @details All displacements are in metres. Only the skins leave the plane of play.
///
/// @code
///   depth.passing = overlapping;
///   depth.step(driven, fixedStepSeconds);
///   instance.depthM += depth.drawn(alpha);
///   const auto leading = depth.foot(0, alpha);
/// @endcode
#pragma once

#include "prkos/math/easing.hpp"

#include <array>
#include <cstddef>

namespace seedAndSprocket::play {

/// @brief Positive depth is away from the viewer. Feet are anchored in the same frame
/// as the body so the planted foot can stay put while the hips move over it.
class PassingDepth {
public:
    static constexpr double hopMetres = .94;
    struct Foot {
        double depth = 0;
        double lift = 0;
    };
    bool passing = false; ///< Any overlapping partner this tick. Consumed by step().
    void step(bool driven, double seconds, bool reversed = false);
    double drawn(double alpha) const {
        return prkos::math::lerp(previous_.body, current_.body, alpha);
    }
    Foot foot(std::size_t group, double alpha) const;
    bool stepping() const {
        return previous_.moving || current_.moving;
    }

private:
    struct Stance {
        double body = 0;
        std::array<Foot, 2> feet{};
        bool moving = false;
    };
    Stance previous_, current_, from_;
    double target_ = 0;
    double elapsed_ = 0, duration_ = 0;
    std::size_t lead_ = 0;
};
} // namespace seedAndSprocket::play
