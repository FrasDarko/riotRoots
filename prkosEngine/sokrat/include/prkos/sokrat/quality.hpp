/// @file
/// @brief Which quality setting to lower when frames take too long, and when to raise it again.
/// @details Follows how long the frames take to make over the last seconds. One slow frame, or half a second
/// of them, changes nothing. When each quarter of that time is too slow, the one setting that answers what
/// makes them slow goes down a step: casting shadows, if it is the frames with shadows cast that are late, or
/// the picture itself, if the others are late as well. Then it looks whether that helped. A step that gained
/// nothing is taken back and not tried again for a while; one that did is kept until there is room for what
/// it saved. So it comes to rest, also where the load lies close to the limit.
///
/// Each setting has a best value, what the player wants, and a least one, what the player allows; with both
/// the same it never changes. Nothing here knows what a setting does, and play never asks for it.
///
/// @code
///   using namespace prkos::sokrat;
///   QualityGovernor quality({.targetMs = 1000. / 60},
///                           {{.name = "shadows", .answers = Strain::Shadows, .best = 0, .least = 1}});
///   // after every frame:
///   if (const auto* decision = quality.follow({.seconds = elapsed, .workMs = made, .shadowsCast = cast})) {
///       look.shadowDetail = detailOf(quality.value(0));                 // and log what it says
///   }
/// @endcode
#pragma once
#include <cstddef>
#include <deque>
#include <string>
#include <vector>

namespace prkos::sokrat {
/// @brief What makes frames slow, as far as it can be told from outside the GPU.
enum class Strain {
    Shadows, ///< Frames in which shadows are cast are late, the others are not.
    Picture  ///< Frames are late whether shadows are cast or not.
};
/// @brief A setting the governor may change by steps. 0 is the finest; every step up is coarser.
struct QualitySetting {
    std::string name;
    Strain answers{}; ///< What it makes cheaper.
    int best = 0;     ///< The finest it may take: what the player wants.
    int least = 0;    ///< The coarsest it may take: what the player allows.
};
/// @brief What is known of a frame.
struct QualityFrame {
    double seconds{};         ///< Since the frame before.
    double workMs{};          ///< Making it, without the wait for a limit of the frame rate.
    bool shadowsCast = false; ///< Shadows were cast for it, more than what moved into view.
    bool counts = true;       ///< Not while something loads, the game is paused or the window is not shown.
    /// The view is on its way somewhere: measured, but nothing is changed meanwhile.
    bool hold = false;
};
/// @brief When to change something. The numbers are a starting point, to be tried on weaker machines.
struct QualityLimits {
    double targetMs = 1000. / 60; ///< How long a frame may take.
    double windowSeconds = 2;     ///< What is looked at before anything is decided.
    double over = 1.1;            ///< Too slow: 95 of 100 frames do not stay below so many targets.
    double reserve = .8;          ///< Room: they stay below so much of the target, also after raising.
    double reserveSeconds = 5;    ///< For so long, before a setting is raised.
    double settleSeconds = .5;    ///< Not looked at after a change.
    double leastGain = .05;       ///< A step that makes them faster by less is taken back.
    double tryAgainSeconds = 60; ///< And not tried again for so long; twice as long each time. A setting that
                                 ///< has to be lowered again so soon after it was raised waits twice as long.
    double longestSeconds = 900; ///< But no longer than this.
    std::size_t leastFrames = 10; ///< With fewer in the window nothing is decided.
};
/// @brief A change, why, and what came of it.
struct QualityDecision {
    enum class Reason {
        Shadows, ///< Lowered: casting shadows makes the frames late.
        Picture, ///< Lowered: the picture itself does.
        NoGain,  ///< Taken back: it helped nothing.
        Reserve  ///< Raised: there is room for it.
    } reason{};
    std::size_t setting{};
    int from{}, to{};
    double atSeconds{};  ///< Of all time followed.
    double beforeMs{};   ///< 95 of 100 frames stayed below this before,
    double expectedMs{}; ///< should stay below this after (0: not known, the step was never tried),
    double afterMs{};    ///< and did. 0 until it is known (QualityGovernor::outcome).
};
/// @return "shadows", "picture", "no gain" or "reserve".
const char* reasonName(QualityDecision::Reason reason);

/// @brief Lowers and raises quality settings by how long the frames take.
class QualityGovernor {
public:
    /// @throws std::invalid_argument for a setting whose best value is coarser than its least.
    QualityGovernor(const QualityLimits& given, std::vector<QualitySetting> all);
    /// @brief Take in a frame. @return The change to be made from the next frame on, or null: none. Valid
    /// until the next call.
    const QualityDecision* follow(const QualityFrame& frame);
    /// @return The last decision once it is known what came of it, in that one frame; otherwise null. A step
    /// that is taken back tells it in the new decision.
    const QualityDecision* outcome() const {
        return judged ? &last : nullptr;
    }
    /// @return The value a setting has now.
    int value(std::size_t setting) const {
        return state[setting].now;
    }
    const std::vector<QualitySetting>& settings() const {
        return known;
    }

private:
    struct Measured {
        double at{}, workMs{};
        bool shadows{};
    };
    struct State {
        int now{};
        std::vector<double> gains; ///< Of every step down: how many times slower the frames were before it.
        double closedUntil = 0;    ///< Not lowered before.
        double closedFor = 0;
        double raisedAt = -1e9;
        double raiseAfter = 0; ///< Seconds of room before it is raised; longer after each time in vain.
    };
    /// @return What 95 of 100 frames after `from` and up to `to` stayed below.
    double slowest(double from, double to) const;
    bool tooSlow(double ms) const {
        return ms > limits.targetMs * limits.over;
    }
    const QualityDecision* change(QualityDecision::Reason reason, std::size_t setting, int to,
                                  double beforeMs, double expectedMs);
    const QualityDecision* judge(double nowMs);
    const QualityDecision* lower(double nowMs);
    const QualityDecision* raise(double nowMs);

    QualityLimits limits;
    std::vector<QualitySetting> known;
    std::vector<State> state;
    std::deque<Measured> window;
    double clock = 0, since = 0; ///< Since when the window is filled: the last change, or its settling.
    double roomSince = -1;       ///< Since when there is room; below 0: there is none.
    QualityDecision last;
    bool open = false,
         judged = false; ///< Whether it is not known yet what came of `last`; whether it just came.
    mutable std::vector<double> sorted;
};
} // namespace prkos::sokrat
