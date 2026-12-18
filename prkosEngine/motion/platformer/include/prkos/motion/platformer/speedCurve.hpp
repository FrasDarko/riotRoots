/// @file
/// @brief The ground speed over time: how a character speeds up to a run or a walk and stops again.
/// @details For each gait (run, walk):
///
///     speeding up from 0:   v(t) = V A(t / Ta)             0 <= t <= Ta        (A: 0 -> 1)
///     cruising:             v(t) = V                                           (V: the gait's speed)
///     slowing down:         v(t) = V D((t - t0) / Td)      t0 <= t <= t0 + Td  (D: 1 -> 0)
///
/// A and D are cubic Béziers in the unit square (`math::UnitCurve`), drawn in an editor. The walk's
/// default is the sprint start's exponential (Furusawa, Hill & Parkinson 1927): v = V (1 - e^(-t/tau)),
/// normalised to reach V at Ta, k = Ta / tau its sharpness; the stop mirrors it. The run's default is an
/// S-shaped speed-up and a stop whose braking is eased in.
///
/// No clock is kept. A change of input midway (let go while speeding up, a turn-around, walk -> run)
/// goes on from where the current speed lies on the curve: u = A^-1(v / V), then v = V A(u + dt / Ta).
/// So the curve holds from any start, and walk -> run joins the run's curve at the walk speed's point.
/// Speeds are in the caller's unit per second (the body uses game units); times are seconds.
///
/// @code
///   using namespace prkos::platformer;
///   SpeedCurves curves;                                    // the default profiles
///   SpeedPoint where;                                      // where the last step was on its curve
///   double v = 0;
///   v = curves.step(v, /*target=*/240, 1.0 / 120, {240, 35}, /*walking=*/false, where);
///
///   SpeedProfiles edited = curves.profiles();              // an editor changes a handle, then rebuilds
///   edited.run.rise = speedCurvePresets()[1].rising;
///   curves = SpeedCurves(edited);
/// @endcode
#pragma once
#include "prkos/math/unitCurve.hpp"
#include "prkos/motion/platformer/curvePreset.hpp"

#include <optional>
#include <span>

namespace prkos::platformer {

/// @brief The two ways of going along the ground that have a speed curve.
enum class Gait { Run, Walk };

/// @brief One gait's curve: the times of its two parts and their shapes.
struct SpeedProfile {
    double riseSeconds;          ///< Ta: from a stand to the gait's speed, s.
    double stopSeconds;          ///< Td: from the gait's speed to a stand, s.
    math::UnitCurveHandles rise; ///< A's handles (a part from 0 to 1).
    math::UnitCurveHandles stop; ///< D's handles (a part from 1 to 0).
};

/// @brief The exponential v = 1 - e^(-k u), normalised to the unit square, as Bézier handles (its end
/// tangents; the first handle shortened to stay in the square).
/// @param sharpness k = Ta / tau. Towards 0 it is a straight line (a constant acceleration); 8 is abrupt.
/// @param falling The mirrored stop (hardest braking at once, easing into the stand).
math::UnitCurveHandles exponentialCurve(double sharpness, bool falling);

/// @brief The profiles of both gaits, with the defaults the movement was tuned at.
struct SpeedProfiles {
    /// The run: a speed-up slow, fast, slow over 0.24 s; the stop's start eased, 0.14 s.
    SpeedProfile run{0.24, 0.14, {0.42, 0, 0.424, 1}, {0.485, 0.074, 2.0 / 3, 0.052}};
    /// The walk: the exponential of sharpness 3 both ways, 0.15 s up and 0.1 s down.
    SpeedProfile walk{0.15, 0.1, exponentialCurve(3, false), exponentialCurve(3, true)};
};

/// @brief The preset shapes of the speed curves' editor: Linear (constant acceleration), Exp 2, Exp 4,
/// Exp 8 (the exponential, sharper and sharper), S (slow, fast, slow). Keys: `linear`, `exp2`, `exp4`,
/// `exp8`, `smooth`.
std::span<const CurvePreset> speedCurvePresets();

/// @brief The speeds the two gaits cruise at, in the unit `SpeedCurves::step` is called with.
struct GaitSpeeds {
    double run;
    double walk;
};

/// @brief Where a step left the speed on its curve: what an editor draws as the live point.
struct SpeedPoint {
    /// Which part of the curve the speed is on.
    enum class Part { Idle, SpeedUp, Cruise, Stop };
    Gait gait = Gait::Run; ///< The gait whose curve was followed.
    Part part = Part::Idle;
    double u = 0;     ///< Progress through the part, 0..1 (0 when idle or cruising).
    double speed = 0; ///< The unsigned speed after the step.
};

/// @brief The speed curves of both gaits, sampled. Build it when a profile changes, not per frame
/// (four tables, 16 KiB); stepping reads it only and is safe from several threads.
class SpeedCurves {
public:
    SpeedCurves() : SpeedCurves(SpeedProfiles{}) {}
    explicit SpeedCurves(const SpeedProfiles& profiles);

    const SpeedProfiles& profiles() const {
        return profiles_;
    }
    const SpeedProfile& profile(Gait gait) const {
        return gait == Gait::Run ? profiles_.run : profiles_.walk;
    }
    /// @return The sampled speed-up (A) of a gait.
    const math::UnitCurve& rise(Gait gait) const {
        return rise_[index(gait)];
    }
    /// @return The sampled stop (D) of a gait.
    const math::UnitCurve& stop(Gait gait) const {
        return stop_[index(gait)];
    }

    /// @brief The ground speed one step on.
    /// @details Slower than wanted it moves up the speed-up of the gait pressed; faster, down the stop of
    /// the gait it is at (the run's above the walk speed). A turn-around goes down to 0 first. Faster
    /// than the run (off a slope) it comes down at the run's average braking rate. On a flat spot of a
    /// curve it still moves on, by 0.001 a step.
    /// @param speed The signed speed now.
    /// @param target The signed speed wanted (0, or plus or minus a gait's speed).
    /// @param dt The step, s.
    /// @param speeds Both gaits' cruising speeds.
    /// @param walking The walk is the gait pressed.
    /// @param[out] point Where the step left the speed on its curve.
    /// @return The signed speed after the step.
    double step(double speed, double target, double dt, GaitSpeeds speeds, bool walking,
                SpeedPoint& point) const;

    /// @brief A point on an editor's chart of one gait: speed-up, a cruise of `gapSeconds`, stop.
    struct ChartPoint {
        Gait gait;
        double seconds; ///< Along the chart's time axis.
        double speed;   ///< In the unit of `SpeedPoint::speed`.
    };
    /// @brief Where a step's point lies on the chart; nothing while idle.
    /// @param gapSeconds The cruise drawn between the speed-up and the stop (the prototype draws 0.3 s).
    std::optional<ChartPoint> chartPoint(const SpeedPoint& point, double gapSeconds = 0.3) const;

private:
    static constexpr int index(Gait gait) {
        return gait == Gait::Run ? 0 : 1;
    }
    SpeedProfiles profiles_;
    math::UnitCurve rise_[2];
    math::UnitCurve stop_[2];
};

} // namespace prkos::platformer
