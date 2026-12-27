/// @file
/// @brief The hair goes after the body: a crest that bends against the speed of the head as it is drawn.
/// @details A copy of the head's speed runs a little behind it. Where the head is faster than its copy the
/// crest is left behind, and a loose spring takes it there. The head's own way through the world counts, so
/// a turn over sweeps the hair out just as a start or a landing does.
///
/// @code
///   layers::Hair hair;                                                        // one per character
///   double bendDeg = hair.follow(rules, headInMetres, headsForward, seconds); // every drawn frame
/// @endcode
#pragma once
#include "prkos/math/spring.hpp"
#include "prkos/math/vector.hpp"

#include <optional>

namespace prkos::layers {

struct HairRules {
    double lagSeconds = .12;
    double degPerSpeed = 5; ///< Degrees of bend for each metre a second the head is ahead of its copy.
    double mostDeg = 20;
    double hertz = 3, damping = .35; ///< The spring: under 1 it swings on.
    bool operator==(const HairRules&) const = default;
};

class Hair {
public:
    /// @param head In metres. @param forward The way the face points, unit.
    /// @return How far the crest is swept back, degrees.
    double follow(const HairRules& rules, math::Vec3 head, math::Vec3 forward, double seconds);

private:
    std::optional<math::Vec3> last_;
    math::Vec3 behind_{}; ///< The copy of the speed, m/s.
    math::Spring bend_;
};

} // namespace prkos::layers
