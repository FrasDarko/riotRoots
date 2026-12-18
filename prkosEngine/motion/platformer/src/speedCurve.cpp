#include "prkos/motion/platformer/speedCurve.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace prkos::platformer {
namespace {
// JavaScript's Math.sign for finite numbers: 0 for either zero.
double sign(double v) {
    return v > 0 ? 1.0 : v < 0 ? -1.0 : 0.0;
}

std::array<CurvePreset, 5> makePresets() {
    return {{
        {"linear",
         "Linear",
         "constant acceleration",
         {1.0 / 3, 1.0 / 3, 2.0 / 3, 2.0 / 3},
         {1.0 / 3, 2.0 / 3, 2.0 / 3, 1.0 / 3}},
        {"exp2", "Exp 2", "exponential, k = 2", exponentialCurve(2, false), exponentialCurve(2, true)},
        {"exp4", "Exp 4", "exponential, k = 4", exponentialCurve(4, false), exponentialCurve(4, true)},
        {"exp8", "Exp 8", "exponential, k = 8: very abrupt", exponentialCurve(8, false),
         exponentialCurve(8, true)},
        {"smooth", "S", "slow - fast - slow", {0.42, 0, 0.58, 1}, {0.42, 1, 0.58, 0}},
    }};
}
} // namespace

math::UnitCurveHandles exponentialCurve(double sharpness, bool falling) {
    const double k = sharpness;
    const double e = std::exp(-k);
    const double s0 = k / (1 - e);     // the slope at the start
    const double s1 = k * e / (1 - e); // and at the end
    const double h = std::min(1.0 / 3, 1 / s0);
    return falling ? math::UnitCurveHandles{h, 1 - h * s0, 2.0 / 3, s1 / 3}
                   : math::UnitCurveHandles{h, h * s0, 2.0 / 3, 1 - s1 / 3};
}

std::span<const CurvePreset> speedCurvePresets() {
    static const std::array<CurvePreset, 5> presets = makePresets();
    return presets;
}

SpeedCurves::SpeedCurves(const SpeedProfiles& profiles)
    : profiles_(profiles),
      rise_{math::UnitCurve(profiles.run.rise, false), math::UnitCurve(profiles.walk.rise, false)},
      stop_{math::UnitCurve(profiles.run.stop, true), math::UnitCurve(profiles.walk.stop, true)} {}

double SpeedCurves::step(double speed, double target, double dt, GaitSpeeds speeds, bool walking,
                         SpeedPoint& point) const {
    const double s = sign(speed) != 0 ? sign(speed) : sign(target);
    const double a = std::abs(speed);
    const double want = target * s > 0 ? std::abs(target) : 0; // a turn-around: down to 0 first
    const auto speedOf = [&](Gait gait) { return gait == Gait::Run ? speeds.run : speeds.walk; };
    double out = a;
    if (a < want - 1e-6) {
        // Speeding up: on from where the speed lies on the pressed gait's curve.
        const Gait g = walking ? Gait::Walk : Gait::Run;
        const double V = speedOf(g);
        const math::UnitCurve& T = rise(g);
        const double u = std::min(1.0, T.inverse(a / V) + dt / std::max(1e-4, profile(g).riseSeconds));
        out = std::min(want, V * T.at(u));
        if (out <= a) {
            out = std::min(want, a + 1e-3); // a flat spot of the curve: it still moves on
        }
        point.gait = g;
        point.part = SpeedPoint::Part::SpeedUp;
        point.u = u;
    } else if (a > want + 1e-6) {
        // Slowing down: the stop of the gait the speed is at.
        const Gait g = a > speeds.walk + 1e-6 ? Gait::Run : Gait::Walk;
        const double V = speedOf(g);
        const SpeedProfile& P = profile(g);
        const math::UnitCurve& T = stop(g);
        double u = 0;
        if (a > V) {
            // Faster than the gait's speed (off a slope): its average braking rate.
            out = std::max(want, a - V / std::max(1e-4, P.stopSeconds) * dt);
        } else {
            u = std::min(1.0, T.inverse(a / V) + dt / std::max(1e-4, P.stopSeconds));
            out = std::max(want, V * T.at(u));
            if (out >= a) {
                out = std::max(want, a - 1e-3);
            }
        }
        point.gait = g;
        point.part = SpeedPoint::Part::Stop;
        point.u = u;
    } else {
        point.gait = walking ? Gait::Walk : Gait::Run;
        point.part = want > 0 ? SpeedPoint::Part::Cruise : SpeedPoint::Part::Idle;
        point.u = 0;
    }
    point.speed = out;
    return s * out;
}

std::optional<SpeedCurves::ChartPoint> SpeedCurves::chartPoint(const SpeedPoint& point,
                                                               double gapSeconds) const {
    if (point.part == SpeedPoint::Part::Idle) {
        return std::nullopt;
    }
    const SpeedProfile& P = profile(point.gait);
    const double t = point.part == SpeedPoint::Part::SpeedUp ? point.u * P.riseSeconds
                     : point.part == SpeedPoint::Part::Stop
                         ? P.riseSeconds + gapSeconds + point.u * P.stopSeconds
                         : P.riseSeconds + gapSeconds / 2;
    return ChartPoint{point.gait, t, point.speed};
}

} // namespace prkos::platformer
