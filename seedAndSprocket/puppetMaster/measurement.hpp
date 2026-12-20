/// @file
/// @brief What the batter can do, measured: a test commands her through her real controller on courses made
/// for it, and the results are the numbers a level is made to.
/// @details `analyse` runs its experiments in sessions of its own (`play::SessionSetup::experiment`) with the
/// tuning it is given: the same rules, buttons, collision and fixed step as play, no gravity changed and no
/// speed written into a body. It touches no other session and no course of a tool. It is a pure function of
/// the tuning, so the same tuning gives the same numbers bit for bit, and it may run on a thread of its own.
///
/// Where every number comes from:
/// - **H** is the stature of the body the figure is built and animated by (1.75 m), **W** the width of the
///   collision box, which holds neither the hair nor the bat.
/// - **RS, WS, AD, BD**: she runs (walks) on a long floor until the speed has held for three steps, then lets
///   go. AD and BD end at the first of three steps over 95 % and under 5 % of the running speed.
/// - **JH, MJH**: how far her feet's place (the bottom of the box, not the animated feet) rises in a jump
/// from
///   standing, with the button held, and pressed for one step.
/// - **JD, JT**: from a full run over the edge of a floor, with the direction and the jump held, to where she
///   comes down through the height she left from, between two steps. The same flight gives the reach by
///   height. **SJD**: the same from standing at the edge, both pressed in one step.
/// - **DJH, DJD**: the second press at every moment of the first flight until it is back at its height; the
///   highest and the farthest are two maxima and usually two flights.
/// - **WJH, WJD**: a jump off a wall she slides down, then away from it, with no second jump.
/// - **GRX, GRY**: the controller has no ledge grab, so they are not available.
///
/// @code
///   const Analysis found = seedAndSprocket::puppetMaster::analyse(tuning);       // about two seconds
///   if (found.complete()) {
///       prkos::profile::save(found.profile, "batter.json");
///   }
///   for (const Result& r : found.results) { /* a row: its value, or why there is none */ }
/// @endcode
#pragma once
#include "play/session.hpp"
#include "prkos/motion/profile/movementProfile.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace seedAndSprocket::puppetMaster {

/// @brief How an attempt to measure something ended.
enum class Outcome {
    Measured,
    Unavailable, ///< The controller has no such ability; nothing is wrong.
    Failed,      ///< It should have worked and gave no valid result; the note says why.
};

/// @brief One measure's result.
struct Result {
    prkos::profile::Measure measure{};
    Outcome outcome = Outcome::Failed;
    double value = 0; ///< In the measure's unit (metres, seconds, metres a second) when it was measured.
    std::string note; ///< How it came about, or why there is none.
};

/// @brief The way of her feet in one experiment, to be drawn.
struct Trace {
    std::string_view name; ///< "Running jump"
    /// Metres from where she left the ground (or the wall): x the way she went, y up.
    std::vector<prkos::math::Vec2> points;
};

/// @brief Everything one run of the experiments found.
struct Analysis {
    std::array<Result, prkos::profile::measureCount> results; ///< In the order of `profile::measures()`.
    /// The measured results alone, with the reach by height. Valid when `complete()`.
    prkos::profile::MovementProfile profile;
    std::vector<Trace> traces;
    std::uint64_t steps = 0; ///< Fixed steps simulated.

    const Result& operator[](prkos::profile::Measure measure) const {
        return results[static_cast<std::size_t>(measure)];
    }
    /// @return Whether every required measure was measured, so that the profile can be written.
    bool complete() const;
};

/// @brief Measure the batter of a tuning.
/// @param tuning Borrowed for the call; a caller on another thread gives it a copy of its own.
Analysis analyse(const play::SessionTuning& tuning);

} // namespace seedAndSprocket::puppetMaster
