// The numbers of the traces (traces.hpp).
#include "prkos/procgen/terrainContact/traces.hpp"

#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::terrainContact {
namespace {
using terrain::core::clamp;
using terrain::core::lerp;
using terrain::core::smoothstep;
namespace visual = terrain::visual;

std::int32_t after(std::int32_t i) { // the next lattice index, wrapping
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(i) + 1u);
}
double fade(double t) {
    return t * t * (3 - 2 * t);
}
} // namespace

Geology geologyAt(const terrain::scene::Scene& scene, double x, double y, double edgeM) {
    const visual::WorldFrame frame{scene.visual.originM[0], scene.visual.originM[1]};
    const visual::BedSample bed = scene.bedding.at(frame.xUnits(x), frame.yUnits(y));
    const bool layered = bed.surface >= 0;
    Geology g;
    g.hardness = visual::hardAt(scene.noiseSeed, layered ? bed.bedHardness : 0.5, x, y);
    g.boundaryM = layered ? bed.boundaryDistance : 1e9;
    g.wet = clamp(0.65 * visual::N(scene.noiseSeed, x / 9, y / 9, visual::VisualChannels::wet) +
                      0.35 * smoothstep(0.05, 0.65, edgeM),
                  0, 1);
    g.s = layered ? bed.s : x;
    g.t = layered ? bed.t : y;
    return g;
}

double upOf(double normalY) {
    return -normalY <= 0.45 ? 0 : smoothstep(0.45, 0.92, -normalY);
}
double band(double d, double w) {
    return 1 - smoothstep(0, w, d);
}
double retreatLimit(Joint joint, double thicknessM) {
    return std::min({weightsOf(joint).edgeM, 0.30 * thicknessM, std::max(0.0, thicknessM - 0.12)});
}

Traces::Traces(std::uint32_t noiseSeed) : seed(visual::mix32(noiseSeed ^ 0xC06A21u)) {}

double Traces::noise(Point3 p, double size, std::uint32_t channel) const {
    const double x = p.x / size, y = p.y / size, z = p.z / size;
    const double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    const std::int32_t ix = visual::latticeIndex(fx), iy = visual::latticeIndex(fy),
                       iz = visual::latticeIndex(fz), jx = after(ix), jy = after(iy);
    const double wx = fade(x - fx), wy = fade(y - fy), wz = fade(z - fz);
    double plane[2];
    for (int k = 0; k < 2; k++) {
        const std::uint32_t s = visual::mix32(seed ^ static_cast<std::uint32_t>(k ? after(iz) : iz));
        const double a = visual::U(s, ix, iy, channel), b = visual::U(s, jx, iy, channel),
                     c = visual::U(s, ix, jy, channel), d = visual::U(s, jx, jy, channel);
        const double top = a + (b - a) * wx, bottom = c + (d - c) * wx;
        plane[k] = top + (bottom - top) * wy;
    }
    return plane[0] + (plane[1] - plane[0]) * wz;
}
double Traces::cell(std::int32_t x, std::int32_t y, std::uint32_t channel) const {
    return visual::U(seed, x, y, channel);
}
double Traces::gate(Point3 p) const {
    return smoothstep(0.31, 0.57, 0.68 * noise(p, 1.35, 101) + 0.32 * noise(p, 0.36, 102));
}
double Traces::grain(const Geology& rock) const {
    return visual::N(seed, rock.s / 0.43, rock.t / 0.095, 103);
}
double Traces::weak(const Geology& rock, double grainThere) const {
    const double bed = 1 - smoothstep(0.012, 0.095, rock.boundaryM);
    return clamp(0.52 * (1 - rock.hardness) + 0.28 * bed + 0.20 * grainThere, 0, 1);
}

Amounts Traces::at(Point3 p, const Geology& rock, double d, Joint joint, bool onRock) const {
    Amounts a;
    if (!(d < reachM)) {
        return a;
    }
    const Weights k = weightsOf(joint);
    const double open = gate(p) * (joint == Joint::Anchor ? band(d, 0.18) : 1);
    if (open <= 0) {
        return a;
    }
    const double wm = lerp(0.05, 0.25, noise(p, 0.61, 107));
    if (d < wm) {
        a.minerals = clamp(k.minerals * open * band(d, wm) * (0.30 + 0.70 * rock.wet) *
                               smoothstep(0.32, 0.69, noise(p, 0.17, 109)),
                           0, 1);
    }
    if (!onRock) {
        return a;
    }
    const double wi = lerp(0.15, 0.60, noise(p, 0.61, 104)), we = lerp(0.10, 0.50, noise(p, 0.61, 106));
    if (d < wi || d < we) {
        const double g = grain(rock), soft = weak(rock, g);
        a.excavation =
            clamp(k.excavation * open * band(d, wi) * (0.35 + 0.65 * soft) * smoothstep(0.22, 0.62, g), 0, 1);
        a.erosion =
            clamp(k.erosion * open * band(d, we) * soft * smoothstep(0.20, 0.66, noise(p, 0.31, 108)), 0, 1);
    }
    return a;
}

double Traces::sediment(Point3 p, double d, Joint joint, const Receiver& r) const {
    const double k = weightsOf(joint).sediment;
    if (!(d < reachM) || k <= 0 || r.up <= 0 || r.feed <= 0) {
        return 0;
    }
    const double ws = lerp(0.20, 0.80, noise(p, 0.61, 105));
    if (d >= ws) {
        return 0;
    }
    const double wedge = joint == Joint::Foundation ? band(d, 0.35) : 1;
    return clamp(k * gate(p) * band(d, ws) * r.up * r.feed * (0.30 + 0.70 * r.pocket) * wedge *
                     smoothstep(0.22, 0.58, noise(p, 0.24, 110)),
                 0, 1);
}

double Traces::force(Point3 p, Joint joint, double weakThere) const {
    const double n = 0.68 * noise(p, 2.6, 130) + 0.32 * noise(p, 0.9, 131);
    return clamp(
        weightsOf(joint).force * (0.06 + 0.94 * smoothstep(0.40, 0.56, n)) * (0.80 + 0.45 * weakThere), 0, 1);
}
double Traces::breakZone(Point3 p, double force) const {
    return force < 0.05 ? 0
                        : lerp(0.40, reachBreakM, clamp(force * (0.75 + 0.50 * noise(p, 0.8, 132)), 0, 1));
}
double Traces::retreat(Point3 p, double force, double limitM) const {
    return limitM * smoothstep(0.12, 0.60, force) *
           (0.45 + 0.55 * smoothstep(0.25, 0.65, noise(p, 0.6, 111)));
}

double Traces::cover(Point3 p) const {
    return smoothstep(0.40, 0.60, 0.68 * noise(p, 1.9, 125) + 0.32 * noise(p, 0.7, 126));
}
double Traces::heap(Point3 p, double cover) const {
    return cover * lerp(0.20, 0.64, noise(p, 1.1, 127)) - 0.06 * (1 - cover);
}

double Traces::relief(Point3 p, const Amounts& a, double sedimentThere, double weakThere, bool onRock) const {
    double h = -0.65 * a.erosion + 0.12 * a.minerals;
    if (a.excavation > 0) {
        h += a.excavation * (2 * noise(p, 0.09, 116) - 1);
    }
    if (sedimentThere > 0) {
        h += 0.55 * sedimentThere * noise(p, 0.13, 117);
    }
    const double most = onRock ? 0.04 : 0.004;
    return clamp(lerp(0.01, 0.04, weakThere) * h, -most, most);
}
} // namespace prkos::terrainContact
