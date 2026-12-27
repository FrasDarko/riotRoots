/// @file
/// @brief The shot: which way and how fast a struck seed leaves the bat, and the timing's levels - how
/// the window of releases that reach a seed is split into ways.
/// @details The prototype's THE SHOT and THE TIMING. A seed leaves the bat on the ideal shot's way (the
/// swing's forward aim, lifted) turned by a level: a level is `ShotTuning::shotStepDeg` degrees, 0 the
/// ideal way, + higher, - lower. Which level a hit gets comes from when the release came in the window
/// of releases that reach the seed (battingHelp.hpp's meet): the earliest highest, the latest lowest
/// (`levelAt`). The levels a window has (`planLevels`) follow from the timing settings (`TimingTuning`):
/// fixed, or as many as fit with `bandMs` each. The speed is (1 + q) times the bat's at contact - the
/// charge's, times the tempo, her own speed along the way added - plus q times the seed's in whole m/s
/// (Nathan 2003, `prkos::ballistics::exitSpeed`).
///
/// Units: game units (4 cm, y down), seconds, degrees; speeds off the bat in m/s, as the prototype.
///
/// @code
///   using namespace seedAndSprocket::play;
///   ShotRules rules{body, swingTuning, shotTuning, timing, /*tempo=*/1, /*batEfficiency=*/0.2};
///   Shot s = shot(rules, swing.strike, frame, hitPoint, frame.C0, herSpeedMps, podSpeedMps, std::nullopt);
///   prkos::math::Vec2 velocity = s.direction * (s.speed * unitsPerMetre);
///   LevelPlan plan = planLevels(timing, profile, passSeconds);  // the window's ways and its wait
/// @endcode
#pragma once
#include "play/sliders.hpp"
#include "prkos/math/oblique.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/swing.hpp"
#include "prkos/motion/biped/swingTuning.hpp"

#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace seedAndSprocket::play {

/// @brief How a bat sends a seed off (the prototype's pod card, its hit part, and its constants).
struct ShotTuning {
    double shotStepDeg = 30; ///< deg between two levels of the shot [D].
    /// deg the ideal shot is lifted above the aim: the way is the aim plus lift x cos(aim) [D].
    double liftDeg = 20;
    /// cm the bat reaches beyond its barrel when it is tested against a seed (a little generous) [D].
    double reachCm = 12;
    double barrelRadius = 0.83; ///< Units: the barrel's 3.3 cm across, halved (a softball bat's) [M].
    /// m/s: the bat's speed at contact in a strike forward, a tap and a full charge (the swing's self test
    /// measured 9.9 and 17.9; 9.2 the fit's tap) [D].
    std::array<double, 2> batSpeed{9.2, 17.9};
    double lowestLevel = -1; ///< The lowest and highest level a hit not timed by the meet can get.
    double highestLevel = 2;
    /// The strike hits from this weight of the swing's overlay on (the bat drawn within a few cm of the
    /// plan's) [D].
    double hitWeight = 0.9;
    double pathSeconds = 8; ///< A struck seed's path ahead is predicted this long, s ...
    int pathBounces = 30;   ///< ... or up to this many bounces.
    double leanDeg = 25;    ///< The most where on the bat it was met turns the way, deg (`MEET.lean`).
    /// Drawing only (the session does not read them): how much of a predicted path is drawn, m; whether
    /// paths are drawn.
    double pathsDrawnMetres = 10;
    bool showPaths = true;

    bool operator==(const ShotTuning&) const = default;
};
/// @return The shot's sliders, in the pod card's order.
std::span<const Slider<ShotTuning>> shotSliders();

/// @brief The hit's timing (the prototype's Hit timing card, `TIM`).
struct TimingTuning {
    /// ms: the player's reaction to what is drawn (a simple visual reaction is 213-231 ms, Woods et al.
    /// 2015 [M]; 200 the owner's).
    double reactMs = 200;
    double lagMs = 50; ///< ms: the system's delay on top (a frame's wait, the keyboard, the display) [M].
    /// Discrete aiming: the way drawn so that a reaction of the lead lands in the middle of its releases.
    bool mid = true;
    /// s: how long a strike waits at its load for a seed, and how far that is stretched for three ways in a
    /// short window. None in the game, where every swing takes the same time; the prototype's laws have it.
    double waitSeconds = 0;
    double waitMaxSeconds = 0;
    /// The ways a window is split into: 1-4, or 0 for as many as fit with `bandMs` each (three at least).
    int levels = 0;
    /// ms: the shortest way (the time to correct a movement under way is 110-170 ms, Brenner & Smeets
    /// 2015 [M]).
    double bandMs = 120;
    bool ghosts = true;    ///< Discrete aiming: every way of the window drawn faintly.
    bool click = false;    ///< Discrete aiming: a tick as the way drawn changes.
    bool discrete = false; ///< Discrete aiming (whole levels); false: continuous.

    bool operator==(const TimingTuning&) const = default;
};
std::span<const Slider<TimingTuning>> timingSliders();
std::span<const Toggle<TimingTuning>> timingToggles();

/// @brief The timing presets: they set the game's side only (the reaction and the delay are the
/// player's and the setup's).
enum class TimingPreset { Lenient, Standard, Demanding };
void applyTimingPreset(TimingTuning& timing, TimingPreset preset);
std::string_view timingPresetName(TimingPreset preset);
/// @return The preset's description, as the prototype's card gives it.
std::string_view timingPresetText(TimingPreset preset);

/// @return The lead: the reaction and the system's delay, ms.
inline double leadMs(const TimingTuning& t) {
    return t.reactMs + t.lagMs;
}

// ---- the levels

inline constexpr int maxLevels = 4;
/// @return The levels a window of `n` (1-4) ways is split into, the earliest releases' first (the
/// prototype's LEVELS: 1 [0], 2 [1, -1], 3 [1, 0, -1], 4 [2, 1, 0, -1]).
std::span<const int> levelsOf(int n);
/// @return Discrete aiming's level for a release's place `u` (0 the earliest .. 1 the latest).
std::optional<double> levelOf(std::optional<double> u, int n);
/// @return The level a release's place gives: continuous aiming from the window's highest at 0 to its
/// lowest at 1, evenly; discrete aiming `levelOf`.
std::optional<double> levelAt(std::optional<double> u, int n, bool discrete);

/// @brief One sample of a window's profile (the meet's `winProfile`): a release `t` s from now meets the
/// seed's way through her reach from `Tc - Ta` to `Tc - Tb` s before its contact.
struct WindowSample {
    double tSeconds = 0;
    double toStart = 0; ///< Tc - Ta, s.
    double toEnd = 0;   ///< Tc - Tb, s.
};

/// @return The times of the `n + 1` edges of a window's `n` ways with the wait `waitSeconds`, from its
/// profile; none from fewer than two samples. Prototype: `edgesOf`.
std::optional<std::array<double, maxLevels + 1>> levelEdges(std::span<const WindowSample> profile,
                                                            double waitSeconds, int n);
/// @return The `n` ways' times, s; without a profile even ones of the way through her reach
/// (`passSeconds`) and the wait over 1.1. Prototype: `bandsFn(P, pass)(W, n)`.
std::array<double, maxLevels> levelBands(std::span<const WindowSample> profile, double passSeconds,
                                         double waitSeconds, int n);

/// @brief The ways of a window and the wait for them.
struct LevelPlan {
    int levels = 3;
    double waitSeconds = 0;
};
/// @brief Fixed ways: the wait as set; auto: four if each has `bandMs`, else three, the wait stretched
/// for them up to `waitMaxSeconds`. Prototype: `planLevels`.
LevelPlan planLevels(const TimingTuning& timing, std::span<const WindowSample> profile, double passSeconds);

// ---- the geometry the shot and the meet share

/// @return JavaScript's Math.round: the nearest whole number, halves up.
double jsRound(double x);
/// @return An angle in degrees brought into [-180, 180] as the prototype's `wrapA`.
double wrapDeg(double a);
/// @return Her facing in a body's frame (+1 right). Prototype: `faceOf`.
int facingOf(const prkos::biped::SwingFrame& frame);
/// @return The angle (deg, + up, from her facing `f`) of a point about another, as drawn. Prototype:
/// `angAbout`.
double angleAbout(prkos::math::Vec3 point, prkos::math::Vec3 centre, int f,
                  const prkos::math::ObliqueProjection& p);
/// @return The body's frame moved by `shift` and going at `velocity` (units/s; the plan adds v t).
/// Prototype: `batFrame`.
prkos::biped::SwingFrame batFrame(const prkos::biped::SwingFrame& frame, prkos::math::Vec2 shift,
                                  prkos::math::Vec2 velocity);

// ---- the shot

/// @brief What a shot is worked out from: one batter's body and swing, the settings, the seed's kind.
struct ShotRules {
    const prkos::biped::Body& body;
    const prkos::biped::SwingTuning& swing;
    const ShotTuning& shot;
    const TimingTuning& timing;
    double tempo = 1;           ///< The swing's tempo (`SwingSettings::speed`).
    double batEfficiency = 0.2; ///< The seed kind's q.
    prkos::math::ObliqueProjection projection{0, 0.4, 0};
};

/// @brief A seed off the bat.
struct Shot {
    prkos::math::Vec2 direction{}; ///< Unit, y down.
    double level = 0;              ///< Its level.
    double speed = 0;              ///< m/s.
};

/// @return An aim lifted: a + lift x cos(a). Prototype: `lift`.
double liftedAim(const ShotTuning& shot, double aimDeg);
/// @return The way of a level for facing `f`. Prototype: `shotDir`.
prkos::math::Vec2 shotDirection(const ShotRules& rules, double level, int f);
/// @return The speed off the bat (m/s) of a strike at charge `charge` going `direction`, her speed along
/// x `herMps`, the seed's `seedMps`. Prototype: `shotV`.
double shotSpeed(const ShotRules& rules, prkos::math::Vec2 direction, double charge, double herMps,
                 double seedMps);
/// @return The angle a plan's centre of percussion makes about the shoulders at contact (as drawn).
/// Prototype: `planAng`.
double planAngle(const ShotRules& rules, const prkos::biped::StrikePlan& plan,
                 const prkos::biped::SwingFrame& frame);
/// @brief The shot of a strike `plan` (the body's frame `frame`) meeting a seed at `hit`, her shoulders at
/// `shoulders`; `level` the meet's, or none for the hit's own way (where on the bat it was met).
/// Prototype: `shot`.
Shot shot(const ShotRules& rules, const prkos::biped::StrikePlan& plan, const prkos::biped::SwingFrame& frame,
          prkos::math::Vec2 hit, prkos::math::Vec3 shoulders, double herMps, double seedMps,
          std::optional<double> level);

} // namespace seedAndSprocket::play
