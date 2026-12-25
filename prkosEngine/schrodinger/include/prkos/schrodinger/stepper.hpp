/// @file
/// @brief Moves round bodies one step in time and says what each of them met first: the level or another
/// body.
/// @details `Stepper::step` lets the bodies fall and fly and stops each at its first contact in that step,
/// however fast it is. It changes no velocity at a contact: what one means is the caller's rule, most often
/// written with the laws in impact.hpp. The body flies on from there in the next step.
///
/// The same bodies in the same order give the same contacts. Every body that looks for contacts
/// (`Body::seeks`) is compared with every other one: made for some hundred bodies of which a few fly.
///
/// @code
///   using namespace prkos::schrodinger;
///   Stepper stepper;                                              // kept: it reuses its memory
///   std::vector<Body> bodies{{.position = {0, 0}, .velocity = {900, 0}, .acceleration = {0, 245}},
///                            {.position = {5, 0}, .seeks = false}};       // waits to be hit
///   for (const Contact& c : stepper.step(bodies, 1. / 120, level)) {
///       Body& a = bodies[c.body];
///       if (c.withLevel()) {
///           a.velocity = bounced(a.velocity, c.normal, .55);
///       } else {
///           Body& b = bodies[std::size_t(c.other)];
///           const Impact after = impact({a.velocity, a.mass}, {b.velocity, b.mass}, c.normal);
///           a.velocity = after.first;
///           b.velocity = after.second;
///       }
///   }
/// @endcode
#pragma once
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/vector.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace prkos::schrodinger {

/// @brief A round body. Units are the caller's: a length, seconds, and any unit of mass.
struct Body {
    math::Vec2 position{}, velocity{};
    math::Vec2 acceleration{}; ///< Gravity and the like, for the whole step.
    double radius = 1;
    double mass = 1; ///< Not used by the step: for the caller's `impact`.
    /// It looks for what it meets. One that does not is only met by those that do, and passes the level.
    bool seeks = true;
};

/// @brief The first thing a body met in a step.
struct Contact {
    std::size_t body = 0; ///< Its index; it looks for contacts.
    int other = -1;       ///< The index of the body it met, or -1: the level.
    double share = 0;     ///< When: how much of the step had gone, 0 to 1.
    /// Towards `body`, away from what it met, of length 1. Zero when it is stuck in the level.
    math::Vec2 normal{};
    bool withLevel() const {
        return other < 0;
    }
};

class Stepper {
public:
    /// @param longestStep See `sweepDisc`: no longer than the level's finest detail.
    explicit Stepper(double longestStep = .5) : longestStep_(longestStep) {}
    /// @brief Move every body by one step; those in a contact only as far as that.
    /// @return The contacts in the order of time, each body in one at most; valid until the next call.
    /// @note A third body that comes to a place where two have just met finds them in the next step.
    std::span<const Contact> step(std::span<Body> bodies, double seconds, collision::SolidQuery solid);

private:
    double longestStep_;
    std::vector<Contact> contacts_;
    std::vector<char> stopped_; ///< By body.
};

} // namespace prkos::schrodinger
