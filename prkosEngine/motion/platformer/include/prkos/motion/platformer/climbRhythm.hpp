/// @file
/// @brief The speed of a climb set by the limbs' rhythm: the body moves as the legs push it.
/// @details THE LIMBS' CLOCK. The cycle's phase phi (0..1, two steps: one foot touches down at 0, the
/// other at 1/2) advances in time: dphi/dt = f = 1 / Tc (Tc: the cycle's time at the average speed). Each
/// foot stands for the first `duty` of its own cycle and swings for the rest.
///
/// THE BODY'S SPEED along the slope is a function of the phase, one push per step:
///
///     v(phi) = V r(tau),   tau = 2 phi mod 1 (0: a foot's touchdown, 1: the other's)
///     r(tau) = m + (1 - m) b(tau) / mean(b),   b(tau) = exp(kappa (cos 2 pi (tau - c) - 1))
///
/// b is the von Mises bump, a smooth periodic pulse: c places the push in the step, kappa is its
/// sharpness (near 0 a faint cosine swell, none at all at 0; 10: a short kick), m the share of the average
/// speed between the pushes (1: a constant speed, 0: a stop between them, a rest step). The mean of r is 1
/// for any c, kappa and m, so V is the average speed exactly; the peak is m + (1 - m) / mean(b). One cycle
/// covers V Tc of slope; the body's share of it from one phase to another is the integral of r, which lets an
/// animation land each foot where the body will be at its touchdown.
///
/// The default [D]: the push through the stance of the foot that touched down, fastest near its toe-off
/// and slowest at the touchdown, as running's along-the-track speed is lost after the touchdown and won
/// back in the push (Cavagna et al. 1976), here against gravity along the slope; slower, with both feet
/// down part of the step, the body rises in the single stance as on stairs (McFadyen & Winter 1988).
///
/// Off the average speed (a run's momentum carrying the climber up, or speeding up from a stop) the
/// steps are longer and quicker both: the cycle's length is V Tc sqrt(u / V) (at least 0.3 of V Tc).
/// Where the leg has less room than a stance needs (steep ground) the steps shorten and come quicker:
/// the speed stays the one set and planted feet are never dragged.
///
/// Speeds are m/s and lengths cm here, as the rig's.
///
/// @code
///   using namespace prkos::platformer;
///   ClimbRhythm rhythm;                                    // the default: relaxed
///   double v = 2.0 * rhythm.speedShare(phase);             // m/s at 2 m/s average
///   auto cycle = rhythm.cycle(/*speed=*/1.5, /*average=*/2.0, /*legRoomCm=*/std::nullopt);
///   phase += cycle.frequencyHz * dt;
///   double covered = rhythm.ahead(phase, 0.25) * cycle.lengthCm;   // over the next quarter cycle
/// @endcode
#pragma once
#include <array>
#include <optional>
#include <span>
#include <string_view>

namespace prkos::platformer {

/// @brief The rhythm's editable numbers.
struct ClimbRhythmParams {
    /// Tc: two steps at the average speed, s (at 7 m/s steps of 1.4 m, five a second: a sprint uphill).
    double cycleSeconds = 0.4;
    /// The share of its cycle a foot stands in a steady climb (both feet down part of each step).
    double duty = 0.58;
    /// c: where in a step (0..1) the push peaks.
    double pushPhase = 0.45;
    /// m: the share of the average speed kept between the pushes, 0..1.
    double betweenShare = 0.55;
    /// kappa: the push's sharpness (0: no push; 1: a swell; 10: a short kick).
    double sharpness = 1.2;
    /// Up to this speed the climb is a steady one, m/s: the stance's share above and the whole push. Faster
    /// it is a run: the feet stand for less of the cycle, and the body goes on evenly between the pushes.
    double steadySpeed = 2;
};

/// @brief A named rhythm: the members it sets (the others are left as they are).
struct ClimbRhythmPreset {
    std::string_view key;   ///< Stable identifier, for files and tests.
    std::string_view label; ///< The button's caption.
    std::string_view title; ///< What it means, for a tooltip.
    std::optional<double> pushPhase;
    std::optional<double> betweenShare;
    std::optional<double> sharpness;

    /// @return `params` with this preset's members set.
    ClimbRhythmParams applied(ClimbRhythmParams params) const;
};

/// @brief The presets of the rhythm's editor. Keys: `bound` (the push through the stance, fastest at the
/// toe-off, slowest at the touchdown), `relaxed` (the default: an easy push in the single stance),
/// `smooth` (a gentle surge), `rest` (a short push after the touchdown, nearly still between: the
/// mountaineer's rest step), `even` (a constant speed).
std::span<const ClimbRhythmPreset> climbRhythmPresets();

/// @brief The rhythm sampled over one step: the speed's share, and its integral. Build it when the
/// parameters change, not per frame; reading is safe from several threads.
class ClimbRhythm {
public:
    /// The number of table intervals over one step.
    static constexpr int intervals = 256;

    ClimbRhythm() : ClimbRhythm(ClimbRhythmParams{}) {}
    explicit ClimbRhythm(const ClimbRhythmParams& params);

    const ClimbRhythmParams& params() const {
        return params_;
    }

    /// @return r: the speed as a share of the average at the cycle's phase (any real phase).
    double speedShare(double phase) const;
    /// @return The push at a phase: 1 at the speed's peak, 0 at the average, below 0 between the pushes;
    /// 0 throughout for an even speed.
    double push(double phase) const;
    /// @return The share of a cycle's length covered from phase 0 to `phase` (whole cycles count 1).
    double distanceShare(double phase) const;
    /// @return The share of a cycle's length covered from `phase` over `phaseSpan` more.
    double ahead(double phase, double phaseSpan) const;
    /// @return The phase (0..1) by which the share `share` of the cycle is covered from phase 0.
    double phaseAt(double share) const;
    /// @return The speed's highest share of the average.
    double peak() const;
    /// @return The speed's lowest share of the average.
    double trough() const;

    /// @return How much of the push there is at a speed, m/s: all of it (1) up to the steady climb's, none
    /// from two and a half times that on.
    double pushShare(double speed) const;

    /// @brief A cycle's size at some speed.
    struct Cycle {
        double lengthCm;    ///< Slope covered by one cycle (two steps), cm.
        double frequencyHz; ///< Cycles a second.
        double duty;        ///< The share of its cycle a foot stands.
    };
    /// @brief The cycle at the base speed `speed` when the average set is `average`, both m/s.
    /// @param legRoomCm The leg's room on the slope, cm, if known: a stance covers at most that less
    /// 16 cm (its margins), and at least 15 cm. For it a run first shortens the stance; then, as a steady
    /// climb does at once, the steps shorten and come quicker.
    Cycle cycle(double speed, double average, std::optional<double> legRoomCm) const;

    /// @brief For an editor's peak handle: the sharpness whose peak is `peak` (above 1) with the share
    /// `betweenShare` between pushes. By bisection over 0.01..40.
    static double sharpnessForPeak(double betweenShare, double peak);
    /// @brief For an editor's trough handle: the share between pushes whose trough is `trough` at this
    /// rhythm's sharpness, within 0..1. At sharpness 0 the share has no effect; the answer is then 0 or 1.
    double betweenShareForTrough(double trough) const;

private:
    ClimbRhythmParams params_;
    double bumpMean_ = 1;
    std::array<double, intervals + 1> speed_;    // r over one step
    std::array<double, intervals + 1> distance_; // its cumulative, 0 -> 1
};

} // namespace prkos::platformer
