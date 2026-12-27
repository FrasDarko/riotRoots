#include "prkos/procgen/bipedShell/shell.hpp"

#include "prkos/motion/biped/pose.hpp"
#include "prkos/procgen/construction/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string_view>

namespace prkos::bipedShell {
namespace {
using namespace construction;
using namespace biped;
using Colours = std::map<std::string, int>;

Colours materials(ModelBuilder& builder, const Design& design) {
    design.validate();
    Colours out;
    for (const auto& [name, colour] : design.palette) {
        const bool brass = name == "brass";
        out[name] = builder.material(name, colour, brass ? .35f : .76f, brass ? .45f : 0.f,
                                     name == "eye" ? .85f : 0.f);
    }
    return out;
}

// Keep the diagonal and boundary fans of the authored study. The fitted version can omit
// buried caps and vary the weight across a single ring (the toes).
template <class Place> Patch surface(const Part& part, Place place, bool bottom = true, bool top = true) {
    Patch mesh;
    const auto n = static_cast<std::uint32_t>(part.sides);
    for (const auto& r : part.rings) {
        for (const auto& v : ellipse({r.x, r.y, (r.front + r.back) / 2}, {r.radius, 0, 0},
                                     {0, 0, (r.front - r.back) / 2}, part.sides)) {
            const auto [p, w] = place(v);
            mesh.point(p, w);
        }
    }
    const auto last = static_cast<std::uint32_t>(mesh.points.size()) - n;
    for (std::uint32_t a = 0; a < last; a += n) {
        for (std::uint32_t i = 0; i < n; ++i) {
            const auto j = (i + 1) % n;
            mesh.quad(a + i, a + n + i, a + n + j, a + j);
        }
    }
    for (std::uint32_t i = 1; i + 1 < n; ++i) {
        if (bottom) {
            mesh.triangle(0, i, i + 1);
        }
        if (top) {
            mesh.triangle(last, last + i + 1, last + i);
        }
    }
    return mesh;
}
} // namespace

model::Model study(const Design& design) {
    ModelBuilder builder("Section study");
    const auto colours = materials(builder, design);
    builder.joint("root", -1, {});
    for (const auto& part : design.parts) {
        builder.add(surface(part, [](Vec3 v) { return std::pair{v * (1. / 180), rigid(0)}; }),
                    colours.at(part.material), 0);
    }
    return builder.finish();
}

namespace {
constexpr double px = 1.0 / 180;
constexpr double armAngle = std::numbers::pi / 12;
constexpr double shoulderY = 283;
constexpr double hipY = 203;
constexpr double kneeY = 100;

double weight(double y, double centre, double range) {
    return 1 - smooth01(std::abs(y - centre) / range);
}

constexpr double cm = .01;

// Insert a midpoint on the cubic Hermite curve between neighbouring sections. Limit
// the slopes at extrema so the widest ring still gives the measured width.
void smoothProfile(Part& part) {
    const auto& rings = part.rings;
    std::vector<Section> result;
    result.reserve(2 * rings.size() - 1);
    const auto slope = [&](std::size_t i, double Section::* field) {
        const auto secant = [&](std::size_t j) {
            return (rings[j + 1].*field - rings[j].*field) / (rings[j + 1].y - rings[j].y);
        };
        if (i == 0)
            return secant(0);
        if (i + 1 == rings.size())
            return secant(i - 1);
        const double a = secant(i - 1), b = secant(i);
        return a * b <= 0 ? 0. : 2 * a * b / (a + b);
    };
    for (std::size_t i = 1; i < rings.size(); ++i) {
        const auto& a = rings[i - 1];
        const auto& b = rings[i];
        const auto mid = [&](double Section::* field) {
            return (a.*field + b.*field) * .5 + (b.y - a.y) * (slope(i - 1, field) - slope(i, field)) / 8;
        };
        result.push_back(a);
        result.push_back({(a.y + b.y) * .5, mid(&Section::x), mid(&Section::radius), mid(&Section::back),
                          mid(&Section::front)});
    }
    result.push_back(rings.back());
    part.rings = std::move(result);
}

// A measure describes the complete width or the distance from the sagittal origin.
// Blend from one landmark to the next so adjacent garments share the same profile.
Section edited(Section s, const Measurements& m, bool leg) {
    if (leg) {
        s.radius *= 1 + weight(s.y, 171, 53) * (m.thighWidth * cm / (27.88 * px) - 1);
        return s;
    }
    const double waist = m.waistWidth * cm / (44 * px);
    const double hips = m.hipWidth * cm / (60.12 * px);
    const double chest = (m.chestWidth * cm / px - 2.2) / 56.42;
    const auto profile = [&](double low, double mid, double high) {
        if (s.y < 233) {
            return std::lerp(low, mid, smooth01((s.y - 201) / 32));
        }
        return std::lerp(mid, high, smooth01((s.y - 233) / 36));
    };
    s.radius *= profile(hips, waist, chest);
    s.front *= profile(1, m.frontDepth * cm / (16 * px), 1);
    s.back *= profile(1, m.backDepth * cm / (12 * px), 1);
    // Keep the collar and upper back in place as the front of the vest changes.
    // The top spans 39 px at the chest, with another 1.1 px for the back panel.
    s.front += (m.chestDepth * cm / px - 40.1) * weight(s.y, 269, s.y < 269 ? 18 : 23);
    s.front -= 1.7 * weight(s.y, 249, 12);
    s.back += 1.4 * weight(s.y, 248, 13);
    // The seat rounds into the waistband. Apply the same adjustment to the belt loops.
    s.back -= (m.seatDepth * cm / px - 20.28) * weight(s.y, 201, 20);
    return s;
}

struct Vertex {
    Vec3 point;
    Influence influence;
};

// Convert bind landmarks once. A model-space point is in metres with +X to the wearer's left.
// In the local bone frame +X is forward and +Z to the right.
struct Fit {
    const Body& body;
    rig::Solved bind;
    double units, lift;
    Measurements shape;
    explicit Fit(const Body& b, Measurements edits)
        : body(b), bind(bindPose(b)), units(b.unitsPerCm() * 100), lift(bind.points[HeelR].y / units),
          shape(edits) {}

    Vec3 model(Vec3 w) const {
        return {w.z / units, lift - w.y / units, w.x / units};
    }
    Vec3 pivot(Bone b) const {
        return model(bind.bones[b].start);
    }
    Vec3 local(Bone b, Vec3 offsetM) const {
        return model(bind.at(b, Vec3{offsetM.z, offsetM.y, -offsetM.x} * 100));
    }
    double length(Bone b) const {
        return math::length(body.bone(b).to) / 100;
    }

    Vertex torso(Vec3 v, bool pelvis = false) const {
        // The middle of the chest is level with the real shoulder. The rig has two
        // lumbar joints below it. Bending weights straddle their pivots.
        const auto hip = pivot(Pelvis), shoulder = pivot(UpperarmL), neck = pivot(Neck);
        // The belt, lower edge of the vest and shoulder are independent anchors.
        const double belt = hip.y + shape.beltRise * cm;
        const double hem = shoulder.y + .02 - shape.vestLength * cm;
        // Below the hip the shorts bridge the two cuffs only at the top of the legs.
        const double level = v.y < hipY  ? hip.y + .03 + (v.y - hipY) * .0035
                             : v.y < 222 ? std::lerp(hip.y + .03, belt, (v.y - hipY) / (222 - hipY))
                             : v.y < 248 ? std::lerp(belt, hem, (v.y - 222) / 26)
                                         : std::lerp(hem, shoulder.y, (v.y - 248) / (shoulderY - 248));
        Vec3 centre = {0, level, std::lerp(hip.z, shoulder.z, (level - hip.y) / (shoulder.y - hip.y))};
        if (v.y > shoulderY) {
            centre = math::lerp({0, shoulder.y, shoulder.z}, neck, (v.y - shoulderY) / 12);
        }
        const Vec3 point = centre + Vec3{v.x, 0, v.z} * px;
        if (pelvis) {
            return {point, rigid(Pelvis)};
        }
        if (v.y < 223) {
            return {point, blend(Pelvis, Spine1, smooth01((v.y - 210) / 13))};
        }
        if (v.y < 248) {
            return {point, blend(Spine1, Spine2, smooth01((v.y - 223) / 20))};
        }
        return {point, blend(Spine2, Spine3, smooth01((v.y - 248) / 23))};
    }

    Vec3 head(Vec3 v) const {
        // The shell covers the upper neck. Its top follows the crown, not the crest tip.
        const double high = pivot(Head).y + length(Head);
        return {v.x * shape.maskWidth * cm / 46, high + (v.y - 344) * shape.maskHeight * cm / 43,
                pivot(Head).z + v.z * shape.maskDepth * cm / 47};
    }

    Vertex arm(Vec3 v, Side side, std::string_view name) const {
        const double sign = side == Side::Left ? 1 : -1;
        const double t = (shoulderY - v.y) / std::cos(armAngle);
        const double across = v.x - sign * (30 + t * std::sin(armAngle));
        const auto upper = sided(UpperarmR, side), lower = sided(ForearmR, side), hand = sided(HandR, side);
        if (name == "upper" || name == "lower") {
            const bool above = name == "upper";
            const Bone b = above ? upper : lower;
            // Extend the ends under the joint covers so that deep flexion never reveals daylight.
            const double along = above ? t / 52 : (t - 54) / 46 + (t - 77) * .002;
            const double scale = above ? shape.upperArmWidth * cm / 17 : shape.forearmWidth * cm / 13.6;
            // The outside curve starts at the shoulder and runs to the elbow. The
            // forearm instead has most of its volume just below the hinge.
            const double arc = above ? weight(t, 11, 24) : weight(t, 68, 20);
            const double lateral = sign * arc * (above ? .005 : .004);
            const double sweep = above ? .005 * weight(t, 29, 22) : -.004 * arc;
            return {local(b, {across * scale + lateral, -along * length(b), v.z * scale + sweep}), rigid(b)};
        }
        const bool elbow = name.starts_with("elbow");
        const auto b = elbow ? lower : hand;
        const double jointT = elbow ? 54 : 100;
        const Vec3 offset = {v.x - sign * (30 + jointT * std::sin(armAngle)),
                             v.y - shoulderY + jointT * std::cos(armAngle), v.z};
        // Keep the green tendons under the edges of the joint cover.
        const bool tendon = name != "elbow" && name != "wrist";
        const Vec3 cover =
            tendon ? Vec3{offset.x * (elbow ? 2.21 : 1.84), offset.y, offset.z * .74} : offset * 1.17;
        return {local(b, cover * px), rigid(b)};
    }

    Vertex leg(Vec3 v, Side side, std::string_view name) const {
        const double sign = side == Side::Left ? 1 : -1;
        const double x = (v.x - sign * 15) * px;
        const auto thigh = sided(ThighR, side), shin = sided(ShankR, side), foot = sided(FootR, side),
                   toes = sided(ToesR, side);
        if (name == "hem") {
            const double base = (shape.beltRise - shape.shortsLength) * cm;
            // The inside of the cuff must end below the seam to avoid a fold
            // when the two thighs meet. Keep the outside high on the hip.
            const double inside = smooth01(-sign * x / .075);
            const double y = std::lerp(base, -.022 - .044 * inside, (v.y - 154) / 25);
            const double seam = smooth01((v.y - 154) / 25);
            return {local(thigh, {x - sign * .002 * seam, y, v.z * px * (1 + .04 * seam)}), rigid(thigh)};
        }
        if (name == "thigh") {
            const double y = v.y - 2 * weight(v.y, 106, 16);
            const double arc = weight(y, 145, 39);
            const double height = (y - hipY) * length(thigh) / (hipY - kneeY);
            return {local(thigh, {x + sign * .004 * arc, height, v.z * px + .007 * arc}), rigid(thigh)};
        }
        if (name.starts_with("knee")) {
            const auto cover = name == "knee" ? Vec3{x * 1.1, (v.y - kneeY) * px, v.z * px}
                                              : Vec3{x * 2.09, (v.y - kneeY) * px, v.z * px * .78};
            return {local(shin, cover), rigid(shin)};
        }
        if (name == "shin" || name.starts_with("band") || name.starts_with("stud")) {
            const double y = v.y + 2 * weight(v.y, 94, 15);
            const double scale = 1 + weight(y, 73, 24) * (shape.calfWidth * cm / (22.36 * px) - 1);
            if (name == "shin") {
                const double arc = weight(y, 74, 20);
                const double height = (y - kneeY) * length(shin) / kneeY;
                return {local(shin, {x * scale + sign * .005 * arc, height, v.z * px * scale - .006 * arc}),
                        rigid(shin)};
            }
            const double h =
                (shape.bootHeight * cm - (pivot(foot).y - model(bind.points[sided(HeelR, side)]).y));
            return {local(shin, {x * shape.bootWidth * cm / (26 * px), h * y / 41 - length(shin), v.z * px}),
                    rigid(shin)};
        }
        // The reference boot spans heel to toe, with its ankle at Y=0. Fit the bottom
        // to the actual sole plane, then hand the shaft to the shank and the tip to the toes.
        const Vec3 ankle = pivot(foot);
        const Vec3 heel = model(bind.points[sided(HeelR, side)]), tip = model(bind.points[sided(TipR, side)]);
        const double front = v.z > 0 ? (tip.z - ankle.z) / 33 : (ankle.z - heel.z) / 15;
        const double z = ankle.z + v.z * std::lerp(front, px, smooth01(v.y / 14));
        const double y = ankle.y + v.y * (v.y < 0 ? (ankle.y - heel.y) / 14
                                                  : (shape.bootHeight * cm - (ankle.y - heel.y)) / 41);
        const auto w = v.y > 0 ? blend(foot, shin, smooth01(v.y / 14))
                               : blend(foot, toes, smooth01((z - pivot(toes).z + .03) / .06));
        return {{ankle.x + x * shape.bootWidth * cm / (26 * px), y, z}, w};
    }
};

// Six sections normal to the wrist form one closed palm. Its widest section
// wraps around the grip and its short rounded end stays clear of the bat knob.
void palm(ModelBuilder& b, const Fit& fit, Side side, int sides, int material) {
    const auto hand = sided(HandR, side);
    const double sign = side == Side::Left ? 1 : -1;
    const double width = fit.shape.handWidth * cm, length = fit.shape.handLength * cm;
    const auto section = [&](double u, double scale) {
        const double inward = -sign * width * .22 * smooth01(u / .6);
        const Vec3 centre = fit.local(hand, {inward, -u * length, .1 * width * u});
        const Vec3 x = fit.local(hand, {.5 * width * scale, 0, 0}) - fit.pivot(hand);
        const Vec3 z = fit.local(hand, {0, 0, .56 * width * scale}) - fit.pivot(hand);
        return Ring{ellipse(centre, x, z, sides), rigid(hand)};
    };
    const std::array rings{section(.03, .57), section(.28, .81), section(.53, 1.),
                           section(.75, .98), section(.91, .78), section(1, .46)};
    b.add(loft(rings, 0, 0), material, 45);
}

// A raised brass frame and tongue. Embed the back edges in the strap.
void buckle(ModelBuilder& b, int material, Vec3 centre, Influence w, double halfWidth, double halfHeight) {
    const auto bar = [&](double x, double y, double rx, double ry) {
        const std::array<Vec2, 4> rect{{{-rx, -ry}, {rx, -ry}, {rx, ry}, {-rx, ry}}};
        Patch sides, face;
        prism(rect, centre + Vec3{x, y, 0}, {1, 0, 0}, {0, 1, 0}, -.012, .004, w, sides, face);
        sides.append(face);
        b.add(sides, material, 0);
    };
    const double r = .0045;
    for (const double sign : {-1., 1.}) {
        bar(0, sign * halfHeight, halfWidth + r, r);
        bar(sign * halfWidth, 0, r, halfHeight - r);
    }
    bar(-halfWidth * .52, 0, halfWidth * .48 - r, r * .75);
}

// A shallow octagonal pad sits over the knee hinge. It follows the shank in a crouch.
void kneecap(ModelBuilder& b, const Fit& fit, Side side, const Colours& colours) {
    const auto shin = sided(ShankR, side);
    const auto centre = fit.local(shin, {0, 0, .046});
    const std::array<Vec2, 8> rim{{{-.017, -.042},
                                   {.017, -.042},
                                   {.032, -.021},
                                   {.032, .021},
                                   {.017, .042},
                                   {-.017, .042},
                                   {-.032, .021},
                                   {-.032, -.021}}};
    Patch edge, face;
    prism(rim, centre, {1, 0, 0}, {0, 1, 0}, -.019, .011, rigid(shin), edge, face);
    b.add(edge, colours.at("sole"), 0);
    b.add(face, colours.at("fabric"), 0);
}

// Make four fabric loops on the belt itself so that they follow the waist settings.
void loops(ModelBuilder& b, const Fit& fit, const Part& belt, int material) {
    for (double angle : {.84, 2.30, 3.98, 5.44}) {
        Patch patch;
        for (const auto& ring : belt.rings) {
            for (double offset : {-.065, .065}) {
                const double a = angle + offset;
                const double z =
                    (ring.front + ring.back) * .5 + ((ring.front - ring.back) * .5 + .75) * std::sin(a);
                const auto v = fit.torso({(ring.radius + .75) * std::cos(a), ring.y, z}, true);
                const auto i = patch.point(v.point, v.influence);
                if (i >= 3 && i % 2 == 1) {
                    patch.quad(i - 3, i - 1, i, i - 2);
                }
            }
        }
        b.add(patch, material, 0);
    }
}

// Cut the front of the vest away to expose the top. The lapels open towards
// the collar and both surfaces use the same spine weights and depth edits.
void vest(ModelBuilder& b, const Fit& fit, const Part& top, const Colours& colours) {
    Patch panel, edge;
    constexpr int steps = 24;
    for (const auto& row : top.rings) {
        const double opening = .46 + .08 * weight(row.y, 270, 18);
        for (int i = 0; i <= steps; ++i) {
            const double a =
                std::numbers::pi / 2 + opening + i * (2 * std::numbers::pi - 2 * opening) / steps;
            const double z = (row.front + row.back) / 2 + ((row.front - row.back) / 2 + 1.1) * std::sin(a);
            const bool border = i == 0 || i == steps;
            const auto v = fit.torso({(row.radius + 1.1) * std::cos(a), row.y, z + (border ? .65 : 0)});
            const auto k = panel.point(v.point, v.influence);
            if (i && k > steps) {
                panel.quad(k - steps - 2, k - 1, k, k - steps - 1);
            }
            if (border) {
                edge.point(v.point, v.influence);
                edge.point(v.point + Vec3{(i == 0 ? 1 : -1) * 1.4 * px, 0, -1.95 * px}, v.influence);
            }
        }
        const auto n = static_cast<std::uint32_t>(edge.points.size());
        if (n >= 8) {
            edge.quad(n - 8, n - 4, n - 3, n - 7);
            edge.quad(n - 5, n - 1, n - 2, n - 6);
        }
    }
    b.add(panel, colours.at("fabric"), 48);
    b.add(edge, colours.at("sole"), 20);
}

// Follow the curve of the front panel instead of floating above the chest.
double panelDepth(const Part& top, double x, double y) {
    const auto depth = [&](const Section& r) {
        const double u = x / (r.radius + 1.1);
        return (r.back + r.front) / 2 + ((r.front - r.back) / 2 + 1.1) * std::sqrt(std::max(0., 1 - u * u));
    };
    for (std::size_t i = 1; i < top.rings.size(); ++i) {
        const auto& a = top.rings[i - 1];
        const auto& b = top.rings[i];
        if (y <= b.y) {
            return std::lerp(depth(a), depth(b), std::clamp((y - a.y) / (b.y - a.y), 0., 1.));
        }
    }
    return depth(top.rings.back());
}

// A single patch from the waist down to both hems. Split the hip ring at its front
// and rear poles. Both legs share the same vertices along the inner seam.
void shorts(ModelBuilder& b, const Fit& fit, const Design& design, const Colours& colours, Part waist) {
    const auto bottom = waist.rings.front();
    std::erase_if(waist.rings, [](const Section& s) { return s.y < 201; });
    if (waist.rings.size() < 2) {
        throw std::runtime_error("Shorts need a hip ring and a waistband");
    }
    for (auto& ring : waist.rings) {
        ring.radius -= 1.1 * weight(ring.y, 213, 11);
        ring = edited(ring, fit.shape, false);
    }
    // Round the fullest ring into both legs before the panels split at the seam.
    auto seat = waist.rings.front();
    seat.y -= 6;
    seat.radius *= .983;
    seat.back *= .955;
    waist.rings.insert(waist.rings.begin(), seat);
    smoothProfile(waist);
    // Keep the upper curve full just above the hip before tapering into the belt.
    for (auto& ring : waist.rings) {
        ring.back -= 1.65 * weight(ring.y, 206, 5);
        ring.radius += .55 * weight(ring.y, 206, 5);
    }
    // Each cuff covers half a hip ring plus a quarter for the shared seam.
    const std::uint32_t quarter = (waist.sides + 7) / 8 * 2;
    waist.sides = int(4 * quarter);
    Patch cloth = surface(waist, [&](Vec3 v) { return fit.torso(v, true); }, false, true);
    const auto front = quarter, rear = 3 * quarter;
    std::vector<std::uint32_t> seam{front};
    const auto centre = fit.torso({0, bottom.y, (bottom.front + bottom.back) * .5}, true).point;
    for (std::uint32_t i = 1; i < quarter; ++i) {
        const double a = std::numbers::pi * i / quarter;
        auto point = math::lerp(cloth.points[front], cloth.points[rear], (1 - std::cos(a)) * .5);
        point.y = std::lerp(point.y, centre.y, std::sin(a));
        seam.push_back(cloth.point(point, rigid(Pelvis)));
    }
    seam.push_back(rear);
    for (const auto side : sides) {
        const bool left = side == Side::Left;
        const auto it = std::ranges::find(design.parts, left ? "L_hem" : "R_hem", &Part::name);
        if (it == design.parts.end()) {
            throw std::runtime_error("Shorts need two hems");
        }
        Part leg = *it;
        leg.sides = int(3 * quarter);
        // Continue the rear profile into each leg, easing back to the fixed cuff.
        for (auto& ring : leg.rings) {
            ring = edited(ring, fit.shape, true);
            ring.back =
                std::lerp(ring.back, -.85 * fit.shape.seatDepth * cm / px, smooth01((ring.y - 154) / 25));
        }
        smoothProfile(leg);
        const auto place = [&](Vec3 v) { return fit.leg(v, side, "hem"); };
        auto rim = leg.rings.front();
        rim.radius += .45;
        rim.back -= .9;
        rim.front += .9;
        auto end = rim;
        end.y += 5;
        b.add(surface({"cuff", "trim", leg.sides, {rim, end}}, place, false, false), colours.at("trim"), 48);
        // Keep the cuff on its thigh. Blend the upper row into the pelvis across the bend.
        std::erase_if(leg.rings, [](const Section& s) { return s.y > 179; });
        if (leg.rings.size() < 2) {
            throw std::runtime_error("Missing lower trouser sections");
        }
        auto cuff = surface(leg, place, true, false);
        const auto n = 3 * quarter;
        const auto start = static_cast<std::uint32_t>(cloth.points.size() + cuff.points.size()) - n;
        cloth.append(cuff);
        const auto hip = [&](std::uint32_t i) {
            if (i <= 2 * quarter)
                return ((left ? rear : front) + i) % (4 * quarter);
            return seam[left ? i - 2 * quarter : n - i];
        };
        const auto lower = [&](std::uint32_t i) {
            return start + ((left ? 2 * quarter : quarter / 2) + i) % n;
        };
        for (std::uint32_t i = 0; i < n; ++i) {
            const auto j = (i + 1) % n;
            cloth.influences[lower(i)] = blend(Pelvis, sided(ThighR, side), .73);
            cloth.quad(lower(i), hip(i), hip(j), lower(j));
        }
    }
    b.add(cloth, colours.at(waist.material), 67);
}

// The profile opens from the forehead, over the crown and down to the nape.
// The two rings near the middle touch their neighbours, leaving separate tips.
void crest(ModelBuilder& b, const Fit& fit, int material, int sides) {
    const auto& m = fit.shape;
    constexpr int front = 2, rear = 6;
    constexpr double step = std::numbers::pi / (2 * rear);
    const double drop = m.maskHeight * .49 * cm;
    const Vec3 centre = fit.pivot(Head) + Vec3{0, fit.length(Head) - drop, 0};
    // Fractions along each blade, across its thickness and across the gap between rays.
    const Part blade{"blade",
                     "leaf",
                     sides,
                     {{0, 0, .45, -1.14, 1.14},
                      {.35, 0, .94, -1.08, 1.08},
                      {.6, 0, .78, -.77, .77},
                      {1, 0, .055, -.04, .04}}};
    for (int i = -front; i <= rear; ++i) {
        const double angle = i * step;
        const double up = std::cos(angle), back = std::sin(angle);
        const Vec3 root = centre + Vec3{0, m.maskHeight * .41 * up, -m.maskDepth * .41 * back} * cm;
        const int joint = b.joint("crest" + std::to_string(i + front + 1), Head, root);
        // Stagger the tips laterally. A flat row disappears edge-on during a turn.
        const double spread = std::abs(i) == 1 ? -.56 * i
                              : i <= front     ? double(i) / front
                                               : double(rear - i) / (rear - front);
        const double depth = i < 0 ? m.crestFront / std::sin(front * step) : m.crestReach;
        const Vec3 tip = centre + Vec3{spread * m.crestWidth * .5 * cm, (drop + m.crestHeight * cm) * up,
                                       -depth * cm * back};
        const Vec3 tangent{0, back, up};
        b.add(surface(blade,
                      [&](Vec3 v) {
                          Vec3 axis = math::lerp(root, tip, v.y);
                          axis.x *= smooth01(v.y / .55);
                          const double halfGap = math::length(axis - centre) * std::tan(step * .5);
                          return Vertex{axis + Vec3{v.x * m.crestWidth * .15 * cm, 0, 0} +
                                            tangent * (v.z * halfGap),
                                        rigid(joint)};
                      }),
              material, 0);
    }
}

void append(ModelBuilder& b, const Fit& fit, const Colours& colours, Part part, const Part& topPanel) {
    const std::string_view name = part.name;
    const auto mat = colours.at(part.material);
    const auto draw = [&](auto place, double crease, bool bottom = true, bool top = true) {
        b.add(surface(part, place, bottom, top), mat, crease);
    };
    if (name == "buckle") {
        const auto& base = part.rings.front();
        const auto& end = part.rings.back();
        const double y = (base.y + end.y) / 2 + 1;
        const auto v = fit.torso({0, y, edited(base, fit.shape, false).front - 2}, true);
        buckle(b, mat, v.point, v.influence, base.radius * px * .85, (end.y - base.y) * px * .49);
    } else if (name.starts_with("petal")) {
        draw(
            [&](Vec3 v) {
                v.x += 2;
                v.z = panelDepth(topPanel, v.x, v.y) + (v.z - 19) + .4;
                return fit.torso(v);
            },
            55);
    } else if (name == "neck") {
        draw(
            [&](Vec3 v) {
                const double t = (v.y - 289) / 12;
                const Vec3 axis = math::lerp(fit.pivot(Neck), fit.pivot(Head), t);
                return Vertex{axis + Vec3{v.x, 0, v.z} * px, blend(Neck, Head, smooth01((t - .55) / .65))};
            },
            55);
    } else if (name == "mask" || name == "visor" || name == "Leye" || name == "Reye") {
        draw(
            [&](Vec3 v) {
                if (name == "mask") {
                    // Taper the lower jaw towards the front point of the chin.
                    const double chin = weight(v.y, 301, 12);
                    v.x *= 1 - .32 * chin;
                    v.z += (14 - v.z) * .62 * chin;
                }
                if (part.material == "eye") {
                    v.y += (std::abs(v.x) - 9) * .35;
                    v.z += .2 - (std::abs(v.x) - 9) * .48;
                }
                return Vertex{fit.head(v), rigid(Head)};
            },
            0);
    } else if (name == "top") {
        part = topPanel;
        b.add(surface(part, [&](Vec3 v) { return fit.torso(v); }), colours.at("trim"), 48);
        vest(b, fit, part, colours);
    } else if (name == "belt" || name == "abdomen" || name == "collar") {
        const bool pelvis = name == "belt";
        if (name == "collar") {
            // A standing collar dips towards the chin and flares behind the neck.
            auto& base = part.rings.front();
            base.radius *= .8;
            auto& lip = part.rings.back();
            lip.y += 6;
            lip.radius += 1;
            lip.back -= 2;
            lip.front -= 1;
            draw(
                [&](Vec3 v) {
                    v.y -= smooth01((v.y - base.y) / (lip.y - base.y)) * smooth01((v.z + 6) / 17) * 6;
                    return fit.torso(v);
                },
                40);
            return;
        }
        if (name == "belt") {
            part.rings.front().y += 2;
            part.rings.front().radius -= 1.65;
            part.rings.back().radius += .65;
        }
        for (auto& row : part.rings) {
            if (name == "abdomen") {
                // Tuck the rear seam under the belt, also at maximum depth.
                row.back += 2.6 * weight(row.y, 220, 12);
                row.radius += 2.8 * weight(row.y, 219, 14) + 2.3 * weight(row.y, 251, 16);
            }
            row = edited(row, fit.shape, false);
        }
        if (name == "abdomen") {
            smoothProfile(part);
        }
        if (name == "belt") {
            loops(b, fit, part, colours.at("fabric"));
        }
        draw([&](Vec3 v) { return fit.torso(v, pelvis); }, 52, name != "abdomen", name != "abdomen");
    } else {
        if (!name.starts_with('L') && !name.starts_with('R')) {
            throw std::runtime_error("Missing side for section: " + part.name);
        }
        const auto side = name.front() == 'L' ? Side::Left : Side::Right;
        const auto key = name.substr(name.size() > 1 && name[1] == '_' ? 2 : 1);
        if (key == "upper" || key == "lower" || key == "hand" || key.starts_with("wrist") ||
            key.starts_with("elbow")) {
            if (key == "hand") {
                palm(b, fit, side, part.sides, mat);
                return;
            }
            if (key == "upper") {
                const auto base = part.rings.back();
                for (double t : {.64, .96}) {
                    const double scale = std::sqrt(1 - t * t);
                    const double h = 7 * t;
                    part.rings.push_back({base.y + h * std::cos(armAngle),
                                          base.x - (side == Side::Left ? 1 : -1) * h * std::sin(armAngle),
                                          base.radius * scale, base.back * scale, base.front * scale});
                }
            }
            if (key == "upper" || key == "lower") {
                smoothProfile(part);
            }
            draw([&](Vec3 v) { return fit.arm(v, side, key); }, 45);
        } else if (key.starts_with("stud")) {
            const auto& centre = part.rings[part.rings.size() / 2];
            const auto v = fit.leg({side == Side::Left ? 15. : -15., centre.y, 15.2}, side, key);
            buckle(b, mat, v.point, v.influence, .028, .019);
        } else if (key == "sole") {
            // Fan each cap from the ball of the foot. The toe hinge then has a contact
            // vertex of its own instead of a diagonal spanning the bend from heel to tip.
            Patch sole = surface(part, [&](Vec3 v) { return fit.leg(v, side, key); }, false, false);
            const auto n = static_cast<std::uint32_t>(part.sides);
            const auto last = static_cast<std::uint32_t>(sole.points.size()) - n;
            const auto ball = fit.model(fit.bind.points[sided(BallR, side)]);
            const auto toes = rigid(sided(ToesR, side));
            const auto a = sole.point(ball, toes);
            const auto c = sole.point({ball.x, sole.points[last].y, ball.z}, toes);
            for (std::uint32_t i = 0; i < n; ++i) {
                const auto j = (i + 1) % n;
                sole.triangle(a, i, j);
                sole.triangle(c, last + j, last + i);
            }
            b.add(sole, mat, 15);
        } else if (key == "thigh" || key == "shin" || key == "boot" || key.starts_with("band") ||
                   key.starts_with("knee")) {
            if (key == "thigh") {
                for (auto& row : part.rings) {
                    row = edited(row, fit.shape, true);
                }
            }
            if (key == "thigh" || key == "shin") {
                smoothProfile(part);
            }
            if (key == "knee") {
                kneecap(b, fit, side, colours);
            }
            draw([&](Vec3 v) { return fit.leg(v, side, key); }, key == "boot" ? 15 : 50,
                 key != "boot" && key != "shin", key != "thigh");
        } else {
            throw std::runtime_error("Unknown biped section: " + part.name);
        }
    }
}

} // namespace

model::Model build(const Body& body, const Design& design, Measurements shape) {
    ModelBuilder builder("Biped shell");
    const auto colours = materials(builder, design);
    for (const char* key : {"shell", "trim", "fabric", "sole"}) {
        if (!colours.contains(key)) {
            throw std::runtime_error(std::string("Missing palette colour: ") + key);
        }
    }
    for (const auto& d : dimensions) {
        const auto centre = design.cm.*d.value;
        auto& current = shape.*d.value;
        if (!std::isfinite(current) || !std::isfinite(centre) || centre <= 0) {
            throw std::runtime_error(std::string("Invalid measurement: ") + d.key);
        }
        current = std::clamp(current, centre * (1 - editLimit), centre * (1 + editLimit));
    }
    const Fit fit(body, shape);
    for (const auto& bone : body.skeleton().bones()) {
        builder.joint(bone.id, bone.parent, fit.pivot(static_cast<Bone>(bone.index)));
    }
    const auto top = std::ranges::find(design.parts, "top", &Part::name);
    if (top == design.parts.end()) {
        throw std::runtime_error("Missing top section");
    }
    Part panel = *top;
    for (auto& row : panel.rings) {
        // Leave room for the shoulder caps and follow the rib cage down to the vest hem.
        row.radius += .8 * weight(row.y, 286, 10) - .85 * weight(row.y, 254, 8);
        row.front -= .9 * weight(row.y, 253, 12);
        row = edited(row, shape, false);
    }
    smoothProfile(panel);
    for (const auto& part : design.parts) {
        if (part.name.starts_with("leaf")) {
            // Keep the five original sections for study(). Fit one continuous fan in play.
            if (part.name == "leaf0") {
                crest(builder, fit, colours.at(part.material), part.sides);
            }
        } else if (part.name == "shorts") {
            shorts(builder, fit, design, colours, part);
        } else if (part.name != "L_hem" && part.name != "R_hem") {
            append(builder, fit, colours, part, panel);
        }
    }
    return builder.finish();
}
} // namespace prkos::bipedShell
