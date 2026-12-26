#include "prkos/motion/platformer/jumpCurve.hpp"

#include "prkos/motion/platformer/params.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace prkos::platformer {
namespace {
constexpr std::array<CurvePreset, 4> presets = {{
    {"para",
     "Parabola",
     "constant gravity: the physical jump",
     {1.0 / 3, 2.0 / 3, 2.0 / 3, 1},
     {1.0 / 3, 1, 2.0 / 3, 2.0 / 3}},
    {"hang", "Hang", "a long float at the top", {0.12, 0.62, 0.4, 1}, {0.6, 1, 0.85, 0.45}},
    {"snap",
     "Snappy",
     "fast off the ground, a short top, a hard fall",
     {0.08, 0.7, 0.45, 1},
     {0.3, 1, 0.55, 0.15}},
    {"linear",
     "Linear",
     "constant speed up and down",
     {1.0 / 3, 1.0 / 3, 2.0 / 3, 2.0 / 3},
     {1.0 / 3, 2.0 / 3, 2.0 / 3, 1.0 / 3}},
}};
} // namespace

std::span<const CurvePreset> jumpCurvePresets() {
    return presets;
}

JumpCurves::JumpCurves(const JumpProfiles& profiles)
    : profiles_(profiles),
      rise_{math::UnitCurve(profiles.jump.rise, false), math::UnitCurve(profiles.doubleJump.rise, false)},
      fall_{math::UnitCurve(profiles.jump.fall, true), math::UnitCurve(profiles.doubleJump.fall, true)} {}

JumpState JumpCurves::start(JumpKind kind) const {
    JumpState jump;
    jump.kind = kind;
    jump.rate = 1 / std::max(0.02, profiles_.of(kind).riseSeconds);
    jump.fullHeight = profiles_.heightMetres(kind) * unitsPerMetre;
    return jump;
}

double JumpCurves::heightOf(const JumpState& J) const {
    switch (J.phase) {
    case JumpState::Phase::Rise:
        return J.base + J.scale * J.fullHeight * rise(J.kind).at(J.u);
    case JumpState::Phase::Fall:
        return J.apexHeight * fall(J.kind).at(J.u);
    case JumpState::Phase::Free:
        break;
    }
    return J.height;
}

// The fall from an apex: F's shape over the time a free fall from there would take, sqrt(H' / H) of the
// full fall's. From (nearly) no height the curve is over at once.
void JumpCurves::toFall(JumpState& J, double apexHeight) const {
    J.phase = JumpState::Phase::Fall;
    J.apexHeight = std::max(0.0, apexHeight);
    J.u = 0;
    J.rate = 1 / std::max(0.02, profiles_.of(J.kind).fallSeconds *
                                    std::sqrt(std::max(1e-3, J.apexHeight / J.fullHeight)));
    if (J.apexHeight <= 0.01) {
        J.phase = JumpState::Phase::Free;
    }
}

std::optional<double> JumpCurves::verticalSpeed(JumpState& J, double dt) const {
    if (J.phase == JumpState::Phase::Free) {
        return std::nullopt;
    }
    const double h0 = J.height;
    double rest = dt;
    if (J.phase == JumpState::Phase::Rise) {
        const double du = J.rate * rest;
        if (J.u + du < 1) {
            J.u += du;
            rest = 0;
        } else {
            // The apex falls inside this step: the remainder goes down the fall.
            rest -= (1 - J.u) / J.rate;
            J.u = 1;
            toFall(J, heightOf(J));
        }
    }
    if (J.phase == JumpState::Phase::Fall && rest > 0) {
        const double du = J.rate * rest;
        const math::UnitCurve& T = fall(J.kind);
        if (J.u + du < 1) {
            J.u += du;
            rest = 0;
        } else {
            rest -= (1 - J.u) / J.rate;
            // The speed it ends with: the curve's last slope. Below the take-off's height the box falls
            // on from it.
            J.endSpeed = J.apexHeight * J.rate * (T.at(0.995) - T.at(1)) / 0.005;
            J.phase = JumpState::Phase::Free;
            J.u = 1;
            J.height = -J.endSpeed * rest;
            return (h0 - J.height) / dt + J.push;
        }
    }
    J.height = heightOf(J);
    return (h0 - J.height) / dt + J.push;
}

void JumpCurves::release(JumpState& J, double keeps) const {
    if (J.phase != JumpState::Phase::Rise || J.released || !(keeps < 1)) {
        return;
    }
    J.released = true;
    const double c = std::max(0.05, keeps);
    J.scale *= c * c;
    J.base = J.height - J.scale * J.fullHeight * rise(J.kind).at(J.u);
    J.rate /= c;
}

void JumpCurves::bump(JumpState& J) const {
    if (J.phase == JumpState::Phase::Rise) {
        toFall(J, J.height);
    }
    J.push = std::max(0.0, J.push);
}

JumpFlight JumpCurves::simulate(JumpKind kind, std::optional<double> releaseAtSeconds, double keeps) const {
    JumpState J = start(kind);
    const double dt = 1.0 / 240;
    JumpFlight flight;
    flight.samples.push_back({0, 0});
    double t = 0;
    double apex = 0;
    for (int i = 0; i < 2400 && J.phase != JumpState::Phase::Free; ++i) {
        if (releaseAtSeconds && t >= *releaseAtSeconds) {
            release(J, keeps);
        }
        verticalSpeed(J, dt);
        t += dt;
        apex = std::max(apex, J.height);
        flight.samples.push_back({t, J.height / unitsPerMetre});
    }
    flight.apexMetres = apex / unitsPerMetre;
    flight.landingSpeed = J.endSpeed / unitsPerMetre;
    flight.seconds = t;
    return flight;
}

std::optional<JumpCurves::ChartPoint> JumpCurves::chartPoint(const JumpState& J) const {
    if (J.phase == JumpState::Phase::Free) {
        return std::nullopt;
    }
    const JumpProfile& P = profiles_.of(J.kind);
    const double t =
        J.phase == JumpState::Phase::Rise
            ? J.u * P.riseSeconds
            : P.riseSeconds + J.u * P.fallSeconds * std::sqrt(std::max(1e-3, J.apexHeight / J.fullHeight));
    return ChartPoint{J.kind, t, J.height / unitsPerMetre};
}

} // namespace prkos::platformer
