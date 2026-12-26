/// @file
/// @brief What the rest of the body does in a strike: it bends away, throws itself after the bat, and stays
/// there until the strike is over.
/// @details Three shapes for each way of aiming, by the time to the contact. In the air they are the whole
/// body's; on her feet the torso's and the free arm's, the legs go on with what they do; on a wall the torso
/// goes only a part of the way, and hand and foot stay where they are. A cartwheel keeps its open legs. The
/// shapes are drawn for somebody upright who faces what she strikes at. Turned over, what counts is where
/// that is from her at the contact: the torso bends toward it, backward if it has to, and the free arm goes
/// the other way.
///
/// The torso twists on top of that, hips first, then the chest, then the bat's shoulder: away from what she
/// strikes at and round to it.
///
/// The shapes change as any other does, by the composer's transition. A strike that begins long before its
/// contact begins with getting ready: the wind-up grows until she strikes.
///
/// @code
///   layers::SwingBody swing;                                         // one per character
///   swing.follow(animation.swingBody, strike, turnedOverAtTheContact, /*faces=*/true);
///   swing.apply(body, animation.swings, animation.swingBody, {.state = state, ...}, pose);
/// @endcode
#pragma once
#include "prkos/motion/layers/batLayer.hpp"
#include "prkos/motion/layers/shape.hpp"
#include "prkos/motion/layers/state.hpp"

#include <array>
#include <optional>
#include <string_view>

namespace prkos::layers {

enum class SwingPhase { WindUp, Contact, FollowThrough };
inline constexpr std::size_t swingPhaseCount = 3;

class SwingShapes {
public:
    SwingShapes();
    Shape& at(Aim aim, SwingPhase phase) {
        return shapes_[std::size_t(aim) * swingPhaseCount + std::size_t(phase)];
    }
    const Shape& at(Aim aim, SwingPhase phase) const {
        return shapes_[std::size_t(aim) * swingPhaseCount + std::size_t(phase)];
    }
    bool operator==(const SwingShapes&) const = default;

private:
    std::array<Shape, aimCount * swingPhaseCount> shapes_;
};
/// @return The shape's name for files and tests ("flatWindUp").
std::string_view nameOf(Aim aim, SwingPhase phase);
/// @return What a tool calls it ("Straight ahead, wind-up").
std::string_view labelOf(Aim aim, SwingPhase phase);

/// @brief Turns about the body's own up axis, degrees: minus draws the bat's shoulder back.
struct TwistRules {
    double hipsBack = -35, hipsThrough = 25;
    double chestBack = -60, chestThrough = 45;
    double shoulderBack = -15, shoulderThrough = 20;
    double from = -.055, takes = .045; ///< When the hips go round, seconds from the contact, and how long;
    double later = .025;               ///< the chest that much after the hips, the shoulder after the chest.
    bool operator==(const TwistRules&) const = default;
};

struct SwingBodyRules {
    double contactFrom = -.03; ///< The shape of the contact starts here, seconds from it,
    double followFrom = .04;   ///< and the one after it here.
    double wall = .6;          ///< How far the torso goes on a wall.
    double back = .6;          ///< How far it bends backward, against forward,
    double sideways = .75;     ///< and sideways, turned toward the viewer.
    double sinkCm = 7;         ///< On her feet the hips go down this far at the contact.
    double strikesFrom = -.07; ///< Before that she only gets ready: so long the wind-up grows, never at rest,
    double readyFrom = .7, readyTo = 1.15; ///< from this share of its shape to this,
    double weightBackCm = 9;               ///< and on her feet the hips go back this far, over the rear foot.
    double readySooner = .015;             ///< Ready, her body goes round this much sooner, ahead of the bat.
    TwistRules twist;
    bool operator==(const SwingBodyRules&) const = default;
};

class SwingBody {
public:
    struct Shown { ///< A change of any of it is a change of shape.
        int number = 0;
        Aim aim = Aim::Flat;
        SwingPhase phase = SwingPhase::WindUp;
        bool operator==(const Shown&) const = default;
    };
    /// @param turnedRad How far she will be turned over at the contact, clockwise for somebody who strikes to
    /// the right and mirrored for the other side.
    /// @param faces Whether she faces what she strikes at.
    void follow(const SwingBodyRules& rules, const std::optional<Strike>& strike, double turnedRad,
                bool faces, double seconds);
    /// @return The shape that is laid on, if she strikes.
    const std::optional<Shown>& shown() const {
        return shown_;
    }

    struct Laid {
        State state = State::Idle;
        /// The shape the pose was made of, none for a generator's.
        const Shape* shape = nullptr;
        const Shape* open = nullptr; ///< What a salto opens into with its back to the contact.
        double centreCm = 0;         ///< As `posed` has it.
        bool feetHeld = false;       ///< The feet stay where they are, however far the hips go down.
        Turn turn{};                 ///< Of the body against the plane she strikes in.
        bool batArm = false;         ///< The bat arm goes by the shape too: nothing else carries it.
        double weight = 1;
    };
    /// @brief Lay the shape on a pose in the neutral frame.
    void apply(const biped::Body& body, const SwingShapes& shapes, const SwingBodyRules& rules,
               const Laid& how, NeutralPose& pose) const;
    /// @return How far the bat's shoulder is drawn forward, degrees.
    double shoulderDeg() const {
        return shoulderDeg_;
    }
    void reset() {
        *this = {};
    }

private:
    /// @return How far her wind-up goes by now, as a share of its shape.
    double grown(const SwingBodyRules& rules) const;

    std::optional<Shown> shown_;
    double from_ = 0;             ///< When the strike began, seconds from its contact.
    std::optional<double> ready_; ///< How far she got ready, 0..1; none in a strike without time for it.
    double hipsDeg_ = 0, chestDeg_ = 0, shoulderDeg_ = 0;
    double turnedRad_ = 0; ///< At the contact; held after it.
    bool faces_ = true;
};

} // namespace prkos::layers
