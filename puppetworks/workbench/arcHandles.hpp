/// @file
/// @brief An arc of the bat as something to see and to take hold of: the ways of the hand and of the bat's
/// tip in the world, and at each key the arm and the bat as three handles.
/// @details The numbers are the animation's own (`prkos::layers::arcAt`); nothing is computed another way
/// here. A handle turns one angle of its key, the way round that is nearer to what it was: an arc may go on
/// past a whole turn.
///
/// @code
///   const ArcHandles arc = arcHandles(body, animation, prkos::layers::Aim::Flat, /*side=*/1, boxMetres);
///   // the mouse takes the bat's tip of the contact to `at` (metres, in the arc's plane):
///   dragHandle(animation, arc, {.key = 2, .part = ArcPart::Bat}, at);
/// @endcode
#pragma once
#include "prkos/motion/layers/animation.hpp"

#include <array>
#include <optional>
#include <vector>

namespace puppetworks {

enum class ArcPart { UpperArm, Forearm, Bat };

struct ArcHandles {
    /// The point the arm starts from at the contact, the elbow, the hand and the bat's tip; metres, world.
    using Arm = std::array<prkos::math::Vec3, 4>;
    prkos::layers::Aim aim{};
    int side = 1;
    std::array<Arm, std::tuple_size_v<prkos::layers::BatArc>> keys{};
    std::vector<prkos::math::Vec3> hand, tip; ///< Every millisecond from the first key to the last.

    /// @return The arm at a time from the contact, seconds.
    Arm at(double seconds) const;

    std::array<double, 3> lengthsM{}; ///< Upper arm, forearm with the hand, bat past the hand.
    prkos::layers::BatArc arc{};
};

/// @param boxM The middle of the bottom of her box, metres.
ArcHandles arcHandles(const prkos::biped::Body& body, const prkos::layers::Animation& animation,
                      prkos::layers::Aim aim, int side, prkos::math::Vec2 boxM);

struct ArcHandle {
    std::size_t key = 0;
    ArcPart part = ArcPart::Bat;
    bool operator==(const ArcHandle&) const = default;
};
/// @return Where a handle is.
prkos::math::Vec3 placeOf(const ArcHandles& arc, ArcHandle handle);
/// @brief Turn the handle's angle toward a point.
void dragHandle(prkos::layers::Animation& animation, const ArcHandles& arc, ArcHandle handle,
                prkos::math::Vec2 toM);

} // namespace puppetworks
