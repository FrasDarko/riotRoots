#include "prkos/motion/biped/quality.hpp"

#include "prkos/math/vector.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

namespace prkos::biped {

using math::Vec3;

double sparc(std::span<const double> speed, double dtSeconds, double cutoffHz, double threshold) {
    const double fc = cutoffHz == 0 ? 20 : cutoffHz;
    const double thr = threshold == 0 ? 0.05 : threshold;
    std::size_t n = 1;
    while (n < speed.size() * 4) {
        n <<= 1;
    }
    std::vector<double> re(n, 0.0);
    std::vector<double> im(n, 0.0);
    for (std::size_t i = 0; i < speed.size(); ++i) {
        re[i] = speed[i];
    }
    // Radix-2 FFT.
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double a = -2 * std::numbers::pi / static_cast<double>(len);
        const double wr = std::cos(a);
        const double wi = std::sin(a);
        for (std::size_t i = 0; i < n; i += len) {
            double cr = 1;
            double ci = 0;
            for (std::size_t k = 0; k < len / 2; ++k) {
                const double ur = re[i + k];
                const double ui = im[i + k];
                const double vr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci;
                const double vi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
                re[i + k] = ur + vr;
                im[i + k] = ui + vi;
                re[i + k + len / 2] = ur - vr;
                im[i + k + len / 2] = ui - vi;
                const double t = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = t;
            }
        }
    }
    const double df = 1 / (static_cast<double>(n) * dtSeconds);
    const std::size_t kmax = std::min(n / 2, static_cast<std::size_t>(std::floor(fc / df)));
    const double m0raw = std::hypot(re[0], im[0]);
    const double m0 = m0raw == 0 || std::isnan(m0raw) ? 1 : m0raw;
    std::vector<double> mag;
    for (std::size_t k = 0; k <= kmax; ++k) {
        mag.push_back(std::hypot(re[k], im[k]) / m0);
    }
    std::size_t last = 0;
    for (std::size_t k = 0; k <= kmax; ++k) {
        if (mag[k] >= thr) {
            last = k;
        }
    }
    const double span = static_cast<double>(last) * df;
    double s = 0;
    for (std::size_t k = 1; k <= last; ++k) {
        s -= std::hypot(df / (span != 0 ? span : 1), mag[k] - mag[k - 1]);
    }
    return s;
}

double ldlj(std::span<const double> speed, double dtSeconds) {
    const std::size_t n = speed.size();
    const double total = static_cast<double>(n) * dtSeconds;
    double peak = 0;
    for (const double v : speed) {
        peak = std::max(peak, std::abs(v));
    }
    if (n < 5 || peak < 1e-9) {
        return 0;
    }
    double jerk = 0;
    for (std::size_t i = 1; i + 1 < n; ++i) {
        const double a2 = (speed[i + 1] - 2 * speed[i] + speed[i - 1]) / (dtSeconds * dtSeconds);
        jerk += a2 * a2 * dtSeconds;
    }
    return -std::log(std::max(1e-12, total * total * total / (peak * peak) * jerk));
}

std::optional<double> terrainHeightCm(Terrain terrain, double x) {
    switch (terrain) {
    case Terrain::Flat:
        return 0.0;
    case Terrain::Steps: {
        static constexpr double heights[12] = {0, -10, -30, -15, 10, 0, -20, -5, 15, 5, -12, 0};
        const double i = std::floor(std::max(0.0, x) / 137);
        return heights[static_cast<std::size_t>(std::fmod(i, 12))];
    }
    case Terrain::Slopes: {
        static constexpr double angles[9] = {0, 10, 20, -20, -10, 25, -25, 15, 0};
        const double seg = 180;
        const double toRad = std::numbers::pi / 180;
        double y = 0;
        std::size_t i = 0;
        double xx = std::max(0.0, x);
        for (; xx > seg; xx -= seg, ++i) {
            y -= std::tan(angles[i % 9] * toRad) * seg;
        }
        return y - std::tan(angles[i % 9] * toRad) * xx;
    }
    case Terrain::Bumps:
        return 2.5 * std::sin(x / 23) + 1.5 * std::sin(x / 7.3 + 1) - 4;
    case Terrain::Gaps: {
        const double m = std::fmod(std::fmod(x, 113) + 113, 113);
        return m > 95 ? std::nullopt : std::optional(0.0);
    }
    }
    return std::nullopt;
}

QualityReport gaitScenario(const Body& body, const Tuning& tuning, const QualityScenario& scenario) {
    const double unitsPerCm = body.unitsPerCm();
    const double dt = 1.0 / 120;
    const Cheat cheat{10, 20, 25};
    const SolveOptions options{.cheat = cheat};
    const double v0 = scenario.fromMs;
    const double v1 = scenario.toMs;
    const double acc = scenario.accelerationMs2;
    const bool hasGround = scenario.ground.has_value();
    // The ground in world units: x in units -> y in units (none in a gap).
    const auto gr = [&](double xu) -> std::optional<double> {
        const std::optional<double> g = (*scenario.ground)(xu / unitsPerCm);
        return g ? std::optional(*g * unitsPerCm) : std::nullopt;
    };
    const auto boxY = [&](double xu) {
        double m = std::numeric_limits<double>::infinity();
        for (double d = -9; d <= 9; d += 0.5) {
            const std::optional<double> g = gr(xu + d);
            if (g) {
                m = std::min(m, *g);
            }
        }
        return std::isinf(m) ? 0.0 : m;
    };
    const auto below = [&](Vec3 pt) -> std::optional<double> {
        return hasGround ? gr(pt.x) : std::optional(0.0);
    };
    // The depth of a point: the vertical depth, or the horizontal distance to where the ground is below the
    // point if that is shorter (a point grazing the corner of a step is not "deep").
    const auto depth = [&](Vec3 pt) {
        const std::optional<double> g = below(pt);
        if (!g || pt.y <= *g) {
            return g ? pt.y - *g : 0.0;
        }
        const double dv = pt.y - *g;
        for (double d = 0.25 * unitsPerCm; d < dv; d += 0.25 * unitsPerCm) {
            for (const double sx : {-1.0, 1.0}) {
                const std::optional<double> h = hasGround ? gr(pt.x + sx * d) : std::optional(0.0);
                if (!h || *h >= pt.y) {
                    return d;
                }
            }
        }
        return dv;
    };
    enum class Phase { Accelerate, Cruise, Brake, End };
    double x = 0;
    double v = v0;
    Phase phase = Phase::Accelerate;
    double cruised = 0;
    struct Previous {
        std::array<Vec3, 2> ankle;
        double pelvisY = 0;
    };
    std::optional<Previous> prev;
    QualityReport out;
    struct Pivot {
        FootPivot key = FootPivot::None;
        Vec3 point{};
    };
    std::array<std::optional<Pivot>, 2> pivot;
    GaitState state;
    std::vector<double> vy;
    for (int i = 0; i < 120 * 12; ++i) {
        if (phase == Phase::Accelerate) {
            v = std::min(v1, v + acc * dt);
            if (v >= v1) {
                phase = Phase::Cruise;
            }
        } else if (phase == Phase::Cruise) {
            cruised += dt;
            if (cruised >= scenario.cruiseSeconds) {
                phase = Phase::Brake;
            }
        } else if (phase == Phase::Brake) {
            v = std::max(v0, v - acc * dt);
            if (v <= v0) {
                phase = Phase::End;
            }
        } else {
            break;
        }
        const double vu = v * 100 * unitsPerCm;
        x += vu * dt;
        GaitInput input = scenario.input;
        input.x = x;
        input.y = hasGround ? boxY(x) : 0;
        const auto groundQuery = [&](double gx, double) { return gr(gx); };
        if (hasGround) {
            input.ground = GroundQuery(groundQuery);
        }
        input.vx = vu;
        input.dtSeconds = dt;
        input.yawDeg = 0;
        input.cheat = cheat;
        const Solved r = solve(body, gait(body, tuning, state, input), options);
        ++out.frames;
        std::array<Vec3, 2> ankle{};
        for (const Side s : sides) {
            const std::size_t si = index(s);
            const GaitFoot& f = state.feet[si];
            const FootPivot key = f.pivot;
            const Point which = key == FootPivot::Heel  ? sided(HeelR, s)
                                : key == FootPivot::Tip ? sided(TipR, s)
                                                        : sided(BallR, s);
            const Vec3 pt = r.points[static_cast<std::size_t>(which)];
            if (f.stance) {
                if (!pivot[si] || pivot[si]->key != key) {
                    pivot[si] = Pivot{key, pt};
                } else {
                    out.drift = std::max(out.drift, math::length(pt - pivot[si]->point) / unitsPerCm);
                }
                const std::optional<double> g = below(pt);
                if (g) {
                    out.hover = std::max(out.hover, (*g - pt.y) / unitsPerCm);
                }
            } else {
                pivot[si] = std::nullopt;
            }
            for (const Point p : {sided(HeelR, s), sided(BallR, s), sided(TipR, s)}) {
                out.penetration =
                    std::max(out.penetration, depth(r.points[static_cast<std::size_t>(p)]) / unitsPerCm);
            }
            const Vec3 shankEnd = r.bones[static_cast<std::size_t>(sided(ShankR, s))].end;
            ankle[si] = shankEnd;
            if (f.ankle) {
                out.ikMiss = std::max(out.ikMiss, math::length(shankEnd - *f.ankle) / unitsPerCm);
            }
            // Pops: an ankle that moves more in one frame than the body's speed plus a swing allowance (4 x
            // the speed) explains.
            if (prev) {
                const double d = math::length(shankEnd - prev->ankle[si]) / unitsPerCm;
                const double allow = 5 * v * 100 * dt + 1;
                if (d - allow > out.pop) {
                    out.pop = d - allow;
                    out.popAt = i * dt;
                }
            }
        }
        const double pelvisY = r.bones[Pelvis].start.y;
        vy.push_back(prev ? (pelvisY - prev->pelvisY) / unitsPerCm / dt : 0);
        prev = Previous{ankle, pelvisY};
    }
    std::vector<double> speed;
    for (std::size_t i = 1; i < vy.size(); ++i) {
        speed.push_back(std::abs(vy[i]));
    }
    out.pelvisLdlj = ldlj(std::span<const double>(vy).subspan(1), dt);
    out.pelvisSparc = sparc(speed, dt, 20);
    return out;
}

} // namespace prkos::biped
