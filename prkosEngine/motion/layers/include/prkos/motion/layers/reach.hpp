/// @file
/// @brief Puts the bat arm and the bat where a strike has them: the arm follows the bat, the torso helps.
/// @details The arm goes the ways it is given from the shoulder. At the contact it is another matter: there
/// the bat has its place whatever the body does, upside down too. The nearer the contact (`firm`), the more
/// the arm starts from the `hub`, a point fixed to the box, instead of the shoulder. What the shoulder is
/// then too far from the bat - or too near, for a straight arm - the torso makes up by bending and turning,
/// then the whole body by moving a little, and last the arm's joints by going apart. The elbow keeps its side
/// while the arm is almost straight.
///
/// How the body will bend at the contact is known before it is there (`plan`), so that it bends that way
/// from the start of the strike on, and only then has to be all the way.
///
/// All of it is in the neutral frame: what is given in the world is turned into it first (`intoNeutral`).
///
/// @code
///   layers::Reach reach;                                        // one per character: it knows the elbow
///   reach.plan(body, rules, atTheContact, pose, true);          // on every step until the contact
///   reach.apply(body, rules, {.upperArm = up, .forearm = fore, .bat = way, .hubCm = hub, .firm = .4,
///                             .leans = .5}, pose);
/// @endcode
#pragma once
#include "prkos/motion/layers/neutralPose.hpp"

namespace prkos::layers {

/// @brief From the wrist to the bat, along the forearm.
inline constexpr double handCm = 7.5;

struct ReachRules {
    double hubUpCm = 107; ///< The hub over the box's bottom,
    double hubSideCm = 0; ///< and to the side of the bat arm.
    double bendForwardDeg = 80, bendBackDeg = 50;
    double twistDeg = 50;
    double shiftCm = 25;   ///< How far the body may move against its box.
    double stretch = 1.18; ///< Of the arm.
    bool operator==(const ReachRules&) const = default;
};

/// @brief Where the arm and the bat are to be, in the neutral frame.
struct Grasp {
    math::Vec3 upperArm, forearm, bat; ///< Unit vectors.
    math::Vec3 hubCm{};                ///< Where the shoulder would be at the contact.
    double firm = 0;                   ///< 0 from her own shoulder, 1 from the hub.
    double leans = 0;                  ///< How much of what was planned for the contact, 0..1,
    double rests = 0;                  ///< and of what was left when it was let go.
    bool legsFree = true;              ///< The hips turn with the torso.
    double turnDeg = 0;                ///< Of the frame against the plane of play: she bends in the plane.
    double shoulderDeg = 0;            ///< The bat's shoulder drawn forward, or back.
};

/// @brief How the body leans for a strike, in the neutral frame.
struct Lean {
    math::Vec3 bend{};  ///< Forward about the axis, rad.
    double twist = 0;   ///< The bat's shoulder turned forward, rad.
    math::Vec3 shift{}; ///< The body moved, cm.
};

class Reach {
public:
    /// @brief How the body will bend for a contact. @param contact As it will be there.
    /// @param afresh Forward or back, whichever is less; else it stays near what was planned last.
    void plan(const biped::Body& body, const ReachRules& rules, const Grasp& contact, const NeutralPose& pose,
              bool afresh);
    void apply(const biped::Body& body, const ReachRules& rules, const Grasp& grasp, NeutralPose& pose);
    /// @brief The contact is no longer meant: what the body leans by now only fades.
    void letGo() {
        rest_ = lean_;
        plan_ = {};
    }

private:
    Lean plan_, lean_, rest_;        ///< At the contact, as drawn last, and when it was let go.
    math::Vec3 elbow_{-.5, -.8, .3}; ///< The side the elbow was on last.
};

} // namespace prkos::layers
