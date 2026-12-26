/// @file
/// @brief The bat on its way through the world, and the arm that follows it.
/// @details Up to the contact the ways of the arm and of the bat are the arc's (batArc.hpp), whatever way up
/// she is; at the contact the bat is at its place against the box as well (reach.hpp). After it the arm goes
/// over to her own body (`carry`): the rest of the arc is turned with her, the way round and on the side on
/// which the arm passes in front of her and not behind her back. Before and after a strike they are the
/// pose's own. Every change between the two - a strike begins, its aim changes, it ends - starts from the
/// ways last drawn, in the world, and what they differ by fades. Where the bat would go into the ground it is
/// turned aside, out of the plane of play; it keeps its length.
///
/// @code
///   layers::BatLayer bat;                                     // one per character
///   bat.apply(body, animation.arcs, animation.strike, moment, pose);      // the last to turn the bat arm
/// @endcode
#pragma once
#include "prkos/motion/layers/batArc.hpp"
#include "prkos/motion/layers/neutralPose.hpp"
#include "prkos/motion/layers/reach.hpp"
#include "prkos/motion/layers/transition.hpp"

#include <optional>

namespace prkos::layers {

/// @brief A strike, as the controller has it.
struct Strike {
    int number = 0;     ///< Which one it is: a new one starts anew.
    double seconds = 0; ///< From its contact: before it negative.
    Aim aim = Aim::Flat;
    int side = 1; ///< +1 she strikes to the level's right, -1 to its left.
};

struct StrikeRules {
    ReachRules reach;
    double enter = .06; ///< Into the arc: over before the contact.
    double leave = .18; ///< Out of it, longer when it is far.
    /// How long before and after the contact the bat goes to and from its place against the box.
    double firmBefore = .05, firmAfter = .05;
    double bodyInto = .045; ///< How long the body takes to bend for the contact,
    double bodyBack = .14;  ///< and back from it.
    /// How long after the contact the arc, until then the world's, is all the way her body's.
    double carry = .12;
    bool operator==(const StrikeRules&) const = default;
};

class BatLayer {
public:
    struct Moment {
        Placement at{};   ///< Where the pose is put.
        math::Vec2 box{}; ///< The box itself: the contact goes by it, not by where she is drawn.
        std::optional<Strike> strike{};
        double spinDegPerSecond = 0;
        int batSide = -1;       ///< Where the bat's side of her body is: -1 the viewer's, +1 away from it.
        double turnDeg = 0;     ///< Of her body against the plane of play, as `Turn::bodyDeg`.
        double shoulderDeg = 0; ///< The bat's shoulder drawn forward, or back.
        bool legsFree = true;
        std::optional<biped::GroundQuery> ground{};
        double weight = 1;
        double seconds = 0; ///< Since the last moment.
    };
    void apply(const biped::Body& body, const BatArcs& arcs, const StrikeRules& rules, const Moment& moment,
               NeutralPose& pose);
    /// @return The last pose as this layer left it, if there is one: the next change goes on from it.
    std::optional<NeutralPose>& lastPose() {
        return drawn_;
    }
    void reset() {
        *this = {};
    }

private:
    using Ways = ArcWays;
    struct Held { ///< What the ways go by: a change starts afresh.
        int number = 0;
        Aim aim = Aim::Flat;
        bool operator==(const Held&) const = default;
    };
    static Ways waysOf(const biped::Solved& solved);
    Grasp graspOf(const biped::Body& body, const StrikeRules& rules, const Moment& moment,
                  const Placement& at, const NeutralPose& pose, const Ways& ways) const;
    /// Where the arc has the arm and the bat now: in the world up to the contact, then more and more with
    /// her.
    /// @param chestFront Where her chest faces, in the world.
    Ways onArc(const biped::Body& body, const BatArcs& arcs, const StrikeRules& rules, const Moment& moment,
               const Strike& strike, math::Vec3 chestFront, bool afresh);
    void change(const StrikeRules& rules, const std::optional<Strike>& strike, const Ways& to);
    void plan(const biped::Body& body, const BatArcs& arcs, const StrikeRules& rules, const Moment& moment,
              const Strike& strike, const NeutralPose& pose, bool afresh);
    bool clearGround(const biped::Body& body, const Moment& moment, const biped::Solved& solved,
                     math::Vec3& way) const;

    std::optional<Ways> last_;        ///< As drawn,
    std::array<math::Vec3, 4> arm_{}; ///< and the arm's joints from her centre, world.
    bool behind_ = false;             ///< The arm was held back: it is not yet where it should be.
    std::optional<Held> held_;
    double armDeg_ = 0; ///< Where the arc has the upper arm by her own body, as the arc's angles.
    int across_ = 1;    ///< -1: after the contact the arc goes back to the side it came from.
    Ways off_{};        ///< Turns from the new ways to the last ones, as rotation vectors.
    double elapsed_ = 0, duration_ = 0;
    double toContact_ = 0;             ///< Seconds there were to the contact at the last change.
    std::optional<NeutralPose> drawn_; ///< The last pose,
    double drawnYawDeg_ = 0;           ///< and the yaw it was drawn with.
    bool acts_ = false;                ///< The layer has a part in it.
    Transition settles_; ///< What the ways do not say of a change: the arm's turn about itself, the hand.
    int batSide_ = -1;   ///< Of the strike, kept from its start.
    Reach reach_;
};

} // namespace prkos::layers
