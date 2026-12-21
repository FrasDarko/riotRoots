/// @file
/// @brief The preview's one clock: an integer step index, scene time `t = k dt`, play, pause, speed, loop.
/// @details Work order 03.3. The clock lives on the UI thread and only says which step the preview should
/// show; the preview worker (`previewWorker.hpp`) brings Aether there, always one fixed step per
/// `beginFrame` with `elapsedSeconds = dt`. Aether's own accumulator therefore never holds a fraction, and
/// there is exactly one accumulator: this one.
///
/// - Play adds `elapsed x speed` and spends whole steps. After a stall at most `maxCatchUpSeconds` are
///   carried; the rest is dropped and counted.
/// - The clock never runs more than `maxLeadSteps` ahead of the step the worker has reached; time it cannot
///   spend for that reason is dropped and counted too, and `slowerThanRealTime()` says so for the status
///   bar ("preview slower than real time").
/// - Step Forward is exactly one step whatever the speed; Step Back is a reconstruction of the step before
///   (the worker replays: no negative step exists).
/// - Loop [in, out) is half-open: reaching `out` jumps to `in`, and the state at `in` is reconstructed (the
///   tick says `wrapped`). A pass runs steps in .. out - 1, so an event at step `in` fires exactly once per
///   pass and an event at `out` never does.
/// - Free time input goes to the nearest step; a time exactly half-way (within 1e-9 of a step) goes to the
///   later step.
/// - Rendering an extra UI frame never moves the clock: only `advance` with elapsed time does, and only
///   while playing.
///
/// @code
///   using namespace michelsonMorley;
///   PreviewClock clock({.stepSeconds = scene.stepSeconds});
///   clock.setLoop(0, 120);
///   clock.play();
///   // each UI frame:
///   ClockTick tick = clock.advance(frameSeconds, worker.reachedStep());
///   if (tick.step != shownStep) { worker.submit({.scenario = s, .targetStep = tick.step}); }
///   if (clock.slowerThanRealTime()) { status("preview slower than real time"); }
///   clock.seekSeconds(0.42);      // step 25 at 1/60 s: 0.42 * 60 = 25.2
/// @endcode
#pragma once
#include <cstdint>
#include <span>

namespace michelsonMorley {
struct ClockSettings {
    double stepSeconds = 1. / 60;   ///< dt: the scene's fixed step.
    double maxCatchUpSeconds = .25; ///< Most time carried after a stall.
    int maxLeadSteps = 3;           ///< Most steps the clock may be ahead of the worker.
};

/// @brief What one UI frame did to the clock.
struct ClockTick {
    std::int64_t step = 0;     ///< The step to show now.
    int advanced = 0;          ///< Whole steps spent this frame.
    bool wrapped = false;      ///< The loop jumped back to `in`: the state there is reconstructed.
    double droppedSeconds = 0; ///< Time dropped this frame (stall or the worker behind).
    bool heldByWorker = false; ///< The lead limit held the clock back this frame.
};

class PreviewClock {
public:
    explicit PreviewClock(ClockSettings settings = {});

    /// @brief A new dt: the current time goes to its nearest step of the new dt, loop points likewise.
    void setStepSeconds(double stepSeconds);
    double stepSeconds() const {
        return config.stepSeconds;
    }

    void play();
    void pause(); ///< Holds the step; time during a pause is never accumulated.
    bool playing() const {
        return running;
    }
    /// @brief One of `speeds()`; other values are taken as they are if positive.
    void setSpeed(double speed);
    double speed() const {
        return rate;
    }
    /// @return 0.1, 0.25, 0.5, 1, 2.
    static std::span<const double> speeds();

    void stepForward(); ///< Exactly one step (wraps at the loop's out point).
    void stepBack();    ///< One step back (never below 0, or below `in` while looping).
    void restart();     ///< To step 0 (or `in` while looping); the accumulator is emptied.
    void seekStep(std::int64_t step);
    /// @brief To the nearest step of a free time input (ties to the later step).
    void seekSeconds(double seconds);
    /// @return The nearest step to `seconds` (ties to the later one, within 1e-9 of a step).
    static std::int64_t nearestStep(double seconds, double stepSeconds);

    /// @brief Loop over [in, out). @pre in < out.
    void setLoop(std::int64_t in, std::int64_t out);
    void clearLoop();
    bool looping() const {
        return loopOn;
    }
    std::int64_t loopIn() const {
        return in;
    }
    std::int64_t loopOut() const {
        return out;
    }
    /// @return Loop passes completed (times the loop jumped back).
    std::uint64_t passes() const {
        return wraps;
    }

    /// @brief Spend the elapsed wall time of one UI frame. @param workerStep The step the worker has
    /// reached (its newest result); a worker past the clock's step (it still holds an older target) holds
    /// the clock until it has caught up.
    ClockTick advance(double elapsedSeconds, std::int64_t workerStep);

    std::int64_t step() const {
        return current;
    }
    double seconds() const {
        return double(current) * config.stepSeconds;
    }
    /// @return Time dropped in all since the clock was made.
    double droppedSeconds() const {
        return droppedTotal;
    }
    /// @return Whether time was dropped because of the worker within the last second of play.
    bool slowerThanRealTime() const {
        return sinceHeld < 1;
    }

private:
    void moveTo(std::int64_t step);

    ClockSettings config{};
    std::int64_t current = 0;
    bool running = false;
    double rate = 1;
    double accumulator = 0;
    bool loopOn = false;
    std::int64_t in = 0, out = 0;
    std::uint64_t wraps = 0;
    double droppedTotal = 0;
    double sinceHeld = 1e9; ///< Seconds of play since the worker last held the clock.
};

/// @brief The scenario seed and whether it is locked (03.2: "Seed / Lock / Randomize").
struct SeedControl {
    std::uint32_t seed = 4821;
    bool locked = true;
    /// @brief A new seed from `entropy` (the UI passes a reading of a clock): refused while locked. The UI
    /// shows the new seed and offers the replay. @return Whether the seed changed.
    bool randomize(std::uint64_t entropy);
};
} // namespace michelsonMorley
