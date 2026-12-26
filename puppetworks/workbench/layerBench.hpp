/// @file
/// @brief The Layers page's batter: any state of the layered animation held, played or scrubbed by what
/// drives it in the game.
/// @details The pose is put together by the game's own `prkos::layers::Composer`. Standing and running come
/// from the generators through `RigBench`, sliding down a wall from `biped::wall` with a wall right behind
/// her; the shapes in the air are the animation's. What the controller would give in the game - the state,
/// the vertical speed, the way she faces, a strike - is set by hand here, and a run is scrubbed by the phase
/// of its stride, a turn over by its angle, a leap onto a wall by its progress - played, she leaps onto one
/// after the other -, a strike by the time to its contact. A strike that is held still
/// is played from its press to that moment, so the arm is where the game would have it. A state that is held
/// is the state alone, with nothing left of the one before.
///
/// @code
///   puppetworks::LayerBench bench(tuning.session.batter.animation);
///   bench.controls.state = prkos::layers::State::Rise;
///   bench.controls.risePerJump = .8;
///   bench.frame(1. / 60);                                    // every drawn frame
///   const prkos::biped::Solved& her = bench.solved();
/// @endcode
#pragma once
#include "prkos/motion/biped/wall.hpp"
#include "prkos/motion/layers/composer.hpp"
#include "workbench/rigBench.hpp"

#include <optional>
#include <span>

namespace puppetworks {

struct LayerControls {
    prkos::layers::State state = prkos::layers::State::Run;
    double risePerJump = .2; ///< The vertical speed in the air, a share of the jump's.
    double alongPerRun = 0;  ///< The speed to the right in the air, a share of the run's.
    double speedMs = 9.6;
    double runPhase = 0;       ///< Of a stride, 0..1; follows a run that plays.
    double leap = 0;           ///< Of a leap onto a wall: how much of it is over, 0..1.
    bool betweenWalls = false; ///< In the air: on the way from one wall to the next,
    bool leapsOther = false;   ///< and whether the other arm and leg go first.
    double spinDeg = 0;        ///< How far she is turned over, 0..360; a turn that plays goes round.
    bool strikes = false;      ///< She strikes; played, again and again.
    double strikeMs = 0;       ///< From the contact.
    prkos::layers::Aim aim = prkos::layers::Aim::Flat;
    bool left = false;
    bool playing = true; ///< Time passes; held still she is made anew when something is changed.
    bool operator==(const LayerControls&) const = default;
};

class LayerBench {
public:
    /// @param animation Borrowed: the page's sliders edit it.
    explicit LayerBench(const prkos::layers::Animation& animation);
    LayerBench(const LayerBench&) = delete; // (its composer borrows its body)
    LayerBench& operator=(const LayerBench&) = delete;

    /// The states that can be looked at here.
    static std::span<const prkos::layers::State> states();
    /// @return Whether she turns over in a state while it plays.
    static bool turnsOver(prkos::layers::State state);

    LayerControls controls;
    /// @brief A drawn frame: `seconds` of play, while it plays.
    void frame(double seconds);
    /// @brief The run held at a phase of its stride, at the speed set.
    void setRunPhase(double phase);
    /// What a strike is played and scrubbed over: from its press, with the time she gets ready for, to when
    /// the arm is back, milliseconds from the contact.
    static constexpr double firstMs = -500. / 3, lastMs = 400;
    static constexpr double spinDegPerSecond = 840; ///< Of a turn that plays: about a salto's.
    static constexpr double leapSeconds = .32;      ///< A leap onto a wall that plays takes: half the speed.

    /// @return Where the bat's side of her body is: -1 the viewer's, +1 away from it.
    int batSide() const;
    const prkos::biped::Solved& solved() const {
        return *solved_;
    }
    const prkos::biped::Body& body() const {
        return bench_.body();
    }
    /// @return Her place along the run, game units.
    double walkedX() const {
        return bench_.walkedX();
    }
    /// @return Where the wall she slides down is, game units; none in the other states.
    std::optional<double> wallX() const;
    /// @return What each layer of the last pose took.
    const prkos::layers::LayerCosts& costs() const {
        return costs_;
    }

private:
    void compose(double seconds);
    void anew();
    void hold();
    void slide(double seconds);
    double leapTurned() const;
    double cycleUnits() const;

    const prkos::layers::Animation* animation_;
    RigBench bench_;
    prkos::layers::Composer composer_;
    prkos::layers::LayerCosts costs_;
    prkos::layers::Facing aside_;
    struct Slide { ///< Down a wall: the generator's, as the animator runs it.
        prkos::biped::WallState state;
        prkos::biped::StyleState style;
        prkos::biped::Solved solved;
        prkos::animator::Frame::Support support;
    } slide_;
    const prkos::biped::Solved* solved_ = nullptr;
    int strikes_ = 0; ///< Played so far.
    struct Held {     ///< What the pose held still was made from: it is made anew when that changes.
        LayerControls controls;
        prkos::layers::Animation animation;
        bool operator==(const Held&) const = default;
    };
    std::optional<Held> held_;
};

} // namespace puppetworks
