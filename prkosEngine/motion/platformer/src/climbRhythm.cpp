#include "prkos/motion/platformer/climbRhythm.hpp"

#include "prkos/math/easing.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::platformer {
namespace {
constexpr int n = ClimbRhythm::intervals;
constexpr double pi = std::numbers::pi;

// The von Mises bump at step fraction tau: 1 at the push's place c, sharper for a larger kappa.
double bump(double tau, double c, double kappa) {
    return std::exp(kappa * (std::cos(2 * pi * (tau - c)) - 1));
}
// Its mean over a step (e^-kappa I0(kappa)), summed on the table's grid.
double meanOf(double kappa) {
    double s = 0;
    for (int i = 0; i < n; ++i) {
        s += bump(static_cast<double>(i) / n, 0, kappa);
    }
    return s / n;
}
// A table read at step fraction t, linear between its points.
double grid(const std::array<double, n + 1>& A, double t) {
    const double x = t * n;
    const int i = std::max(0, std::min(n - 1, static_cast<int>(std::floor(x))));
    const double f = x - i;
    return A[i] + (A[i + 1] - A[i]) * f;
}
double wrap(double x) {
    return x - std::floor(x);
}

constexpr std::array<ClimbRhythmPreset, 5> presets = {{
    {"bound", "Bound", "the push through the stance, fastest at the toe-off, slowest at the touchdown", 0.4,
     0.5, 1.5},
    {"relaxed", "Relaxed", "the default: an easy push in the single stance", 0.45, 0.55, 1.2},
    {"smooth", "Smooth", "a gentle surge", 0.45, 0.75, 1.0},
    {"rest", "Rest step",
     "a short push after the touchdown, nearly still between: the mountaineer's rest step", 0.25, 0.08, 6.0},
    {"even", "Even", "a constant speed", std::nullopt, 1.0, std::nullopt},
}};
} // namespace

ClimbRhythmParams ClimbRhythmPreset::applied(ClimbRhythmParams params) const {
    if (pushPhase) {
        params.pushPhase = *pushPhase;
    }
    if (betweenShare) {
        params.betweenShare = *betweenShare;
    }
    if (sharpness) {
        params.sharpness = *sharpness;
    }
    return params;
}

std::span<const ClimbRhythmPreset> climbRhythmPresets() {
    return presets;
}

ClimbRhythm::ClimbRhythm(const ClimbRhythmParams& params) : params_(params) {
    const ClimbRhythmParams& P = params_;
    bumpMean_ = meanOf(P.sharpness);
    for (int i = 0; i <= n; ++i) {
        speed_[i] = P.betweenShare + (1 - P.betweenShare) *
                                         bump(static_cast<double>(i) / n, P.pushPhase, P.sharpness) /
                                         bumpMean_;
    }
    // The cumulative by the trapezium rule, then normalised so that a step covers exactly 1.
    distance_[0] = 0;
    for (int i = 1; i <= n; ++i) {
        distance_[i] = distance_[i - 1] + (speed_[i - 1] + speed_[i]) / 2 / n;
    }
    const double total = distance_[n];
    for (int i = 0; i <= n; ++i) {
        distance_[i] /= total;
    }
}

double ClimbRhythm::speedShare(double phase) const {
    return grid(speed_, wrap(2 * phase));
}

double ClimbRhythm::distanceShare(double phase) const {
    const double steps = std::floor(2 * phase);
    const double t = 2 * phase - steps;
    return (steps + grid(distance_, t)) / 2;
}

double ClimbRhythm::ahead(double phase, double phaseSpan) const {
    return distanceShare(phase + phaseSpan) - distanceShare(phase);
}

double ClimbRhythm::phaseAt(double share) const {
    double lo = 0;
    double hi = 1;
    for (int i = 0; i < 40; ++i) {
        const double mid = (lo + hi) / 2;
        if (distanceShare(mid) < share) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return (lo + hi) / 2;
}

double ClimbRhythm::peak() const {
    return params_.betweenShare + (1 - params_.betweenShare) / bumpMean_;
}

double ClimbRhythm::push(double phase) const {
    const double pk = peak();
    return pk > 1 + 1e-3 ? (speedShare(phase) - 1) / (pk - 1) : 0;
}

double ClimbRhythm::trough() const {
    return params_.betweenShare + (1 - params_.betweenShare) * std::exp(-2 * params_.sharpness) / bumpMean_;
}

double ClimbRhythm::pushShare(double speed) const {
    return 1 - math::smoothstep((speed / params_.steadySpeed - 1) / 1.5);
}

ClimbRhythm::Cycle ClimbRhythm::cycle(double speed, double average, std::optional<double> legRoomCm) const {
    const double V = std::max(0.05, average);
    const double u = std::max(0.0, speed);
    const double steady = std::min(1.0, params_.steadySpeed / std::max(0.05, u));
    double duty = params_.duty * std::pow(steady, 0.75);
    // Off the average speed the steps are longer and quicker both: the length goes with sqrt(u / V).
    const double L0 = 100 * V * params_.cycleSeconds * std::max(0.3, std::sqrt(u / V));
    // A stance covers at most the leg's room less its margins (2 cm at the bottom, the gap at the top,
    // 2 to spare: 16 cm), and at least 15 cm.
    double Lc = L0;
    if (legRoomCm) {
        const double push = pushShare(u);
        const auto covered = [&] { return std::max(0.05, duty + (ahead(0, duty) - duty) * push); };
        const double most = std::max(15.0, *legRoomCm - 16) / L0;
        if (covered() > most) {
            duty = std::max(params_.duty * std::pow(steady, 1.25), duty * most / covered());
            Lc = L0 * std::min(1.0, most / covered());
        }
    }
    return {Lc, u * 100 / Lc, duty};
}

double ClimbRhythm::sharpnessForPeak(double betweenShare, double peak) {
    // The peak grows with kappa: bisection on a logarithmic scale.
    double lo = 0.01;
    double hi = 40;
    for (int i = 0; i < 40; ++i) {
        const double mid = std::sqrt(lo * hi);
        if (betweenShare + (1 - betweenShare) / meanOf(mid) < peak) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return std::sqrt(lo * hi);
}

double ClimbRhythm::betweenShareForTrough(double trough) const {
    const double q = std::exp(-2 * params_.sharpness) / bumpMean_;
    return std::max(0.0, std::min(1.0, (trough - q) / (1 - q)));
}

} // namespace prkos::platformer
