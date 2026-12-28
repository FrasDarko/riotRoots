/// @file
/// @brief One character's layered animation: puts her pose together, layer by layer, for the moment drawn.
/// @details It reads the controller and the generators of `prkos::animator` and writes to neither: how she
/// moves cannot depend on it. Give it every drawn frame a `Moment`, the values of all that drives a layer;
/// what it makes is valid until the next one. On the ground, on a slope and on a wall the shape of the body
/// is the generators'; in the air, landing and rolling it is one of `Shapes`. The body turns about its centre
/// of mass: over by the spin, about its own up axis by the facing.
///
/// @code
///   layers::Animation animation;                       // borrowed: a tool edits it live
///   layers::Composer composer(body, animation);
///   const biped::Solved& her = composer.compose(drivers.at(animation, drawnMoment));   // see drivers.hpp
///   composer.reset();                                  // she is put somewhere else: nothing to go over from
/// @endcode
#pragma once
#include "prkos/motion/layers/alive.hpp"
#include "prkos/motion/layers/animation.hpp"
#include "prkos/motion/layers/balance.hpp"
#include "prkos/motion/layers/batLayer.hpp"
#include "prkos/motion/layers/contacts.hpp"
#include "prkos/motion/layers/hair.hpp"
#include "prkos/motion/layers/inertia.hpp"
#include "prkos/motion/layers/layerCosts.hpp"
#include "prkos/motion/layers/leap.hpp"
#include "prkos/motion/layers/limits.hpp"
#include "prkos/motion/layers/neutralPose.hpp"
#include "prkos/motion/layers/state.hpp"
#include "prkos/motion/layers/swingBody.hpp"
#include "prkos/motion/layers/transition.hpp"

#include <optional>

namespace prkos::layers {

/// @brief What drives the layers at a drawn moment.
struct Moment {
    const biped::Solved& generated; ///< The generators' pose, without a swing.
    State state = State::Idle;
    double risePerJump = 0; ///< The speed upwards as a share of the jump's speed.
    LeapMoment leap{};      ///< How she leaps off one wall and onto one.
    double alongPerRun = 0; ///< The speed to the level's right as a share of the run's.
    math::Vec2 box{};       ///< The middle of the bottom of her box.
    double yawDeg = 0;      ///< The way she faces: 0 the level's right, -180 its left, -90 the viewer.
    std::optional<double> turnsToDeg{}; ///< The way she will face, while she is turning.
    double asideDeg = 0;                ///< How far she is turned from there toward the viewer,
    double generatedAsideDeg = 0;       ///< and how much of that `generated` has already.
    double spinDeg = 0; ///< How far she is turned over, clockwise as it is seen; whole turns count too.
    double spinDegPerSecond = 0; ///< On the average until a strike's contact, or from there to its arc's end.
    bool turning = false;        ///< Some of a turn is left.
    bool outOfFall = false; ///< In a roll: out of a fall, over level ground. All of her lies on it, arms too.
    std::optional<double> landsIn =
        0; ///< Seconds until she stands on something, if she will; 0 while she does.
    std::optional<biped::GroundQuery> ground{}; ///< The ground near her; level at the box without one.
    animator::Frame::Support support{};         ///< What stands and holds in the generators' pose.
    std::optional<Strike> strike{};
    double seconds = 0; ///< Since the last moment; 0 changes nothing.
};

class Composer {
public:
    /// @param body,animation Borrowed: must outlive the composer.
    Composer(const biped::Body& body, const Animation& animation);
    const biped::Solved& compose(const Moment& moment);
    /// @brief Forget what was drawn: the next pose has nothing to go over from.
    void reset() {
        LayerCosts* const costs = costs_;
        *this = Composer(*body_, *animation_);
        costs_ = costs;
    }
    /// @brief From now on write what each layer of a pose took. @param costs Borrowed; null stops it.
    void measure(LayerCosts* costs) {
        costs_ = costs;
    }
    /// @return The state of the last moment, if there was one.
    std::optional<State> state() const {
        return last_ ? std::optional(state_) : std::nullopt;
    }
    /// @return The pose of the last moment before the facing, the spin and the bat.
    const std::optional<NeutralPose>& neutral() const {
        return last_;
    }
    /// @return The point she was turned over about in the last pose, world.
    math::Vec3 centre() const {
        return centre_;
    }

    /// @return Whether a foot or a hand is still on its way to where it stands or holds.
    bool settling() const {
        return contacts_.settles() || late_ != Late{};
    }
    /// @return How far what holds is from where the generators have it in the last pose.
    const std::array<Contacts::Shift, Contacts::limbCount>& shifts() const {
        return shifts_;
    }
    /// @return Where the bat's side of her body was in the last pose: -1 the viewer's, +1 away from it.
    int batSide() const {
        return batSide_;
    }
    /// @return How many times as long as it is the bat arm was drawn last.
    double drawnArmStretch() const {
        return armStretch_;
    }

private:
    /// The shape of a state off her feet; none where the generators pose her.
    std::optional<Shape> shapeOf(const Moment& moment) const;
    /// How the body stands to the plane its limbs are laid in.
    struct Stance {
        double planeDeg = 0;       ///< The way the plane's forward goes: 0 the level's right, -180 its left.
        double yawDeg = 0;         ///< Of the body, all in all.
        bool toLeft = false;       ///< The plane's forward goes left, once she has turned.
        Turn turn{};               ///< Of the body against the plane.
        double turnedAsideDeg = 0; ///< What a generator's pose has of it already.
    };
    Stance stanceAt(const Moment& moment) const;
    double secondsInto(State state) const;
    double secondsInto(const std::optional<SwingBody::Shown>& swing) const;
    bool layStrike(const Moment& moment, const Stance& stance, const std::optional<Shape>& shape,
                   NeutralPose& pose);
    void limitWay(NeutralPose& pose, Placement& at, double weight, double seconds, bool strikes);
    double depthOf(const Moment& moment, const biped::Solved& her) const;
    double raisedUnits(const NeutralPose& pose, const Placement& at, const Moment& now);
    void lowerHips(const Moment& now, const Placement& at, bool bent, NeutralPose& pose) const;
    Contacts::Moment contactsAt(const Moment& now) const;
    void holdContacts(const Moment& now, const Placement& at, Contacts& contacts, NeutralPose& pose) const;
    Late hold(const Moment& now, const Placement& at, NeutralPose& pose) const;
    bool letGo(const Moment& now);

    /// A pose on its way through the layers (`compose`).
    struct Draft {
        Stance stance{};
        NeutralPose pose{};
        Placement at{};
        std::optional<Shape> shape{}; ///< What the pose began with; none: the generators' pose.
        double seconds = 0;           ///< Since the last pose, and no less than a short frame.
        double changing = 0;          ///< How much changes of shape count: the layer's weight, 0 at first.
        bool letsGo = false;          ///< A foot or a hand has just let go,
        bool strikes = false;         ///< a strike has just changed its phase,
        bool inTime = false;          ///< one is on whose contact cannot be late,
        bool rolls = false;           ///< she rolls out of a fall, on the ground.
    };
    // The stages of `compose`, in their order.
    void layBase(const Moment& now, Draft& draft);
    bool jumped(const NeutralPose& base, bool leapsOn, double seconds);
    void goOver(const Moment& now, bool leapsOn, bool afresh, Draft& draft);
    void limitJoints(NeutralPose& pose) const;
    void carryOn(const Moment& now, Draft& draft);
    void raise(const Moment& now, Draft& draft);
    void layBat(const Moment& now, Draft& draft);
    void lieOnGround(const Moment& now, Draft& draft);
    void finish(const Moment& now, const Draft& draft);
    void layHair(const Moment& now);

    const biped::Body* body_;
    const Animation* animation_;
    LayerCosts* costs_ = nullptr;
    double standingCm_;
    State state_ = State::Idle;
    bool leapsOther_ = false;
    std::optional<NeutralPose> last_;  ///< Before the bat and the contacts,
    std::optional<NeutralPose> final_; ///< and after all of them.
    /// How fast its joints turned then, rad/s.
    std::array<math::Vec3, biped::boneCount> finalSpeeds_{};
    Placement lastAt_{}, finalAt_{};                        ///< And where each of them was.
    std::array<math::Vec3, biped::boneCount> baseWas_{};    ///< The joints of the last base pose, cm,
    std::array<math::Vec3, biped::boneCount> baseSpeeds_{}; ///< and how fast they went, cm/s.
    std::array<math::Vec3, biped::boneCount> lastWas_{};    ///< and of the last one drawn, from her centre.
    math::Vec3 centre_{};
    double lastYawDeg_ = 0;
    double rests_ = 0;  ///< How far the lowest point of her body is held on the ground, 0..1,
    double leans_ = 0;  ///< how far the arm with the bat leans on it in a roll, 0..1,
    double stands_ = 0; ///< and how far it is only kept out of it.
    Transition change_;
    Alive alive_;
    Balance balance_;
    std::array<Contacts::Shift, Contacts::limbCount> shifts_{};
    SwingBody swing_;
    BatLayer bat_;
    Contacts contacts_;
    Late late_{}; ///< Head and limbs that could not go as fast as the trunk.
    Inertia inertia_;
    Hair hair_;
    double armStretch_ = 1;
    int batSide_ = -1;
    biped::Solved drawn_{};
};

} // namespace prkos::layers
