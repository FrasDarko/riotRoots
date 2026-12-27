/// @file
/// @brief A round body that flies straight and comes back from whatever it meets, a counted number of times.
/// @details `ricochet` moves it one step, however fast it is: its way is swept, so that it passes no wall,
/// and after a bounce it flies on for the rest of the step. No gravity and no drag.
///
/// A bounce is a mirror's. What it is mirrored by is the way the surface runs over `evens` radii to either
/// side of the contact, not the cell or the bump that was touched: a rough wall that looks straight throws it
/// back as a straight one does. Where hardly any of its speed goes into the surface it slides past, which is
/// no bounce. The same place and velocity give the same way: no clock, no randomness.
///
/// @code
///   using namespace prkos::schrodinger;
///   RicochetRules rules{.radius = 3, .keeps = .95};
///   Flyer ball{.position = {100, 80}, .velocity = {500, -300}, .bouncesLeft = 6};
///   std::vector<Leg> legs;                                    // kept: it reuses its memory
///   if (ricochet(level, rules, ball, 1. / 120, legs) == FlightEnd::Met) { burst(ball.position); }
///   for (const Leg& leg : legs) { if (leg.bounced) { spark(leg.start); } }
/// @endcode
#pragma once
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/vector.hpp"

#include <optional>
#include <vector>

namespace prkos::schrodinger {

/// @brief How a body in straight flight comes back from a level.
struct RicochetRules {
    double radius = 1;
    double keeps = .95;  ///< Share of its speed that a bounce leaves it.
    double grazes = .05; ///< Where less than this share of its speed goes into a surface, it slides past.
    double evens = 3;    ///< A surface runs as it does over so many radii to either side of the contact.
    int mostInStep = 3;  ///< Bounces in one step; after the last it waits for the next step.
};

/// @brief The body.
struct Flyer {
    math::Vec2 position{}, velocity{};
    int bouncesLeft = 0;
};

/// @brief A straight piece of a step's way.
struct Leg {
    double from = 0, to = 0; ///< Seconds in the step.
    math::Vec2 start{}, velocity{};
    int bouncesLeft = 0;
    bool bounced = false; ///< It began with a bounce, at `start`.
    math::Vec2 at(double seconds) const {
        return start + velocity * (seconds - from);
    }
};

enum class FlightEnd {
    None, ///< It flies on.
    Met,  ///< It met the level with no bounce left, or has no way out of it: it is where that was.
};

/// @brief One step. @param legs Replaced by the step's way.
FlightEnd ricochet(collision::SolidQuery solid, const RicochetRules& rules, Flyer& body, double seconds,
                   std::vector<Leg>& legs);

/// @return The way out of the level, of length 1, as the surface runs over `over` to either side of a point
/// on it; what lies across it there, as the other wall of a corner, does not count.
/// @param guess The way out, roughly (within 20 degrees or so).
math::Vec2 facing(collision::SolidQuery solid, math::Vec2 surface, math::Vec2 guess, double over);

/// @return The nearest place found beside `centre` where a disc touches nothing, no farther than `most`.
std::optional<math::Vec2> freePlace(collision::SolidQuery solid, math::Vec2 centre, double radius,
                                    double most);

} // namespace prkos::schrodinger
