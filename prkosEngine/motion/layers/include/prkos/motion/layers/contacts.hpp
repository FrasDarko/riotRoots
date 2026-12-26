/// @file
/// @brief Keeps what stands or holds where it is: the feet on the ground, the feet and the free hand on a
/// wall.
/// @details The generators know where a foot stands and where a hand holds: they walk her over the ground
/// and hang her on the wall. The layers after them turn the trunk, bend it and move it, and the limbs go
/// along. Here the ends of the legs, and on a wall of the free arm, are put back to the generators' places
/// by inverse kinematics; a knee and an elbow never change sides at once. A leg too short for its place
/// raises the heel over the tip of the foot. The hand with the bat never holds anything.
///
/// Coming to the ground or to the wall, a limb goes from where it was drawn to its place in a while; off it
/// again nothing holds it.
///
/// @code
///   layers::Contacts contacts;                                   // one per character
///   contacts.apply(body, rules, {.generated = solved, .state = state, .seconds = dt}, placement, pose);
/// @endcode
#pragma once
#include "prkos/motion/layers/neutralPose.hpp"
#include "prkos/motion/layers/state.hpp"

#include <array>
#include <bitset>
#include <optional>

namespace prkos::layers {

struct ContactRules {
    double takesSeconds = .1; ///< A limb to its place when it comes from somewhere else, at least.
    double heelUpDeg = 60;    ///< How far a heel rises when the leg is too short.
    bool operator==(const ContactRules&) const = default;
};

/// @return Whether the generators have places for her feet in a state.
constexpr bool footHolds(State state) {
    return state == State::Idle || state == State::Run || state == State::Slope || state == State::Wall;
}

class Contacts {
public:
    enum Limb { RightLeg, LeftLeg, FreeArm };
    static constexpr std::size_t limbCount = 3;
    /// @brief How far a limb is to be from where the generators have it.
    struct Shift {
        math::Vec3 cm{};    ///< Of its end, along the world's axes.
        double heelDeg = 0; ///< Of a foot: the heel up over the ball,
        double rollDeg = 0; ///< over its edge,
        double toesDeg = 0; ///< and the toes up.
    };
    struct Moment {
        const biped::Solved& generated;
        State state = State::Idle;
        math::Vec2 box{};
        /// The free arm on a wall, if it is: upper arm, forearm and hand, world.
        const std::array<rig::BoneState, 3>* hand = nullptr;
        std::optional<biped::GroundQuery> ground{}; ///< A foot on its way to its place goes over it.
        std::array<Shift, limbCount> shifts{};
        double weight = 1;
        double seconds = 0;
    };
    void apply(const biped::Body& body, const ContactRules& rules, const Moment& moment, const Placement& at,
               NeutralPose& pose);
    /// @brief Let go of what a state does not hold.
    /// @return The bones that are free from now on.
    std::bitset<biped::boneCount> letGo(State state, bool handHolds);
    /// @return Whether a limb is still on the way to its place.
    bool settles() const;
    /// @brief Forget what was drawn.
    void reset() {
        *this = {};
    }

private:
    struct End { ///< An ankle or a wrist, and what is on it; world.
        math::Vec3 at;
        math::Quat turn;
    };
    using Bones = std::array<math::Quat, 4>; ///< Thigh, shank, foot and toes, or an arm, by their parents.
    struct Held {
        bool on = false;
        double elapsed = 0, duration = 0, left = 0;
        // How far the end was moved from where the pose had it: when it set out, and last.
        math::Vec3 fromCm{}, movedCm{};
        math::Quat fromTurn{}, turned{}, wayTurn{};
        math::Vec3 placeCm{}; ///< The generators' last place, from the box.
    };
    End endOf(Held& held, const Moment& moment, const ContactRules& rules, const End& own, const End& place,
              double unit) const;
    Bones reached(const biped::Body& body, const ContactRules& rules, const Moment& moment, std::size_t limb,
                  const biped::Solved& own, End end, math::Quat toes) const;

    std::array<Held, limbCount> held_{};
    bool seen_ = false; ///< There was a pose before this one.
};

} // namespace prkos::layers
