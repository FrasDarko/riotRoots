#include "play/shot.hpp"

#include "prkos/math/easing.hpp"
#include "prkos/math/quaternion.hpp"
#include "prkos/motion/ballistics/ball.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace seedAndSprocket::play {
namespace {
using prkos::math::Vec2;
using prkos::math::Vec3;
namespace biped = prkos::biped;
constexpr double D2R = std::numbers::pi / 180;

const std::array<Slider<ShotTuning>, 4> shotSliderTable = {{
    slider(&ShotTuning::liftDeg, "liftDeg", "Launch lift", -30, 60, 1, 1, "°"),
    slider(&ShotTuning::shotStepDeg, "shotStepDeg", "Shot angle step", 10, 45, 1, 1, "°"),
    slider(&ShotTuning::reachCm, "reachCm", "Hit reach", 0, 40, 1, 1, "cm"),
    slider(&ShotTuning::pathsDrawnMetres, "pathsDrawnMetres", "Paths drawn", 2, 40, 1, 1, "m"),
}};

const std::array<Slider<TimingTuning>, 6> timingSliderTable = {{
    slider(&TimingTuning::reactMs, "reactMs", "Reaction time", 0, 600, 10, 1, "ms"),
    slider(&TimingTuning::lagMs, "lagMs", "System delay", 0, 150, 5, 1, "ms"),
    wholeSlider(&TimingTuning::levels, "levels", "Ways", 0, 4, ""),
    slider(&TimingTuning::bandMs, "bandMs", "Shortest way", 60, 250, 10, 1, "ms"),
    slider(&TimingTuning::waitSeconds, "waitSeconds", "Wait at the load", 0.1, 0.6, 0.05, 1, "s"),
    slider(&TimingTuning::waitMaxSeconds, "waitMaxSeconds", "Stretched up to", 0.1, 0.6, 0.05, 1, "s"),
}};

const std::array<Toggle<TimingTuning>, 4> timingToggleTable = {{
    {&TimingTuning::discrete, "discrete", "Discrete aiming"},
    {&TimingTuning::mid, "mid", "Way drawn mid-release"},
    {&TimingTuning::ghosts, "ghosts", "Every way drawn"},
    {&TimingTuning::click, "click", "Click as the way changes"},
}};

// (the prototype's LEVELS, by the count)
constexpr std::array<int, 1> levels1{0};
constexpr std::array<int, 2> levels2{1, -1};
constexpr std::array<int, 3> levels3{1, 0, -1};
constexpr std::array<int, 4> levels4{2, 1, 0, -1};
} // namespace

std::span<const Slider<ShotTuning>> shotSliders() {
    return shotSliderTable;
}
std::span<const Slider<TimingTuning>> timingSliders() {
    return timingSliderTable;
}
std::span<const Toggle<TimingTuning>> timingToggles() {
    return timingToggleTable;
}

void applyTimingPreset(TimingTuning& t, TimingPreset preset) {
    switch (preset) {
    case TimingPreset::Lenient:
        t.levels = 0;
        t.bandMs = 170;
        t.waitSeconds = 0.4;
        t.waitMaxSeconds = 0.6;
        t.ghosts = true;
        t.click = true;
        break;
    case TimingPreset::Standard:
        t.levels = 0;
        t.bandMs = 120;
        t.waitSeconds = 0.3;
        t.waitMaxSeconds = 0.45;
        t.ghosts = true;
        t.click = false;
        break;
    case TimingPreset::Demanding:
        t.levels = 4;
        t.waitSeconds = 0.3;
        t.ghosts = false;
        t.click = false;
        break;
    }
}

std::string_view timingPresetName(TimingPreset preset) {
    switch (preset) {
    case TimingPreset::Lenient:
        return "Lenient";
    case TimingPreset::Standard:
        return "Standard";
    case TimingPreset::Demanding:
        return "Demanding";
    }
    return "";
}

std::string_view timingPresetText(TimingPreset preset) {
    switch (preset) {
    case TimingPreset::Lenient:
        return "three ways (four in a slow lob) of 170 ms or more, the wait stretched for them up to 0.6 s: "
               "picked "
               "comfortably by timing, and by reacting with a lead the test measured; the strike can come "
               "well "
               "after the release; a click at each change.";
    case TimingPreset::Standard:
        return "three or four ways of 120 ms or more - the shortest one seeing it can still correct -, the "
               "wait "
               "stretched up to 0.45 s for a fast pitch; every way and the window's bar drawn.";
    case TimingPreset::Demanding:
        return "always four ways in the 0.3 s wait's window, ~80-100 ms each for a 12 m pitch, only the one "
               "a "
               "release now gives drawn: a learned rhythm.";
    }
    return "";
}

std::span<const int> levelsOf(int n) {
    switch (n) {
    case 1:
        return levels1;
    case 2:
        return levels2;
    case 3:
        return levels3;
    default:
        return levels4;
    }
}

std::optional<double> levelOf(std::optional<double> u, int n) {
    if (!u) {
        return std::nullopt;
    }
    const auto L = levelsOf(n);
    return L[static_cast<std::size_t>(std::min(n - 1, static_cast<int>(std::floor(*u * n))))];
}

std::optional<double> levelAt(std::optional<double> u, int n, bool discrete) {
    if (!u) {
        return std::nullopt;
    }
    if (discrete) {
        return levelOf(u, n);
    }
    const auto L = levelsOf(n);
    return L[0] + (L[static_cast<std::size_t>(n - 1)] - L[0]) * prkos::math::clamp(*u, 0, 1);
}

std::optional<std::array<double, maxLevels + 1>> levelEdges(std::span<const WindowSample> P, double W,
                                                            int n) {
    if (P.size() < 2) {
        return std::nullopt;
    }
    // (a release's place in the window, (Tc - Ta + W) / (Tb - Ta + W), at each sample: where it crosses i /
    // n)
    const auto U = [&](std::size_t j) {
        return std::array<double, 2>{P[j].tSeconds, (P[j].toStart + W) / (P[j].toStart - P[j].toEnd + W)};
    };
    std::array<double, maxLevels + 1> E{};
    for (int i = 0; i <= n; ++i) {
        const double x = static_cast<double>(i) / n;
        std::size_t j = 1;
        while (j < P.size() - 1 && U(j)[1] < x) {
            ++j;
        }
        const auto a = U(j - 1);
        const auto c = U(j);
        E[static_cast<std::size_t>(i)] =
            c[1] != a[1] ? a[0] + (c[0] - a[0]) * (x - a[1]) / (c[1] - a[1]) : c[0];
    }
    return E;
}

std::array<double, maxLevels> levelBands(std::span<const WindowSample> P, double pass, double W, int n) {
    std::array<double, maxLevels> B{};
    if (const auto E = levelEdges(P, W, n)) {
        for (int i = 0; i < n; ++i) {
            B[static_cast<std::size_t>(i)] =
                (*E)[static_cast<std::size_t>(i + 1)] - (*E)[static_cast<std::size_t>(i)];
        }
    } else {
        for (int i = 0; i < n; ++i) {
            B[static_cast<std::size_t>(i)] = (pass + W) / 1.1 / n;
        }
    }
    return B;
}

LevelPlan planLevels(const TimingTuning& T, std::span<const WindowSample> P, double pass) {
    const double W0 = T.waitSeconds;
    const double Wm = std::max(W0, T.waitMaxSeconds);
    const auto ok = [&](double W, int n) {
        const auto B = levelBands(P, pass, W, n);
        double least = B[0];
        for (int i = 1; i < n; ++i) {
            least = std::min(least, B[static_cast<std::size_t>(i)]);
        }
        return least >= T.bandMs / 1000 - 1e-6;
    };
    if (T.levels > 0) {
        return {T.levels, W0};
    }
    if (ok(W0, 4)) {
        return {4, W0};
    }
    if (ok(W0, 3)) {
        return {3, W0};
    }
    if (!ok(Wm, 3)) {
        return {3, Wm};
    }
    double lo = W0;
    double hi = Wm;
    for (int i = 0; i < 12; ++i) {
        const double mid = (lo + hi) / 2;
        if (ok(mid, 3)) {
            hi = mid;
        } else {
            lo = mid;
        }
    }
    return {3, hi};
}

double jsRound(double x) {
    const double r = std::floor(x);
    return x - r >= 0.5 ? r + 1 : r;
}

double wrapDeg(double a) {
    return a - 360 * jsRound(a / 360);
}

int facingOf(const biped::SwingFrame& fr) {
    return prkos::math::rotate(fr.Rh, Vec3{1, 0, 0}).x < 0 ? -1 : 1;
}

double angleAbout(Vec3 p, Vec3 c, int f, const prkos::math::ObliqueProjection& proj) {
    const Vec2 P = proj.project(p);
    const Vec2 C = proj.project(c);
    return std::atan2(C.y - P.y, f * (P.x - C.x)) / D2R;
}

biped::SwingFrame batFrame(const biped::SwingFrame& fr, Vec2 d, Vec2 v) {
    biped::SwingFrame out = fr;
    out.v = Vec3{v.x, v.y, 0};
    out.C0 = Vec3{fr.C0.x + d.x, fr.C0.y + d.y, fr.C0.z};
    return out;
}

double liftedAim(const ShotTuning& s, double a) {
    return a + s.liftDeg * std::cos(a * D2R);
}

Vec2 shotDirection(const ShotRules& r, double k, int f) {
    const double a = (liftedAim(r.shot, r.swing.aim.fwd) + k * r.shot.shotStepDeg) * D2R;
    return {f * std::cos(a), -std::sin(a)};
}

double shotSpeed(const ShotRules& r, Vec2 d, double cS, double vHer, double vPod) {
    const auto& V = r.shot.batSpeed;
    return prkos::ballistics::exitSpeed(std::max(0.0, (V[0] + (V[1] - V[0]) * cS) * r.tempo + vHer * d.x),
                                        jsRound(vPod), r.batEfficiency);
}

double planAngle(const ShotRules& r, const biped::StrikePlan& plan, const biped::SwingFrame& fr) {
    const biped::SwingFrame F = batFrame(fr, {0, 0}, {0, 0});
    const Vec3 cop = biped::swingPlanBat(r.body, r.swing, plan, plan.D + plan.Tc, F).cop;
    return angleAbout(cop, F.C0, facingOf(fr), r.projection);
}

Shot shot(const ShotRules& r, const biped::StrikePlan& plan, const biped::SwingFrame& fr, Vec2 hit, Vec3 c,
          double vHer, double vPod, std::optional<double> lv) {
    const int f = facingOf(fr);
    const double th0 = liftedAim(r.shot, r.swing.aim.fwd);
    const double th = liftedAim(r.shot, plan.frame) +
                      prkos::math::clamp(
                          wrapDeg(angleAbout({hit.x, hit.y, 0}, c, f, r.projection) - planAngle(r, plan, fr)),
                          -r.shot.leanDeg, r.shot.leanDeg);
    const double kt = (th - th0) / r.shot.shotStepDeg;
    const double k = lv ? *lv
                        : prkos::math::clamp(r.timing.discrete ? jsRound(kt) : kt, r.shot.lowestLevel,
                                             r.shot.highestLevel);
    const Vec2 d = shotDirection(r, k, f);
    return {d, k, shotSpeed(r, d, plan.cS, vHer, vPod)};
}

} // namespace seedAndSprocket::play
