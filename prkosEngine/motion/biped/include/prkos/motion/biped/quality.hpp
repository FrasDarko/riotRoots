/// @file
/// @brief Objective measures of motion quality: spectral arc length, log dimensionless jerk, and a gait
/// scenario over a speed ramp that counts what a viewer would call a defect.
/// @details Tools for tests and tuning, not for the game loop.
///
/// - `sparc`: the spectral arc length of a speed profile (Balasubramanian et al. 2012, 2015): the arc
///   length of the normalised Fourier magnitude spectrum up to an adaptive cutoff (`cutoffHz` at most,
///   magnitude above `threshold`); closer to 0 is smoother. Reaching movements are about -1.6
///   (Balasubramanian 2015), a minimum-jerk one -1.40 (computed for this module).
/// - `ldlj`: the log dimensionless jerk of a speed profile (Hogan & Sternad 2009, the speed-based form),
///   `-ln(T^3 / vpeak^2 * integral of (d^2 v / dt^2)^2 dt)`; closer to 0 is smoother. A single-sample spike
///   drops it sharply (a pop), which SPARC does not see.
/// - `gaitScenario`: the gait over a speed ramp (accelerate, cruise, brake) at 120 Hz: the contact drift
///   per stance pivot, ground penetration and hover, the largest one-frame jump of an ankle beyond what the
///   body's speed explains (pops), the IK's misses, and the pelvis's vertical smoothness per `sparc` and
///   `ldlj`. With a ground the walk is on uneven ground: the physics stands on the highest ground under
///   its box (as a platformer body does) and the gait gets the ground query.
/// - `terrainHeightCm`: synthetic ground profiles (not any one level) for the terrain checks: steps up
///   and down, slopes, bumps, gaps.
///
/// Lengths in the scenario's results are centimetres, times seconds, speeds m/s.
///
/// @code
///   using namespace prkos::biped;
///   std::vector<double> speed = ...;                           // a speed profile sampled every dt
///   double arc = sparc(speed, 1.0 / 120);                      // about -1.4 for a minimum-jerk reach
///   QualityScenario scenario;                                  // 0.3 -> 8 m/s at 6 m/s^2, 1 s cruise
///   auto steps = [](double xCm) { return terrainHeightCm(Terrain::Steps, xCm); };   // outlives the run
///   scenario.ground = steps;
///   QualityReport report = gaitScenario(body, tuning, scenario);
///   bool clean = report.pop < 1 && report.penetration < 0.5;
/// @endcode
#pragma once
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/gait.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <optional>
#include <span>

namespace prkos::biped {

/// @brief The spectral arc length of a speed profile sampled every `dtSeconds`: a radix-2 FFT of the
/// profile zero-padded to a power of two at least four times its length, the magnitude normalised by its
/// zero-frequency value, cut at the highest component of at least `threshold` below `cutoffHz`.
/// Prototype: `sparc(speed, dt, fc, thr)`.
double sparc(std::span<const double> speed, double dtSeconds, double cutoffHz = 20, double threshold = 0.05);

/// @brief The log dimensionless jerk of a speed profile sampled every `dtSeconds`; 0 for a profile shorter
/// than 5 samples or without a peak. Prototype: `ldlj(speed, dt)`.
double ldlj(std::span<const double> speed, double dtSeconds);

/// @brief The synthetic ground profiles, irregular so that no stride fits them.
enum class Terrain { Flat, Steps, Slopes, Bumps, Gaps };

/// @brief The ground's height at `xCm` (cm, y down, 0 the start level) or none in a gap. Prototype:
/// `TERRAINS[name](x)`.
std::optional<double> terrainHeightCm(Terrain terrain, double xCm);

/// @brief A gait run over a speed ramp: from `fromMs` accelerate to `toMs` at `accelerationMs2`, cruise for
/// `cruiseSeconds`, brake back. Prototype: `scenario(rig, opts)`'s `opts`.
struct QualityScenario {
    double fromMs = 0.3;
    double toMs = 8;
    double accelerationMs2 = 6;
    double cruiseSeconds = 1;
    /// The ground in cm (x -> y, y down; none = a gap); unset: no ground (flat at 0, nothing measured
    /// against it).
    std::optional<FunctionRef<std::optional<double>(double xCm)>> ground{};
    /// The gait's other inputs (`opts.input`: crouch, base, ...); its x, y, vx, dtSeconds, yawDeg, cheat and
    /// ground are set by the scenario.
    GaitInput input{};
};

/// @brief What a scenario measured. Prototype: its result object.
struct QualityReport {
    double drift = 0;       ///< cm: the most a planted pivot moved while it stayed the pivot.
    double penetration = 0; ///< cm: the deepest sole point under the ground.
    double hover = 0;       ///< cm: the highest a planted pivot was above the ground.
    double pop = 0;         ///< cm: the largest ankle jump in a frame beyond what the speed explains.
    double popAt = 0;       ///< s: when it was.
    double ikMiss = 0;      ///< cm: the largest distance of a shank's end from the gait's ankle target.
    int frames = 0;
    double pelvisLdlj = 0;  ///< The pelvis's vertical velocity, `ldlj`.
    double pelvisSparc = 0; ///< Its speed, `sparc` up to 20 Hz.
};

/// @brief Runs the gait through the scenario (fresh state) and measures it at 120 Hz.
QualityReport gaitScenario(const Body& body, const Tuning& tuning, const QualityScenario& scenario);

} // namespace prkos::biped
