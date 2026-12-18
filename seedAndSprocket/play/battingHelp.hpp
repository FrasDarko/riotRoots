/// @file
/// @brief Batting help: the swing meets a seed in reach by itself (where and when), and what a release
/// now would do is predicted to draw.
/// @details The prototype's THE LOOK-AHEAD, THE MEET and THE REACTION (`lookAhead`, `ahead`, `meetAim`,
/// `ballsPredict`), for one batter.
///
/// - **The look-ahead** (`LookAhead`): she and each seed where the game will draw them `u` fixed steps after
///   the state before the last one - her physics on a copy of her with this frame's intent, the seeds
///   flown as `Seeds::step` flies them. Kept while no fixed step runs and the intent stays.
/// - **The meet** (`BattingHelp::meet`): with a seed in reach the swing's aim goes to it - the aim whose
///   centre of percussion is at the seed's angle about her shoulders when they meet - and the strike a
///   release starts waits at its load for it. Over the window of releases that reach the seed the release's
///   place (0 the earliest .. 1 the latest) gives the shot's level (shot.hpp).
/// - **The prediction** (`BattingHelp::predict`): where a strike the player could start on seeing this
///   frame - after the lead, `TimingTuning::reactMs + lagMs` - would send a seed.
///
/// A batter's help keeps, per seed, the meet's last aim and the levels planned for its window
/// (`MeetMemory`); a hit forgets the levels. Nothing here reads keys: the batter gives its swing's input.
///
/// Units: game units (4 cm, y down), seconds, degrees.
///
/// @code
///   BattingHelp help;                                       // one per batter
///   MeetWorld world{rig, swing, meetTuning, timing, shot, {0, 0.4, 0}, onGround, seeds, kinds, solid};
///   help.lookAhead.prepare(stepCount, signature, alpha, her, seeds);   // each frame, before the meet
///   Meet m = help.meet(world, {before, keyAim, input, dt, frame, drawnAt}, MeetOptions::game());
///   const Prediction* p = help.predict(world, ...);         // after the frame's hits
/// @endcode
#pragma once
#include "play/seeds.hpp"
#include "play/shot.hpp"
#include "play/sliders.hpp"
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/oblique.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/animator/bipedAnimator.hpp"
#include "prkos/motion/ballistics/ball.hpp"
#include "prkos/motion/biped/swing.hpp"
#include "prkos/motion/platformer/step.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace seedAndSprocket::play {

/// @brief The meet's numbers (the prototype's MEET; no card shows them there).
struct MeetTuning {
    double nearUnits = 8;  ///< Fully on a seed this near the place it would be met, units ...
    double fadeUnits = 24; ///< ... faded out over this much farther [D].
    /// deg from her facing: behind her by more than this the meet fades out ...
    double backFromDeg = 100;
    double backGoneDeg = 130; ///< ... gone at this.
    double leanDeg = 25; ///< The most where on the bat it was met turns the shot, deg (ShotTuning::leanDeg).
    int iterations = 3;  ///< The aim's secant steps per frame.
    double lookSeconds = 0.9; ///< The seed's way scanned up to this long after the plan's contact ...
    double pastSeconds = 0.6; ///< ... and from this long before it.
    double insideUnits = 11;  ///< Its way through her reach: within this inside the reach ...
    double outsideUnits = 5;  ///< ... and this outside it.
    double gapSeconds = 0.12; ///< Gaps shorter than this in its way through her reach are bridged.
    int envelopeAims = 7;     ///< The aims across which the reach's envelope is measured.
    double edgeDeg = 5; ///< Its way may be this far above the highest or below the lowest aim's contact.

    bool operator==(const MeetTuning&) const = default;
};
std::span<const Slider<MeetTuning>> meetSliders();

// ---- the look-ahead

/// @brief A thing's states [x, y, vx, vy] at the fixed steps from the one before the last on, made as
/// they are asked for; between two steps interpolated, before the first flown back under a gravity.
/// Prototype: `ahead(s0, s1, more, g)`.
class Track {
public:
    void start(const std::array<double, 4>& before, const std::array<double, 4>& now, double gravity);
    /// @return The state `u` steps after the one before the last (`u` may be negative or fractional).
    template <typename More> std::array<double, 4> at(double u, More&& more);
    std::size_t made() const {
        return states_.size();
    }

private:
    std::vector<std::array<double, 4>> states_;
    double gravity_ = 0;
};

/// @brief What the look-ahead steps a copy of her with.
struct HerSource {
    prkos::platformer::Body body;         ///< Her body now.
    prkos::math::Vec2 previousPosition{}; ///< Before the last fixed step.
    prkos::math::Vec2 previousVelocity{};
    prkos::platformer::Intent intent{}; ///< This frame's (the edges: those still to be stepped).
    const prkos::platformer::Level* level = nullptr;
    const prkos::platformer::Model* model = nullptr;
    const prkos::animator::BipedAnimator* animator = nullptr; ///< Her walk's cycle while climbing.
};

/// @brief She and each seed where the game will draw them. Prototype: `lookAhead()` and its `LA`.
class LookAhead {
public:
    /// @brief This frame's: kept when `stepCount` and `signature` (the intent's) are those it was made at,
    /// else made anew. `alpha` is the frame's place between the last two fixed steps.
    void prepare(std::uint64_t stepCount, std::uint64_t signature, double alpha, const HerSource& her,
                 const Seeds& seeds, prkos::collision::SolidQuery solid, double fixedStepSeconds);
    /// @brief Forget it (a seed was struck).
    void invalidate() {
        valid_ = false;
    }
    double a0() const {
        return alpha_;
    }
    std::array<double, 4> her(double u);
    std::array<double, 4> seed(std::uint32_t id, double u);

private:
    struct SeedTrack {
        std::uint32_t id = 0;
        Track track;
        prkos::ballistics::Ball ball{};
        int kind = 0;
    };
    SeedTrack& seedTrack(std::uint32_t id);

    bool valid_ = false;
    std::uint64_t stepCount_ = 0;
    std::uint64_t signature_ = 0;
    double alpha_ = 0;
    double step_ = 1.0 / 120;
    HerSource her_{};
    bool firstStep_ = true; // the copy's next step is its first (it takes the pending edges)
    Track herTrack_;
    std::vector<SeedTrack> seeds_;
    std::size_t seedCount_ = 0;
    const Seeds* seedSource_ = nullptr;
    std::optional<prkos::collision::SolidQuery> solid_;
};

// ---- the meet

/// @brief What the meet answers: the swing's aim and the strike's wait for this frame.
struct Meet {
    double aimDeg = 0;
    double delaySeconds = 0;
    double k = 0;            ///< How much it is on a seed, 0..1 (0: the keys' aim).
    std::uint32_t seed = 0;  ///< The seed met (when k > 0).
    std::optional<double> u; ///< The release's place in its window, 0..1 (none: no way through her reach).
    int levels = 0;          ///< The window's ways.
    std::optional<double> level; ///< The shot's level the release gives.
};

/// @brief The meet's memory of one seed, for one batter. Prototype: the pod's `meetA`, `nLv`, `wLv`.
struct SeedMeetMemory {
    std::uint32_t seed = 0;
    std::optional<double> aimDeg;      ///< The last frame's answer: the next frame's first guess.
    std::optional<int> levels;         ///< Planned on its first whole window, kept till a hit.
    std::optional<double> waitSeconds; ///< Likewise.
};

/// @brief The last window planned, for a tool's timing card. Prototype: `TSTAT`.
struct WindowStat {
    std::vector<WindowSample> profile; ///< Empty when it had fewer than two samples.
    double passSeconds = 0;            ///< Its way through her reach, s.
};

/// @brief The world the meet asks about.
struct MeetWorld {
    const prkos::biped::Body& body;
    const prkos::biped::SwingTuning& swing;
    const MeetTuning& meet;
    const TimingTuning& timing;
    const ShotTuning& shot;
    prkos::math::ObliqueProjection projection{0, 0.4, 0};
    bool onGround = false; ///< Her body's (the lowest aim on the ground is the ground's).
    std::span<const Seed> seeds;
    const SeedKinds& kinds;
    prkos::collision::SolidQuery solid;
    double fixedStepSeconds = 1.0 / 120;
    double tempo = 1; ///< The swing's tempo (`SwingSettings::speed`).
};

/// @brief One question to the meet. Prototype: `meetAim(st, keyAim, inp, h, fr, R0, t0, o)`.
struct MeetQuery {
    const prkos::biped::SwingState& state; ///< The swing before the update asked about.
    double keyAimDeg = 0;
    const prkos::biped::SwingInput& input;
    double frameSeconds = 1.0 / 120;                 ///< The update's frame (h).
    const prkos::biped::SwingFrame* frame = nullptr; ///< The body's frame made with her drawn at `drawnAt`.
    prkos::math::Vec2 drawnAt{};
    double fromNowSeconds = 0; ///< That update's time from this frame's (t0).
};

/// @brief A memo of aims a prediction's meets share. Prototype: `memo`.
struct MeetMemo {
    std::vector<std::pair<std::uint32_t, double>> aims;
    const double* find(std::uint32_t seed) const;
    void set(std::uint32_t seed, double aim);
};

/// @brief How a meet is asked. Prototype: `o`.
struct MeetOptions {
    bool keep = false;        ///< The game's own: its answer is the next frame's first guess.
    MeetMemo* memo = nullptr; ///< A prediction's.
    int iterations = 0;       ///< 0: `MeetTuning::iterations`.
    bool aimOnly = false;     ///< The aim alone: no wait, no level.
    const std::vector<std::array<double, 2>>* reach = nullptr; ///< The envelope to use (the game's last).
};

/// @brief A drawn way of a window's other levels (discrete aiming's ghosts).
struct PredictedGhost {
    double level = 0;
    prkos::ballistics::BallPath path;
};

/// @brief Where a release now would send a seed. Prototype: `PRED`.
struct Prediction {
    std::uint32_t seed = 0;
    prkos::math::Vec2 at{};   ///< Where the bat would meet it.
    double strikeSeconds = 0; ///< Into the strike.
    double speed = 0;         ///< Off the bat, m/s.
    prkos::math::Vec2 direction{};
    double level = 0;
    std::optional<double> u;      ///< The release's place in the window (when the meet times it).
    std::optional<double> uShown; ///< The place drawn (discrete aiming: half a level earlier with `mid`).
    bool dim = false;             ///< Discrete aiming: before the window's first way.
    std::optional<int> levels;
    int facing = 1;
    double charge = 0;
    double herMps = 0;
    double seedMps = 0;
    double delaySeconds = 0;
    bool tap = false;                                ///< From the swing out: a tap.
    double leadSeconds = 0;                          ///< The frames before the strike starts, s.
    std::optional<prkos::ballistics::BallPath> path; ///< Discrete aiming: the path that way.
    std::vector<PredictedGhost> ghosts;
};

/// @brief One batter's help: its look-ahead, its memory of the seeds and its last prediction.
class BattingHelp {
public:
    LookAhead lookAhead;
    std::vector<SeedMeetMemory> memory;
    std::vector<std::array<double, 2>> reach; ///< The game's last envelope (`ACT.reach`).
    std::optional<WindowStat> lastWindow;
    std::optional<Prediction> prediction;

    /// @brief The meet. Prototype: `meetAim`.
    Meet meet(const MeetWorld& world, const MeetQuery& query, const MeetOptions& options);

    /// @brief What a release now would do. Prototype: `ballsPredict`. Discrete aiming may report a
    /// `WayChanged` event (`TimingTuning::click`); `realMs` is the session's real time for its throttle.
    /// @param input The swing's input as this frame's update had it (its aim and wait the meet's).
    /// @param drawnAt Her drawn place this frame; `timeScale` the session's (a slowed game gives the player
    /// more frames for the lead).
    const Prediction* predict(const MeetWorld& world, const prkos::biped::SwingState& swing,
                              const prkos::biped::SwingInput& input, const Meet& gameMeet, double keyAimDeg,
                              double frameSeconds, prkos::math::Vec2 drawnAt, double timeScale, double realMs,
                              int batter, std::vector<PlayEvent>& events);

    /// @brief A hit: the seed's levels are planned anew on its next window (`nLv`, `wLv` null).
    void forgetLevels(std::uint32_t seed);
    /// @brief The timing changed: every seed's levels are planned anew (`timChanged`).
    void forgetAllLevels();
    /// @brief Drop the memory of seeds that are gone.
    void dropGone(const Seeds& seeds);

    SeedMeetMemory& remember(std::uint32_t seed);

private:
    struct Mono { // discrete aiming's way lit within a window (PMONO)
        std::uint32_t seed = 0;
        int levels = 0;
        bool tap = false;
        int index = 0;
    };
    std::optional<Mono> mono_;
    struct Tick { // the click's (TICK)
        std::uint32_t seed = 0;
        std::optional<double> level;
        double atMs = -1e9;
    } tick_;
    MeetMemo memo_;
    // Scratch reused from frame to frame (no allocation once grown): the reach's envelope a meet measures,
    // a contact's fallback scan [time, distance], a predicted strike frame by frame.
    struct StrikeStep {
        double t = 0; // into the strike, s
        double w = 0; // its weight
        prkos::biped::SwingFrame frame{};
    };
    std::vector<std::array<double, 2>> envelope_;
    std::vector<std::array<double, 2>> scan_;
    std::vector<StrikeStep> strikeSteps_;
};

/// @return The swing's aim from the arrows held with it: none forward, up / down straight up / down, with
/// left or right the diagonals; down on the ground not into it. Prototype: `swingAim`.
double keyAim(const prkos::biped::SwingTuning& swing, bool up, bool down, bool sideways, bool onGround);

// ---- Track's template

template <typename More> std::array<double, 4> Track::at(double u, More&& more) {
    if (u < 0) {
        // (before the first: flown back from it under the gravity)
        const auto& s0 = states_[0];
        const double t = u * prkos::platformer::fixedStepSeconds;
        const double a = gravity_;
        return {s0[0] + s0[2] * t, s0[1] + s0[3] * t + a * t * t / 2, s0[2], s0[3] + a * t};
    }
    while (static_cast<double>(states_.size()) < u + 2) {
        states_.push_back(more());
    }
    const auto i = static_cast<std::size_t>(std::floor(u));
    const double f = u - static_cast<double>(i);
    const auto& A = states_[i];
    const auto& B = states_[i + 1];
    return {A[0] + (B[0] - A[0]) * f, A[1] + (B[1] - A[1]) * f, A[2] + (B[2] - A[2]) * f,
            A[3] + (B[3] - A[3]) * f};
}

} // namespace seedAndSprocket::play
