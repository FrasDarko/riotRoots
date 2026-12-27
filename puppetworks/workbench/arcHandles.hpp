/// @file
/// @brief An arc of the bat as something to see and to take hold of: the ways of the hand and of the bat's
/// tip in the world, and at each key the arm and the bat as three handles.
/// @details The numbers are the animation's own (`prkos::layers::arcAt`); nothing is computed another way
/// here. A handle turns one angle of its key, the way round that is nearer to what it was: an arc may go on
/// past a whole turn.
///
/// @code
///   const ArcHandles arc = arcHandles(body, animation, prkos::layers::Aim::Flat, /*side=*/1, boxMetres);
///   // the mouse takes the bat's tip of the contact to `at`, a place in the picture:
///   dragHandle(animation, arc, {.key = 2, .part = ArcPart::Bat}, at, picture);
/// @endcode
#pragma once
#include "prkos/motion/biped/functionRef.hpp"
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
    int side = 1, batSide = -1;
    std::array<Arm, std::tuple_size_v<prkos::layers::BatArc>> keys{};
    std::vector<prkos::math::Vec3> hand, tip; ///< Every millisecond from the first key to the last.

    /// @return The arm with these angles.
    Arm with(const prkos::layers::ArcAngles& angles) const;

    std::array<double, 3> lengthsM{}; ///< Upper arm, forearm with the hand, bat past the hand.
    prkos::layers::BatArcs arcs;
    const prkos::layers::BatArc& arc() const {
        return arcs[aim];
    }
};

/// @param boxM The middle of the bottom of her box, metres.
/// @param batSide Where the bat's side of her body is: -1 the viewer's, +1 away from it.
ArcHandles arcHandles(const prkos::biped::Body& body, const prkos::layers::Animation& animation,
                      prkos::layers::Aim aim, int side, int batSide, prkos::math::Vec2 boxM);

struct ArcHandle {
    std::size_t key = 0;
    ArcPart part = ArcPart::Bat;
    bool operator==(const ArcHandle&) const = default;
};
/// @return Where a handle is.
prkos::math::Vec3 placeOf(const ArcHandles& arc, ArcHandle handle);
/// @brief Turn the handle's angle so that it is drawn nearest to a point.
/// @param picture Where a place in the world is drawn.
void dragHandle(prkos::layers::Animation& animation, const ArcHandles& arc, ArcHandle handle,
                prkos::math::Vec2 to,
                prkos::biped::FunctionRef<prkos::math::Vec2(prkos::math::Vec3)> picture);

} // namespace puppetworks
