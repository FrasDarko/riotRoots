/// @file
/// @brief Keeps what stands or holds where it is: the feet on the ground, the feet and the free hand on a
/// wall, both hands on steep ground.
/// @details The generators know where a foot stands and where a hand holds: they walk her over the ground
/// and hang her on the wall. The layers after them turn the trunk, bend it and move it, and the limbs go
/// along. Here the ends of the legs, on a wall of the free arm and on steep ground of both arms, are put back
/// to the generators' places by inverse kinematics; a knee and an elbow never change sides at once. A leg too
/// short for its place raises the heel over the tip of the foot. The hand with the bat holds only on steep
/// ground, where it leans on the bat's knob, and not in a strike.
///
/// Coming to the ground, a limb's end goes from where it was drawn to its place in a while; coming to a wall,
/// where she may still be turned over, each of its joints does, so that no knee changes sides. Off it again
/// nothing holds it. WHAT STANDS DOES NOT SLIDE: once a foot that stands touches the ground it stays
/// where it is, a little beside its place if need be, and goes to its place with the next step. Farther from
/// it than `staysCm` it steps there, over the ground. A foot that stands is on the ground, and a flat one
/// lies along it, however the generators have it.
///
/// @code
///   layers::Contacts contacts;                                   // one per character
///   contacts.apply(body, rules, {.generated = solved, .state = state, .seconds = dt}, placement, pose);
/// @endcode
#pragma once
#include "prkos/motion/animator/bipedAnimator.hpp"
#include "prkos/motion/layers/neutralPose.hpp"
#include "prkos/motion/layers/state.hpp"

#include <array>
#include <bitset>
#include <optional>

namespace prkos::layers {

struct ContactRules {
    double takesSeconds = .1; ///< A limb to its place when it comes from somewhere else, at least.
    double wallSeconds = .2;  ///< To a wall, where the whole limb may have to go round.
    double heelUpDeg = 60;    ///< How far a heel rises when the leg is too short.
    double staysCm = 6;       ///< What stands this near its place, or nearer, stays there,
    double dragsCm = 16; ///< and does not go along with a place that slides: this far from it it steps there.
    double stepsCm = 6;  ///< How high it goes, at most, on a step to its place from farther away,
    double stepSeconds = .2;  ///< and how long that takes when she stands at ease,
    double easeSeconds = .3;  ///< which is so long after a foot came down.
    double mostChange = 1500; ///< m/s in a second: how suddenly a foot swings at most.
    bool operator==(const ContactRules&) const = default;
};

/// @return Whether the generators have places for her feet in a state.
constexpr bool footHolds(State state) {
    return state == State::Idle || state == State::Run || state == State::Slope || state == State::Wall;
}

class Contacts {
public:
    enum Limb { RightLeg, LeftLeg, FreeArm, BatArm };
    static constexpr std::size_t limbCount = 4;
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
        const animator::Frame::Support& support;    ///< What stands and holds in it.
        bool strikes = false;                       ///< The bat's arm is not free to hold.
        std::optional<biped::GroundQuery> ground{}; ///< A foot on its way to its place goes over it.
        std::array<Shift, limbCount> shifts{};
        double weight = 1;
        double seconds = 0;
    };
    /// @brief Find where her feet are to be in this moment; before `apply` and `ankleAt`.
    void place(const biped::Body& body, const Moment& moment);
    /// @return Where an ankle is to be, world, while the feet are held (`footHolds`).
    math::Vec3 ankleAt(const biped::Body& body, biped::Side side) const;
    void apply(const biped::Body& body, const ContactRules& rules, const Moment& moment, const Placement& at,
               NeutralPose& pose);
    /// @brief Let go of what a state does not hold.
    /// @return The bones that are free from now on.
    std::bitset<biped::boneCount> letGo(State state, const animator::Frame::Support& support, bool strikes);
    /// @return Whether a limb is still on the way to its place.
    bool settles() const;
    /// @brief Forget what was drawn.
    void reset() {
        *this = {};
    }

private:
    struct End { ///< The ball of a foot or a wrist, and the turn of the foot or hand; world.
        math::Vec3 at;
        math::Quat turn;
    };
    using Bones = std::array<math::Quat, 4>; ///< Thigh, shank, foot and toes, or an arm, by their parents.
    struct Held {
        bool on = false;
        double elapsed = 0, duration = 0, left = 0, setCm = 0; ///< On the way; how far it was from its place.
        double taken = 0; ///< How far knee and toes went over to the held foot, 0..1; never lost at once.
        // How far the end was moved from where the pose had it: when it set out, and last.
        math::Vec3 fromCm{}, movedCm{};
        math::Quat fromTurn{}, turned{}, wayTurn{};
        math::Vec3 placeCm{}, speedCm{};  ///< The generators' last place, from the box, and its speed.
        bool stands = false;              ///< Stays on the ground
        math::Vec3 besideCm{};            ///< this far from its place, or did; which it makes good
        double sinceStood = 0;            ///< from the moment it goes again. (Seconds since either.)
        math::Vec3 place{};               ///< The generators' last place, world.
        math::Vec3 endCm{}, endSpeedCm{}; ///< Where it was last, from the box, and its speed,
        bool goesOn = false;              ///< which it had already before.
        double liftCm = 0;                ///< A foot on a step to its place: over the ground.
        bool byJoints = false;            ///< On the way to a wall: its joints go there, not its end;
        Bones ways{};                     ///< the turns they have to make, and which way round.
        bool joins() const {
            return on && byJoints && left > 0;
        }
    };
    End endOf(std::size_t limb, const Moment& moment, const ContactRules& rules, const biped::Body& body,
              const End& own, const End& place, const math::Quat& toes);
    math::Vec3 standing(std::size_t limb, const Moment& moment, const ContactRules& rules,
                        const biped::Body& body, const End& place, const End& end, const math::Quat& toes,
                        math::Vec3 slidCm);
    Bones reached(const biped::Body& body, const ContactRules& rules, const Moment& moment, std::size_t limb,
                  const biped::Solved& own, End end, math::Quat toes) const;

    struct Foot { ///< A foot where it is to be.
        End end{};
        math::Quat toes{};   ///< Against the foot.
        double grounded = 0; ///< 0..1: put on the ground itself, as one that stands is.
        /// Heel, ball and tip, world, while it stands, and how far it slid since the last moment, cm.
        std::optional<std::array<math::Vec3, 3>> sole{};
        math::Vec3 slidCm{};
    };
    std::array<Foot, 2> feet_{}; ///< By side.
    std::array<Held, limbCount> held_{};
    bool seen_ = false; ///< There was a pose before this one.
};

} // namespace prkos::layers
