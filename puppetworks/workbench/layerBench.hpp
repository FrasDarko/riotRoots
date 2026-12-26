/// @file
/// @brief The Layers page's batter: any state of the layered animation held, played or scrubbed by what
/// drives it in the game.
/// @details The pose is put together by the game's own `prkos::layers::Composer`. Standing and running come
/// from the generators through `RigBench`; the shapes in the air are the animation's. What the controller
/// would give in the game - the state, the vertical speed, the way she faces - is set by hand here, and a run
/// is scrubbed by the phase of its stride, a turn over by its angle.
///
/// @code
///   puppetworks::LayerBench bench(tuning.session.batter.animation);
///   bench.controls.state = prkos::layers::State::Rise;
///   bench.controls.risePerJump = .8;
///   bench.frame(1. / 60);                                    // every drawn frame
///   const prkos::biped::Solved& her = bench.solved();
/// @endcode
#pragma once
#include "prkos/motion/layers/composer.hpp"
#include "workbench/rigBench.hpp"

namespace puppetworks {

struct LayerControls {
    prkos::layers::State state = prkos::layers::State::Run;
    double risePerJump = .2; ///< The vertical speed in the air, a share of the jump's.
    double speedMs = 9.6;
    double runPhase = 0; ///< Of a stride, 0..1; follows a run that plays.
    double spinDeg = 0;  ///< How far she is turned over, 0..360; a turn that plays goes round.
    bool left = false;
    bool playing = true;
    double rate = 1;
};

class LayerBench {
public:
    /// @param animation Borrowed: the page's sliders edit it.
    explicit LayerBench(const prkos::layers::Animation& animation);

    /// The states that can be looked at here.
    static std::span<const prkos::layers::State> states();
    /// @return Whether she turns over in a state while it plays.
    static bool turnsOver(prkos::layers::State state);

    LayerControls controls;
    /// @brief A drawn frame: `seconds` of wall-clock time, times the rate while it plays.
    void frame(double seconds);
    /// @brief The run held at a phase of its stride, at the speed set.
    void setRunPhase(double phase);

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

private:
    void compose(double seconds);
    double cycleUnits() const;

    const prkos::layers::Animation* animation_;
    RigBench bench_;
    prkos::layers::Composer composer_;
    const prkos::biped::Solved* solved_ = nullptr;
};

} // namespace puppetworks
