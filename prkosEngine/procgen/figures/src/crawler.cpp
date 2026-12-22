#include "prkos/procgen/figures/crawler.hpp"

#include "prkos/procgen/construction/mesh.hpp"

#include "prkos/motion/crawler/pose.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace prkos::figures {
namespace {
using namespace construction;
constexpr double pi = std::numbers::pi;
constexpr double degToRad = pi / 180;

// Points round each kind of part: enough for round shading at the machine's size on screen, within the
// triangle budget.
constexpr int legAround = 10;
constexpr int ballAround = 12;
constexpr int clawAround = 6;
constexpr int eyeAround = 14;
constexpr int coreAround = 24;

// Any unit vector at right angles to unit `n`.
Vec3 acrossOf(Vec3 n) {
    const Vec3 other = std::abs(n.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    return math::normalized(math::cross(other, n));
}

// Everything is built in the crawler's model frame (cm: X to its +x end, Y up, Z to the near side) and placed
// in the model's: glTF axes and metres, the claws' contacts on Y = 0. The turn is a quarter about the up.
struct Frame {
    double lift = 0; ///< The body's centre over the ground, cm.

    Vec3 model(Vec3 c) const {
        return Vec3{-c.z, c.y + lift, c.x} * 0.01;
    }
    Vec3 direction(Vec3 c) const {
        return {-c.z, c.y, c.x};
    }
    Patch placed(Patch p) const {
        for (Vec3& q : p.points) {
            q = model(q);
        }
        return p;
    }
};

// A gear where the look puts it at the clock's zero, and how fast it turns.
struct PlacedGear {
    const Gear* gear = nullptr;
    Vec3 centreCm;
    double pitchRadiusCm = 0;
    double angle = 0;         ///< About the body's +z (its near side), at the clock's zero.
    double turnsPerCycle = 0; ///< About the same axis.
};

// The prototype's rule: a gear the clock drives turns `drive` times half a turn a cycle (the main gear's
// rate), a meshing one the other way by the ratio of their teeth, set so its gap is where the other's tooth
// is.
std::vector<PlacedGear> placeGears(const CrawlerLook& look, double size, double mainTurnsPerCycle) {
    std::vector<PlacedGear> out;
    for (const Gear& g : look.gears) {
        PlacedGear p;
        p.gear = &g;
        p.pitchRadiusCm = g.moduleCm * g.teeth / 2 * size;
        if (g.meshesWith.empty()) {
            p.centreCm = g.centreCm * size;
            p.angle = g.phaseRad;
            p.turnsPerCycle = -mainTurnsPerCycle * g.drive;
        } else {
            const auto other = std::find_if(out.begin(), out.end(),
                                            [&](const PlacedGear& h) { return h.gear->id == g.meshesWith; });
            if (other == out.end()) {
                throw std::invalid_argument("the gear " + g.id + " meshes with " + g.meshesWith +
                                            ", which is not listed before it");
            }
            const double at = g.atDeg * degToRad;
            const double ratio = static_cast<double>(other->gear->teeth) / g.teeth;
            p.centreCm = other->centreCm +
                         Vec3{std::cos(at), std::sin(at), 0} * (other->pitchRadiusCm + p.pitchRadiusCm);
            p.angle = at + pi + pi / g.teeth - ratio * (other->angle - at);
            p.turnsPerCycle = -ratio * other->turnsPerCycle;
        }
        out.push_back(p);
    }
    return out;
}

std::vector<Vec2> circle(double r, int count, Vec2 centre = {}) {
    std::vector<Vec2> out(static_cast<std::size_t>(count));
    for (int k = 0; k < count; ++k) {
        const double a = 2 * pi * k / count;
        out[static_cast<std::size_t>(k)] = {centre.x + r * std::cos(a), centre.y + r * std::sin(a)};
    }
    return out;
}

// The convex hull of points in a plane, counter-clockwise.
std::vector<Vec2> convexHull(std::vector<Vec2> points) {
    std::sort(points.begin(), points.end(),
              [](Vec2 a, Vec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    const auto turn = [](Vec2 o, Vec2 a, Vec2 b) {
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
    };
    std::vector<Vec2> hull(2 * points.size());
    std::size_t k = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        while (k >= 2 && turn(hull[k - 2], hull[k - 1], points[i]) <= 0) {
            --k;
        }
        hull[k++] = points[i];
    }
    for (std::size_t i = points.size() - 1, lower = k + 1; i > 0; --i) {
        while (k >= lower && turn(hull[k - 2], hull[k - 1], points[i - 1]) <= 0) {
            --k;
        }
        hull[k++] = points[i - 1];
    }
    hull.resize(k > 1 ? k - 1 : k);
    return hull;
}

// A rounded rectangle (a superellipse of exponent 4) of half sizes a, b, counter-clockwise.
std::vector<Vec2> squircle(double a, double b, int count) {
    std::vector<Vec2> out(static_cast<std::size_t>(count));
    for (int k = 0; k < count; ++k) {
        const double t = 2 * pi * k / count;
        const double c = std::cos(t);
        const double s = std::sin(t);
        out[static_cast<std::size_t>(k)] = {a * std::copysign(std::sqrt(std::abs(c)), c),
                                            b * std::copysign(std::sqrt(std::abs(s)), s)};
    }
    return out;
}

// A solid of the convex polygon (counter-clockwise in u, v) from w0 to w1 along cross(u, v).
Patch slab(std::span<const Vec2> profile, Vec3 origin, Vec3 u, Vec3 v, double w0, double w1,
           const Influence& w) {
    Patch sides;
    Patch face;
    prism(profile, origin, u, v, w0, w1, w, sides, face);
    sides.append(face);
    return sides;
}

// The band between two closed loops of as many points (both counter-clockwise in u, v), from w0 to w1 along
// cross(u, v): a washer, a rim.
Patch band(std::span<const Vec2> outer, std::span<const Vec2> inner, Vec3 origin, Vec3 u, Vec3 v, double w0,
           double w1, const Influence& w) {
    const Vec3 n = math::cross(u, v);
    const auto at = [&](Vec2 q, double depth) { return origin + u * q.x + v * q.y + n * depth; };
    Patch p;
    const auto m = static_cast<std::uint32_t>(outer.size());
    // Four loops round the band's section: outer at w0, outer at w1, inner at w1, inner at w0.
    for (const Vec2 q : outer) {
        p.point(at(q, w0), w);
    }
    for (const Vec2 q : outer) {
        p.point(at(q, w1), w);
    }
    for (const Vec2 q : inner) {
        p.point(at(q, w1), w);
    }
    for (const Vec2 q : inner) {
        p.point(at(q, w0), w);
    }
    for (std::uint32_t loop = 0; loop < 4; ++loop) {
        const std::uint32_t next = (loop + 1) % 4;
        for (std::uint32_t k = 0; k < m; ++k) {
            const std::uint32_t k1 = (k + 1) % m;
            p.quad(loop * m + k, loop * m + k1, next * m + k1, next * m + k);
        }
    }
    orientOutward(p);
    return p;
}

struct Materials {
    int patina, bronze, brass, steel, steelDark, iron, glass, deep, heart, energy, lens, lid;
};

// The gear's colour as one of the case's metals where it is one, its own material otherwise.
int gearMaterial(ModelBuilder& b, const CrawlerLook& look, const Materials& m, std::uint32_t colour) {
    if (colour == look.brass) {
        return m.brass;
    }
    if (colour == look.bronze) {
        return m.bronze;
    }
    if (colour == look.steel) {
        return m.steel;
    }
    if (colour == look.steelDark) {
        return m.steelDark;
    }
    return b.material("gear", colour, 0.45f, 0.8f);
}

// A gear in the body's x-y plane at its centre: the toothed rim round spokes and a hub (or a plate with five
// holes), the axle through it, as the prototype draws it [D: the thickness, the axle's length].
void addGear(ModelBuilder& b, const Frame& f, const CrawlerLook& look, const Materials& m,
             const PlacedGear& g, double size, int joint) {
    const Gear& gear = *g.gear;
    const Influence w = rigid(joint);
    const double rp = g.pitchRadiusCm;
    const double mod = 2 * rp / gear.teeth;
    const double ro = rp + 0.9 * mod;
    const double rr = rp - mod;
    const double pitch = 2 * pi / gear.teeth;
    const double half = look.gearThicknessCm * size / 2;
    const Vec3 o = g.centreCm;
    const Vec3 u{1, 0, 0};
    const Vec3 v{0, 1, 0};
    const int material = gearMaterial(b, look, m, gear.colour);
    const auto turned = [&](double r, double a) { return Vec2{r * std::cos(a), r * std::sin(a)}; };

    Patch metal;
    for (int j = 0; j < gear.teeth; ++j) {
        const double a = g.angle + j * pitch;
        const std::array<Vec2, 4> tooth{turned(rr - 0.3 * mod, a - 0.32 * pitch),
                                        turned(ro, a - 0.14 * pitch), turned(ro, a + 0.14 * pitch),
                                        turned(rr - 0.3 * mod, a + 0.32 * pitch)};
        metal.append(slab(tooth, o, u, v, -half, half, w));
    }
    const int rimPoints = 3 * gear.teeth;
    Patch holes;
    if (gear.spokes == 0) {
        metal.append(slab(circle(rr, rimPoints), o, u, v, -half, half, w));
        // The holes as dark discs just proud of both faces: they read as holes at the gear's size on screen.
        for (int k = 0; k < 5; ++k) {
            const double a = g.angle + 2 * pi * k / 5;
            holes.append(
                slab(circle(0.17 * rp, 10, turned(0.56 * rp, a)), o, u, v, -half - 0.05, half + 0.05, w));
        }
    } else {
        const double ri = rp - 1.25 * mod - 0.12 * rp;
        const double rh = 0.3 * rp;
        metal.append(band(circle(rr, rimPoints), circle(ri, rimPoints), o, u, v, -half, half, w));
        for (int k = 0; k < gear.spokes; ++k) {
            const double a = g.angle + (k + 0.5) * 2 * pi / gear.spokes;
            const Vec2 e{std::cos(a), std::sin(a)};
            const auto q = [&](double r, double across) {
                return Vec2{r * e.x - across * e.y, r * e.y + across * e.x};
            };
            const std::array<Vec2, 4> spoke{q(0.6 * rh, -0.12 * rp), q(ri + 0.4 * mod, -0.07 * rp),
                                            q(ri + 0.4 * mod, 0.07 * rp), q(0.6 * rh, 0.12 * rp)};
            metal.append(slab(spoke, o, u, v, -0.7 * half, 0.7 * half, w));
        }
        metal.append(slab(circle(rh, 16), o, u, v, -1.1 * half, 1.1 * half, w));
    }
    b.add(f.placed(metal), material, 40);
    if (!holes.points.empty()) {
        b.add(f.placed(holes), m.iron, 40);
    }
    // The axle: out of the case and through the gear, its cap proud of the outer face.
    const double out = o.z >= 0 ? 1 : -1;
    const double inner = -out * (half + 2 * size);
    const double outer = out * (half + 0.6 * size);
    b.add(f.placed(slab(circle(0.13 * rp + 0.5 * size, 12), o, u, v, std::min(inner, outer),
                        std::max(inner, outer), w)),
          m.steelDark, 40);
}

// A claw: a rod tapering from a ball at its root to the round tip at `end` (fewer points than a capsule).
Patch claw(Vec3 root, Vec3 end, double r0, double r1, const Influence& w) {
    const double len = math::length(end - root);
    const Vec3 axis = (end - root) * (1 / len);
    const std::array<Vec2, 7> profile{{{-r0, 0},
                                       {-0.7 * r0, 0.7 * r0},
                                       {0, r0},
                                       {0.5 * len, 0.5 * (r0 + r1) + 0.1 * r0},
                                       {len, r1},
                                       {len + 0.7 * r1, 0.7 * r1},
                                       {len + r1, 0}}};
    return revolve(root, axis, acrossOf(axis), profile, clawAround, w);
}

// A leg's joints in the model frame (cm) in the neutral stance.
struct LegCm {
    Vec3 hip, base, knee, ankle, foot;
};

} // namespace

model::Model crawlerModel(const crawler::Rig& rig, const CrawlerLook& look) {
    const double s = rig.size;
    const Frame f{rig.rideHeightCm};
    const crawler::Pose neutral = crawler::neutralPose(rig);
    // World units (4 cm, y down, z away) back to the model frame: the neutral body is upright at the origin.
    const auto cm = [](Vec3 world) { return Vec3{world.x, -world.y, -world.z} * 4; };

    ModelBuilder b("crawler");
    Materials m{};
    m.patina = b.material("patina", look.patina, 0.85f, 0.15f);
    m.bronze = b.material("bronze", look.bronze, 0.5f, 0.75f);
    m.brass = b.material("brass", look.brass, 0.4f, 0.85f);
    m.steel = b.material("steel", look.steel, 0.35f, 0.85f);
    m.steelDark = b.material("steel, dark", look.steelDark, 0.5f, 0.7f);
    m.iron = b.material("iron", look.iron, 0.8f, 0.3f);
    m.glass = b.material("core", look.core, 0.2f, 0, 1, 0.5f);
    m.deep = b.material("core, deep", look.coreDeep, 0.4f, 0, 0.8f);
    m.heart = b.material("core heart", look.coreHot, 0.3f, 0, 1);
    m.energy = b.material("energy", look.coreHot, 0.3f, 0, 1);
    m.lens = b.material("lens", look.lampOn, 0.2f, 0, 0.9f);
    m.lid = b.material("lens, unlit", look.lampOff, 0.3f, 0.2f);

    // ---- the joints: the body, what turns on it, the legs.
    const int body = b.joint("body", -1, f.model({}));
    const std::vector<PlacedGear> gears = placeGears(look, s, rig.tuning.body.gearTurnsPerCycle);
    std::vector<int> gearJoints;
    for (const PlacedGear& g : gears) {
        gearJoints.push_back(b.joint(g.gear->id, body, f.model(g.centreCm)));
    }
    const Vec3 coreC = look.coreBall.centreCm * s;
    const double coreR = look.coreBall.radiusCm * s;
    std::vector<int> ringJoints;
    for (std::size_t i = 0; i < look.rings.size(); ++i) {
        ringJoints.push_back(b.joint("ring" + std::to_string(i + 1), body, f.model(coreC)));
    }
    const int heart = b.joint("heart", body, f.model(coreC));
    const Vec3 eyeFrontC = look.eyeFront.centreCm * s;
    const Vec3 eyeRearC = look.eyeRear.centreCm * s;
    const int lidFront = b.joint("lidFront", body, f.model(eyeFrontC));
    const int lidRear = b.joint("lidRear", body, f.model(eyeRearC));

    std::array<LegCm, crawler::legCount> legs{};
    for (std::size_t i = 0; i < crawler::legCount; ++i) {
        const crawler::LegPose& l = neutral.legs[i];
        legs[i] = {cm(l.hip), cm(l.base), cm(l.knee), cm(l.ankle), cm(l.foot)};
    }
    const crawler::LegRadii& rd = rig.radii;
    const double ak = rig.ankleCm;
    const double cl = rd.clawLengthCm;
    const Vec3 up{0, 1, 0};
    const Vec3 along{1, 0, 0};
    for (std::size_t i = 0; i < crawler::legCount; ++i) {
        const std::string id = crawler::legName(i);
        const LegCm& l = legs[i];
        const int hip = b.joint("hip_" + id, body, f.model(l.hip));
        const int femur = b.joint("femur_" + id, hip, f.model(l.base));
        const int tibia = b.joint("tibia_" + id, femur, f.model(l.knee));
        const int foot = b.joint("foot_" + id, tibia, f.model(l.foot));
        const Vec3 a0 = l.ankle - up * (0.25 * ak);
        std::array<int, 3> claws{};
        constexpr std::array<const char*, 3> clawNames{"clawFore_", "clawAft_", "clawMid_"};
        for (std::size_t k = 0; k < 3; ++k) {
            claws[k] = b.joint(clawNames[k] + id, foot, f.model(a0));
        }

        // The hip housing, the femur, the knee hub with its axle's caps, the tibia (a bronze sleeve over the
        // steel shank), the ankle, the claws: fore and aft spread along the ground, one under the ankle.
        b.add(f.placed(capsule(l.hip, l.base, rd.hip, 0.92 * rd.hip, legAround, rigid(hip))), m.brass);
        b.add(f.placed(capsule(l.base, l.knee, rd.femur[0], rd.femur[1], legAround, rigid(femur))), m.bronze);
        b.add(f.placed(sphere(l.knee, rd.knee, up, ballAround, 6, rigid(femur))), m.brass);
        Vec3 axle = math::cross(up, l.base - l.hip);
        axle = math::length(axle) > 1e-9 ? math::normalized(axle) : Vec3{0, 0, 1};
        for (const double side : {1.0, -1.0}) {
            const std::array<Vec2, 5> cap{{{0.82 * rd.knee, 0},
                                           {0.82 * rd.knee, rd.cap},
                                           {rd.knee + 0.15 * rd.cap, rd.cap},
                                           {rd.knee + 0.35 * rd.cap, 0.8 * rd.cap},
                                           {rd.knee + 0.35 * rd.cap, 0}}};
            const Vec3 a = axle * side;
            b.add(f.placed(revolve(l.knee, a, acrossOf(a), cap, 8, rigid(femur))), m.steelDark, 40);
        }
        b.add(f.placed(capsule(l.knee, math::lerp(l.knee, l.ankle, 0.38), rd.sleeve[0], rd.sleeve[1],
                               legAround, rigid(tibia))),
              m.bronze);
        b.add(f.placed(capsule(l.knee, l.ankle, rd.shank[0], rd.shank[1], legAround, rigid(tibia))), m.steel);
        b.add(f.placed(sphere(l.ankle, rd.ankle, up, ballAround - 2, 5, rigid(foot))), m.brass);
        constexpr std::array<double, 3> spread{1, -1, 0};
        for (std::size_t k = 0; k < 3; ++k) {
            // (its tip's ball on the ground, not through it)
            const Vec3 end = l.foot + along * (spread[k] * cl) + up * rd.claw[1];
            b.add(f.placed(claw(a0, end, rd.claw[0], rd.claw[1], rigid(claws[k]))), m.steel);
        }
    }

    // ---- the case: two blocks, convex side profiles over their depth, the near faces in their own colour.
    const Vec3 o{};
    const Vec3 u{1, 0, 0};
    const Vec3 v{0, 1, 0};
    const auto block = [&](const CaseBlock& k, int hull, int face) {
        std::vector<Vec2> profile;
        for (const Vec2 q : k.profile) {
            profile.push_back(q * s);
        }
        profile = convexHull(profile);
        Patch sides;
        Patch near;
        prism(profile, o, u, v, -k.halfDepthCm * s, k.halfDepthCm * s, rigid(body), sides, near);
        b.add(f.placed(sides), hull, 30);
        b.add(f.placed(near), face, 30);
    };
    block(look.front, m.bronze, m.patina);
    block(look.rear, m.steelDark, m.steel);

    // The exhaust out of the rear block, its brass lip.
    const Vec3 ea = look.exhaustFromCm * s;
    const Vec3 eb = look.exhaustToCm * s;
    const double er = look.exhaustRadiusCm * s;
    b.add(f.placed(capsule(ea, eb, er, 0.9 * er, legAround, rigid(body))), m.steel);
    const Vec3 lipDir = math::normalized(eb - ea);
    const std::array<Vec2, 6> lip{{{0, 0},
                                   {0, 1.3 * er},
                                   {0.55 * er, 1.3 * er},
                                   {0.7 * er, 1.15 * er},
                                   {0.7 * er, 0.75 * er},
                                   {0.6 * er, 0}}};
    b.add(f.placed(revolve(math::lerp(ea, eb, 0.86), lipDir, acrossOf(lipDir), lip, 16, rigid(body))),
          m.brass, 40);

    // The rider's cradle on the front block's top: a brass rim round a dark well.
    const crawler::Cradle& cr = rig.cradle;
    const Vec3 seat = cr.centreCm;
    const Vec3 flatU{1, 0, 0};
    const Vec3 flatV{0, 0, -1}; // u x v = up
    const std::vector<Vec2> rimOuter = squircle(1.14 * cr.halfLengthCm, 1.16 * cr.halfWidthCm, 28);
    const std::vector<Vec2> rimInner = squircle(cr.halfLengthCm, cr.halfWidthCm, 28);
    b.add(f.placed(band(rimOuter, rimInner, seat, flatU, flatV, -0.8 * s, 1.4 * s, rigid(body))), m.brass,
          40);
    b.add(f.placed(slab(rimInner, seat, flatU, flatV, -0.8 * s, 0.6 * s, rigid(body))), m.iron, 40);

    // ---- the core: glass over its energy (two rings and the hot heart), its dark socket behind it.
    b.add(f.placed(sphere(coreC, coreR, up, coreAround, 12, rigid(body))), m.glass);
    {
        // (a cup over its far half: its rim round the core seen from the near side)
        const double outer = coreR + 1.6 * s;
        const double inner = coreR + 0.4 * s;
        std::vector<Vec2> profile;
        for (int j = 0; j <= 4; ++j) {
            const double a = 0.5 * pi * j / 4;
            profile.push_back({outer * std::cos(a), j == 0 ? 0 : outer * std::sin(a)});
        }
        for (int j = 4; j >= 0; --j) {
            const double a = 0.5 * pi * j / 4;
            profile.push_back({inner * std::cos(a), j == 0 ? 0 : inner * std::sin(a)});
        }
        b.add(f.placed(revolve(coreC, {0, 0, -1}, {1, 0, 0}, profile, coreAround, rigid(body))), m.iron, 50);
        // (lined with the core's deep blue where it is seen through the glass)
        std::vector<Vec2> lining;
        const double r = coreR + 0.2 * s;
        for (int j = 0; j <= 6; ++j) {
            const double a = 0.5 * pi * j / 6;
            lining.push_back({r * std::cos(a), j == 0 ? 0 : r * std::sin(a)});
        }
        Patch inside = revolve(coreC, {0, 0, -1}, {1, 0, 0}, lining, coreAround, rigid(body));
        inside.flip();
        b.add(f.placed(inside), m.deep);
    }
    b.add(f.placed(sphere(coreC, look.heartShare * coreR, up, 16, 8, rigid(heart))), m.heart);
    for (std::size_t i = 0; i < look.rings.size(); ++i) {
        const EnergyRing& g = look.rings[i];
        const double tilt = g.tiltDeg * degToRad;
        const Vec3 normal{std::cos(tilt) * std::sin(g.phaseRad), -std::sin(tilt),
                          std::cos(tilt) * std::cos(g.phaseRad)};
        b.add(f.placed(torus(coreC, normal, g.radiusShare * coreR, 0.7 * s, 32, 4, rigid(ringJoints[i]))),
              m.energy);
    }

    // ---- the gears.
    for (std::size_t i = 0; i < gears.size(); ++i) {
        addGear(b, f, look, m, gears[i], s, gearJoints[i]);
    }

    // ---- the eyes: a lens in a brass collar at each end; over each a dark lid, turned away behind the lens
    // while its eye is lit (as modelled, facing the +x end: the big lens lit, the small lamp covered).
    const auto eye = [&](const Ball& e, double outward, int lid, bool covered) {
        const Vec3 c = e.centreCm * s;
        const double r = e.radiusCm * s;
        const Vec3 x{outward, 0, 0};
        b.add(f.placed(sphere(c - x * (0.8 * r), 1.3 * r, x, eyeAround, 7, rigid(body))), m.brass);
        b.add(f.placed(sphere(c, r, x, eyeAround, 7, rigid(body))), m.lens);
        // (a shell a little short of a hemisphere, over the lens's outer half or turned to its inner one)
        const Vec3 dir = covered ? x : x * -1;
        const double ro = 1.035 * r;
        const double ri = 1.0 * r;
        const double cut = 0.06 * r;
        std::vector<Vec2> profile;
        for (int j = 0; j <= 4; ++j) {
            const double a = 0.5 * pi * j / 4;
            profile.push_back({cut + (ro - cut) * std::cos(a), j == 0 ? 0 : ro * std::sin(a)});
        }
        for (int j = 4; j >= 0; --j) {
            const double a = 0.5 * pi * j / 4;
            profile.push_back({cut + (ri - cut) * std::cos(a),
                               j == 0 ? 0 : std::sqrt(std::max(0.0, ri * ri - cut * cut)) * std::sin(a)});
        }
        b.add(f.placed(revolve(c, dir, acrossOf(dir), profile, eyeAround, rigid(lid))), m.lid, 50);
    };
    eye(look.eyeFront, 1, lidFront, false);
    eye(look.eyeRear, -1, lidRear, true);

    return b.finish();
}

std::vector<Spinner> crawlerSpinners(const crawler::Rig& rig, const CrawlerLook& look) {
    const Frame f{rig.rideHeightCm};
    std::vector<Spinner> out;
    for (const PlacedGear& g : placeGears(look, rig.size, rig.tuning.body.gearTurnsPerCycle)) {
        out.push_back({g.gear->id, f.direction({0, 0, 1}), g.turnsPerCycle, 0});
    }
    for (std::size_t i = 0; i < look.rings.size(); ++i) {
        out.push_back({"ring" + std::to_string(i + 1), f.direction({0, 1, 0}), look.rings[i].turnsPerCycle,
                       look.rings[i].turnsPerSecond});
    }
    return out;
}

} // namespace prkos::figures
