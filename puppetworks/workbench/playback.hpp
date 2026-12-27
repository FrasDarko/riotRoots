/// @file
/// @brief The window's playback: how fast time goes on every page, the pause and the single frame.
/// @details There is one for the whole of Puppetworks. The shell begins it every drawn frame, the bar at the
/// window's foot (pages/playbackBar.hpp) and its keys set it, and every page takes its time from it, so a
/// speed set on one page is the speed of all of them.
///
/// `seconds` is the time of play that passes in the frame: for what is simply moved on by it. What knows slow
/// motion itself (`play::Session`) is given `wallSeconds`, `rate` and `runs`.
///
/// @code
///   Playback playback;
///   playback.setSpeed(.25);
///   // every drawn frame:
///   playback.begin(secondsSinceTheLastFrame);
///   bench.frame(playback.seconds());      // 0 while it is paused
/// @endcode
#pragma once
#include <array>

namespace puppetworks {

class Playback {
public:
    static constexpr double slowest = .05, fastest = 2;
    /// The speeds that have a button, and that `slower` and `faster` go through.
    static constexpr std::array<double, 6> speeds{.05, .1, .25, .5, 1, 2};
    static constexpr double frameSeconds = 1. / 60; ///< What `step` plays.

    double speed() const {
        return speed_;
    }
    /// @param speed Held between `slowest` and `fastest`.
    void setSpeed(double speed);
    /// @brief The next of `speeds` below or above the one set.
    void slower();
    void faster();

    bool paused() const {
        return paused_;
    }
    void pause() {
        paused_ = true;
    }
    void toggle() {
        paused_ = !paused_;
    }
    /// @brief Pause, and play one frame at the usual speed in the frame that begins next.
    void step() {
        paused_ = asked_ = true;
    }

    /// @brief A drawn frame begins. @param wallSeconds Since the last one.
    void begin(double wallSeconds);
    /// @return Whether time passes in this frame.
    bool runs() const {
        return steps_ || !paused_;
    }
    /// @return The time of play per second of the player's own, in this frame.
    double rate() const {
        return steps_ ? 1 : speed_;
    }
    double wallSeconds() const {
        return wallSeconds_;
    }
    /// @return The time of play that passes in this frame, 0 while it is paused.
    double seconds() const {
        return runs() ? wallSeconds_ * rate() : 0;
    }

private:
    double speed_ = 1;
    bool paused_ = false;
    bool asked_ = false; ///< For a single frame,
    bool steps_ = false; ///< which this one is.
    double wallSeconds_ = 0;
};

} // namespace puppetworks
