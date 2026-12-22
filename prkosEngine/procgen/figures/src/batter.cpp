#include "prkos/procgen/figures/batter.hpp"

#include "prkos/procgen/construction/mesh.hpp"

#include "prkos/motion/biped/pose.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

namespace prkos::figures {
namespace {
using namespace construction;
using biped::Bone;
using biped::Side;
constexpr double pi = std::numbers::pi;

// The names character::BipedSkin drives the fingers by: thumb1_R ... pinky3_L.
constexpr std::array<const char*, 5> fingerNames{"thumb", "index", "middle", "ring", "pinky"};
// The four fingers of the prototype's empty hand are one paddle as broad as the knuckles; here they are four
// across that breadth (in quarters of it, the index forward), a little shorter toward the little finger [D].
constexpr std::array<double, 4> fingerPlace{3, 1, -1, -3};
constexpr std::array<double, 4> fingerLength{0.95, 1, 0.97, 0.82};

// Points round each kind of ring: enough for round shading at a character's size on screen, within the
// triangle budget.
constexpr int torsoPoints = 20;
constexpr int armPoints = 12;
constexpr int legPoints = 14;
constexpr int footPoints = 12;
constexpr int solePoints = 10;
constexpr int neckPoints = 14;
constexpr int headPoints = 18;
constexpr int fingerPoints = 6;

// A chain of joints a tube follows: the joints in order and, between each two, where along the tube (cm) the
// surface passes from one to the next and over how far to either side.
struct Chain {
    std::vector<int> joints;
    std::vector<double> at;
    std::vector<double> radius;

    Influence influence(double s) const {
        for (std::size_t i = 0; i < at.size(); ++i) {
            if (s < at[i] + radius[i]) {
                return blend(joints[i], joints[i + 1], smooth01((s - (at[i] - radius[i])) / (2 * radius[i])));
            }
        }
        return rigid(joints.back());
    }
};

// A ring as described: where along the chain it lies (cm) and its points (model metres).
struct KeyRing {
    double s = 0;
    std::vector<Vec3> points;
};

// A tube's rings and where along the chain each lies.
struct Sampled {
    std::vector<Ring> rings;
    std::vector<double> s;

    // The rings from the one at `from` to the one at `to` (cm along the chain), both included.
    std::vector<Ring> between(double from, double to) const {
        std::vector<Ring> out;
        for (std::size_t i = 0; i < rings.size(); ++i) {
            if (s[i] >= from - 1e-9 && s[i] <= to + 1e-9) {
                out.push_back(rings[i]);
            }
        }
        return out;
    }
};

// The tube's rings: the described ones and more between them (each point on the straight line between its
// neighbours, as the prototype's hull of two rings is) every `step` cm, and every `fine` cm across a joint so
// that the bend is smooth.
Sampled sample(std::vector<KeyRing> keys, const Chain& chain, double step, double fine) {
    std::stable_sort(keys.begin(), keys.end(), [](const KeyRing& a, const KeyRing& b) { return a.s < b.s; });
    const double s0 = keys.front().s;
    const double s1 = keys.back().s;
    std::vector<double> at;
    for (const KeyRing& k : keys) {
        at.push_back(k.s);
    }
    std::vector<double> extra;
    for (int i = 1; s0 + i * step < s1; ++i) {
        extra.push_back(s0 + i * step);
    }
    for (std::size_t j = 0; j < chain.at.size(); ++j) {
        for (double s = chain.at[j] - chain.radius[j]; s <= chain.at[j] + chain.radius[j] + 1e-9; s += fine) {
            extra.push_back(s);
        }
    }
    std::sort(extra.begin(), extra.end());
    // A ring closer than this to one kept already would only add slivers.
    const double gap = 0.4 * fine;
    for (const double s : extra) {
        bool clear = s > s0 && s < s1;
        for (const double kept : at) {
            clear = clear && std::abs(kept - s) > gap;
        }
        if (clear) {
            at.push_back(s);
        }
    }
    std::sort(at.begin(), at.end());

    Sampled out;
    std::size_t k = 0;
    for (const double s : at) {
        while (k + 2 < keys.size() && keys[k + 1].s < s) {
            ++k;
        }
        const KeyRing& a = keys[k];
        const KeyRing& b = keys[std::min(k + 1, keys.size() - 1)];
        const double t = b.s > a.s ? std::clamp((s - a.s) / (b.s - a.s), 0.0, 1.0) : 0.0;
        Ring ring;
        for (std::size_t i = 0; i < a.points.size(); ++i) {
            ring.points.push_back(math::lerp(a.points[i], b.points[i], t));
        }
        ring.influence = chain.influence(s);
        out.rings.push_back(std::move(ring));
        out.s.push_back(s);
    }
    return out;
}

// A ring across a bone (the torso's, a limb's, the head's): centre in the bone's frame, half depth along x,
// half width along z (cm).
std::vector<Vec3> across(Vec3 centre, double halfDepth, double halfWidth, int count) {
    return ellipse(centre, {halfDepth, 0, 0}, {0, 0, halfWidth}, count);
}
// A ring across the foot, at right angles to its length: centre, half height along y, half width along z.
std::vector<Vec3> acrossFoot(Vec3 centre, double halfHeight, double halfWidth, int count) {
    return ellipse(centre, {0, halfHeight, 0}, {0, 0, halfWidth}, count);
}
// The rings of a shoe's upper and of its sole at a section across the foot (cm, in the section's bone): the
// upper standing on the sole, so that the sole's light band shows under it all round, as the prototype paints
// it over the shoe.
std::vector<Vec3> shoeRing(const biped::Section& c, double soleCm) {
    const double raised = 0.3 * soleCm;
    return acrossFoot({c.x, c.y + raised, 0}, c.halfDepth - raised, c.halfWidth, footPoints);
}
std::vector<Vec3> soleRing(const biped::Section& c, double soleCm) {
    return acrossFoot({c.x, c.y - c.halfDepth + soleCm / 2, 0}, soleCm / 2, c.halfWidth + 0.2, solePoints);
}

// The body in its bind pose, and the way from a bone's frame (cm) to the model (glTF metres, soles on 0).
struct Frame {
    const biped::Body& body;
    rig::Solved bind;
    double unitsPerMetre = 25;
    double lift = 0; ///< Metres the bind pose is raised by to stand on Y = 0.

    explicit Frame(const biped::Body& b)
        : body(b), bind(biped::bindPose(b)), unitsPerMetre(b.unitsPerCm() * 100) {
        // (near enough: the finished model is set down on Y = 0 by its lowest point)
        double lowest = -std::numeric_limits<double>::infinity();
        for (const Side s : biped::sides) {
            for (const biped::Point p : {biped::HeelR, biped::BallR, biped::TipR}) {
                lowest = std::max(lowest, bind.points[biped::sided(p, s)].y);
            }
        }
        lift = lowest / unitsPerMetre;
    }
    // The rig's world (units, y down, z away; facing +x) to glTF (metres, +Y up, facing +Z, left at +X).
    Vec3 model(int bone, Vec3 cm) const {
        const Vec3 w = bind.at(bone, cm);
        return {w.z / unitsPerMetre, -w.y / unitsPerMetre + lift, w.x / unitsPerMetre};
    }
    std::vector<Vec3> models(int bone, const std::vector<Vec3>& cm) const {
        std::vector<Vec3> out;
        out.reserve(cm.size());
        for (const Vec3& p : cm) {
            out.push_back(model(bone, p));
        }
        return out;
    }
    double boneLength(Bone bone) const {
        return math::length(body.bone(bone).to);
    }
};

struct Materials {
    int skin, top, pants, shoe, sole, hair, crest, eye;
};

// The torso: through its sections, the hips to the waist in the trousers' colour, the rest the top.
void addTorso(ModelBuilder& b, const Frame& f, const Materials& m) {
    const biped::BodySpec& d = f.body.spec();
    if (d.torso.size() < 2) {
        return;
    }
    // Along the torso is up: the spine is straight in the bind pose.
    const auto height = [&](int bone, Vec3 cm) { return f.model(bone, cm).y * 100; };
    Chain chain{{biped::Pelvis, biped::Spine1, biped::Spine2, biped::Spine3}, {}, {}};
    for (const Bone bone : {biped::Spine1, biped::Spine2, biped::Spine3}) {
        chain.at.push_back(height(bone, {}));
    }
    for (std::size_t i = 0; i < chain.at.size(); ++i) {
        const double below = i == 0 ? height(biped::Pelvis, {}) : chain.at[i - 1];
        const double above = i + 1 < chain.at.size() ? chain.at[i + 1] : height(biped::Neck, {});
        chain.radius.push_back(std::min(4.0, 0.4 * std::min(chain.at[i] - below, above - chain.at[i])));
    }
    std::vector<KeyRing> keys;
    for (const biped::Section& c : d.torso) {
        keys.push_back({height(c.bone, {c.x, c.y, 0}),
                        f.models(c.bone, across({c.x, c.y, 0}, c.halfDepth, c.halfWidth, torsoPoints))});
    }
    // The seat: the hips carried down over the thighs' tops, where the prototype's hulls of the thighs make
    // them, so that the thighs leave the trousers smoothly [D].
    const biped::Section& hips = d.torso.front();
    // (a rounded box of a section, not an ellipse: full in front of the thighs)
    std::vector<Vec3> box;
    for (int k = 0; k < torsoPoints; ++k) {
        const double a = 2 * pi * k / torsoPoints;
        const auto rounded = [](double v) { return std::copysign(std::pow(std::abs(v), 2.0 / 3), v); };
        box.push_back({hips.x + hips.halfDepth * rounded(std::cos(a)), hips.y - 7,
                       hips.halfWidth * rounded(std::sin(a))});
    }
    keys.push_back({height(hips.bone, {hips.x, hips.y - 7, 0}), f.models(hips.bone, box)});
    std::stable_sort(keys.begin(), keys.end(), [](const KeyRing& a, const KeyRing& c) { return a.s < c.s; });
    const double bottom = keys.front().s;
    const double waist = height(d.torso[1].bone, {d.torso[1].x, d.torso[1].y, 0});
    const Sampled rings = sample(keys, chain, 3, 1.2);
    // The seat is rounded down between the thighs, the shoulders slope up to the neck.
    b.add(loft(rings.between(bottom, waist), 0.035, -1), m.pants);
    b.add(loft(rings.between(waist, rings.s.back()), -1, 0.04), m.top);
}

// An arm: the upper arm, the forearm and the palm to the knuckles, one tube bent at the elbow and the wrist.
void addArm(ModelBuilder& b, const Frame& f, const Materials& m, Side side) {
    const biped::LimbShapes& limbs = f.body.spec().limbs;
    if (limbs.upperarm.empty() || limbs.forearm.empty() || limbs.hand.empty()) {
        return;
    }
    const double out = side == Side::Right ? 1 : -1;
    const Bone upper = biped::sided(biped::UpperarmR, side);
    const Bone fore = biped::sided(biped::ForearmR, side);
    const Bone hand = biped::sided(biped::HandR, side);
    const double lu = f.boneLength(upper);
    const double lf = f.boneLength(fore);
    const double lh = f.boneLength(hand);
    std::vector<KeyRing> keys;
    const auto add = [&](Bone bone, const std::vector<biped::LimbRing>& rings, double from, double length) {
        for (const biped::LimbRing& r : rings) {
            if (r.t > 1) {
                continue; // the fist's curled fingers: here the fingers are fingers
            }
            keys.push_back(
                {from + r.t * length, f.models(bone, across({r.centreX, -r.t * length, out * r.centreZ},
                                                            r.halfDepth, r.halfWidth, armPoints))});
        }
    };
    add(upper, limbs.upperarm, 0, lu);
    add(fore, limbs.forearm, lu, lf);
    add(hand, limbs.hand, lu + lf, lh);
    const Chain chain{{upper, fore, hand}, {lu, lu + lf}, {3, 2}};
    const Sampled rings = sample(keys, chain, 3.5, 1.2);
    // A round shoulder over the joint; the palm closed just beyond the knuckles, where the fingers start.
    const biped::LimbRing& top = limbs.upperarm.front();
    b.add(loft(rings.rings, 0.009 * std::max(top.halfDepth, top.halfWidth), 0.01), m.skin);
}

// A leg: the thigh and the shank, one tube bent at the knee, round at the hip and the ankle.
void addLeg(ModelBuilder& b, const Frame& f, const Materials& m, Side side) {
    const biped::LimbShapes& limbs = f.body.spec().limbs;
    if (limbs.thigh.empty() || limbs.shank.empty()) {
        return;
    }
    const double out = side == Side::Right ? 1 : -1;
    const Bone thigh = biped::sided(biped::ThighR, side);
    const Bone shank = biped::sided(biped::ShankR, side);
    const double lt = f.boneLength(thigh);
    const double ls = f.boneLength(shank);
    std::vector<KeyRing> keys;
    const auto add = [&](Bone bone, const std::vector<biped::LimbRing>& rings, double from, double length) {
        for (const biped::LimbRing& r : rings) {
            keys.push_back(
                {from + r.t * length, f.models(bone, across({r.centreX, -r.t * length, out * r.centreZ},
                                                            r.halfDepth, r.halfWidth, legPoints))});
        }
    };
    add(thigh, limbs.thigh, 0, lt);
    add(shank, limbs.shank, lt, ls);
    // (its top bends with the hip as the knee does: from the pelvis to the thigh over the hip's joint)
    const Chain chain{{biped::Pelvis, thigh, shank}, {0, lt}, {5, 3.5}};
    const Sampled rings = sample(keys, chain, 4, 1.4);
    // Up into the hips; at the ankle the trousers end round, over the shoe.
    const biped::LimbRing& ankle = limbs.shank.back();
    b.add(loft(rings.rings, 0.06, 0.01 * std::max(ankle.halfDepth, ankle.halfWidth)), m.pants);
}

// A shoe through the foot's and the toes' sections, bent at the ball, and its light sole: the same sections
// cut to their lowest `soleCm`, a little broader so that the band shows.
void addFoot(ModelBuilder& b, const Frame& f, const Materials& m, Side side) {
    const biped::BodySpec& d = f.body.spec();
    if (d.foot.empty()) {
        return;
    }
    const Bone foot = biped::sided(biped::FootR, side);
    const Bone toes = biped::sided(biped::ToesR, side);
    const double ball = f.body.bone(toes).at.x; // the toes' joint, along the foot
    std::vector<KeyRing> shoe;
    std::vector<KeyRing> sole;
    const double so = d.soleCm;
    const auto add = [&](const biped::Section& c, double from) {
        const Bone bone = biped::sided(c.bone, side);
        const double s = from + c.x;
        if (!shoe.empty() && s <= shoe.back().s + 1e-6) {
            return; // the ball's section, shared by the foot and the toes
        }
        shoe.push_back({s, f.models(bone, shoeRing(c, so))});
        sole.push_back({s, f.models(bone, soleRing(c, so))});
    };
    for (const biped::Section& c : d.foot) {
        add(c, 0);
    }
    for (const biped::Section& c : d.toes) {
        add(c, ball);
    }
    if (shoe.size() < 2) {
        return;
    }
    const Chain chain{{foot, toes}, {ball}, {1.5}};
    b.add(loft(sample(shoe, chain, 3.5, 1).rings, 0.012, 0.008), m.shoe);
    if (so > 0) {
        b.add(loft(sample(sole, chain, 3.5, 1).rings, 0.0025, 0.0025), m.sole);
    }
}

// The neck: a tube along its bone, from inside the chest to inside the head.
void addNeck(ModelBuilder& b, const Frame& f, const Materials& m) {
    const std::array<double, 2>& r = f.body.spec().radii.neck;
    const Vec3 to = f.body.bone(biped::Neck).to;
    const double len = math::length(to);
    if (len <= 0 || r[0] <= 0) {
        return;
    }
    const Vec3 axis = to * (1 / len);
    const Vec3 side{0, 0, 1};
    const Vec3 front = math::normalized(math::cross(side, axis)) * -1;
    std::vector<KeyRing> keys;
    for (const auto& [s, radius] : {std::pair{-2.5, r[0]}, std::pair{0.0, r[0]}, std::pair{len, r[1]},
                                    std::pair{len + 2.5, 0.95 * r[1]}}) {
        keys.push_back(
            {s, f.models(biped::Neck, ellipse(axis * s, front * radius, side * radius, neckPoints))});
    }
    const Chain chain{{biped::Spine3, biped::Neck, biped::Head}, {0, len}, {2, 2}};
    b.add(loft(sample(keys, chain, 2.5, 0.8).rings, 0.03, 0.03), m.skin);
}

// The head: the hull of its sections in the skin's colour; the shaved sides as stubble - the upper four
// sections moved back and up and a little larger -, and the face - the sections from the brow down moved
// forward -, as the prototype layers them; the eyes on the face, and the mohawk's spikes along the scalp.
void addHead(ModelBuilder& b, const Frame& f, const Materials& m) {
    const biped::BodySpec& d = f.body.spec();
    if (d.head.size() < 4) {
        return;
    }
    const auto ring = [&](const biped::Section& c, double dx, double dy, double k) {
        return across({c.x + dx, c.y + dy, 0}, c.halfDepth * k, c.halfWidth * k, headPoints);
    };
    std::vector<Vec3> skin;
    std::vector<Vec3> hair;
    std::vector<Vec3> face;
    for (std::size_t i = 0; i < d.head.size(); ++i) {
        const auto add = [](std::vector<Vec3>& to, const std::vector<Vec3>& from) {
            to.insert(to.end(), from.begin(), from.end());
        };
        add(skin, ring(d.head[i], 0, 0, 1));
        if (i <= 3) {
            add(hair, ring(d.head[i], -1.6, 0.5, 1.05));
        }
        if (i >= 3) {
            // (its top edge, at the brow, tucked into the skull: no ledge across the eyes)
            add(face, i == 3 ? ring(d.head[i], 0, 0, 0.97) : ring(d.head[i], 0.6, 0, 1));
        }
    }
    const auto shell = [&](const std::vector<Vec3>& cm, int material) {
        Patch p = hull(cm, std::vector<Influence>(cm.size(), rigid(biped::Head)));
        Patch placed = p;
        for (Vec3& q : placed.points) {
            q = f.model(biped::Head, q);
        }
        b.add(placed, material, 70);
        return p;
    };
    const Patch skullCm = shell(skin, m.skin);
    shell(hair, m.hair);
    const Patch faceCm = shell(face, m.skin);

    // The eyes: where the line from each eye's point along its look leaves the head (the skull or the face,
    // whichever is further out), a dark lens set into it.
    const auto exitOf = [](const Patch& convex, Vec3 from, Vec3 along) {
        double exit = std::numeric_limits<double>::infinity();
        for (const auto& t : convex.triangles) {
            const Vec3 a = convex.points[t[0]];
            const Vec3 n = math::normalized(math::cross(convex.points[t[1]] - a, convex.points[t[2]] - a));
            const double towards = math::dot(n, along);
            if (towards > 1e-9) {
                exit = std::min(exit, math::dot(n, a - from) / towards);
            }
        }
        return exit;
    };
    for (const Vec3 eye : d.eyes) {
        const Vec3 look = math::normalized(Vec3{1, 0, eye.z / 4});
        const double exit = std::max(exitOf(skullCm, eye, look), exitOf(faceCm, eye, look));
        if (!std::isfinite(exit)) {
            continue;
        }
        const Vec3 centre = eye + look * (exit - 0.2);
        const std::array<Vec2, 5> profile{{{-0.5, 0}, {-0.3, 0.8}, {0, 1}, {0.3, 0.8}, {0.5, 0}}};
        Patch lens = revolve(centre, look, {0, 1, 0}, profile, 10, rigid(biped::Head), 0.9);
        for (Vec3& q : lens.points) {
            q = f.model(biped::Head, q);
        }
        b.add(lens, m.eye);
    }
}

// The mohawk: one spike per arc of the crest (its base on the scalp, as wide as the crest, its tip out along
// the scalp's normal and raked forward), each tip on a joint of its own that sweeps about the spike's base.
void addCrest(ModelBuilder& b, const Frame& f, const Materials& m) {
    if (!f.body.spec().crest) {
        return;
    }
    const biped::Crest& c = *f.body.spec().crest;
    const auto arc = [&](double th) {
        return Vec2{c.centre.x + c.axes.x * std::cos(th), c.centre.y + c.axes.y * std::sin(th)};
    };
    const auto normal = [&](double th) {
        const Vec2 n{std::cos(th) / c.axes.x, std::sin(th) / c.axes.y};
        return n * (1 / math::length(n));
    };
    const double w = c.halfWidthCm;
    for (int i = 0; i < c.spikes; ++i) {
        const double t0 = (c.fromDeg + (c.toDeg - c.fromDeg) * i / c.spikes) * pi / 180;
        const double t1 = (c.fromDeg + (c.toDeg - c.fromDeg) * (i + 1) / c.spikes) * pi / 180;
        const double tm = (t0 + t1) / 2;
        const double u = (i + 0.5) / c.spikes;
        const double h =
            c.heightCm[0] + (c.heightCm[1] - c.heightCm[0]) * std::sin(pi * std::min(1.0, u * 1.6));
        const Vec2 a0 = arc(t0);
        const Vec2 a1 = arc(t1);
        const Vec2 am = arc(tm);
        const Vec2 tip = am + normal(tm) * h - (a1 - a0) * 0.6;
        const int joint =
            b.joint("crest" + std::to_string(i + 1), biped::Head, f.model(biped::Head, {am.x, am.y, 0}));
        const std::array<Vec3, 5> cm{
            {{a0.x, a0.y, -w}, {a0.x, a0.y, w}, {a1.x, a1.y, -w}, {a1.x, a1.y, w}, {tip.x, tip.y, 0}}};
        std::vector<Vec3> points;
        for (const Vec3& p : cm) {
            points.push_back(f.model(biped::Head, p));
        }
        const std::array<Influence, 5> weights{rigid(biped::Head), rigid(biped::Head), rigid(biped::Head),
                                               rigid(biped::Head), rigid(joint)};
        b.add(hull(points, weights), m.crest, 25);
    }
}

// The hand's fingers: four across the knuckles and a thumb, each a tube through its joints, modelled straight
// as the skin contract asks (character::BipedSkin bends them).
void addFingers(ModelBuilder& b, const Frame& f, const Materials& m, Side side) {
    const biped::Fingers& fingers = f.body.spec().fingers;
    const Bone hand = biped::sided(biped::HandR, side);
    const double lh = f.boneLength(hand);
    const std::string suffix = side == Side::Right ? "_R" : "_L";
    // The palm faces -z on the right hand, +z on the left.
    const double palm = side == Side::Right ? -1 : 1;

    // A finger along `axis` from `base` (hand frame, cm): its joints `length` apart, its rings `half` broad
    // along `broad` and `thick` thick, from inside the palm to the round tip.
    const auto finger = [&](const char* name, Vec3 base, Vec3 axis, Vec3 broad,
                            const std::array<double, 3>& length, const std::array<double, 4>& half,
                            const std::array<double, 4>& thick) {
        broad = math::normalized(broad - axis * math::dot(broad, axis));
        const Vec3 deep = math::normalized(math::cross(axis, broad));
        std::array<int, 3> joints{};
        double along = 0;
        for (std::size_t k = 0; k < 3; ++k) {
            joints[k] = b.joint(name + std::to_string(k + 1) + suffix, k == 0 ? hand : joints[k - 1],
                                f.model(hand, base + axis * along));
            along += length[k];
        }
        const double total = along;
        std::vector<KeyRing> keys;
        const auto ring = [&](double s, double w, double t) {
            keys.push_back({s, f.models(hand, ellipse(base + axis * s, broad * w, deep * t, fingerPoints))});
        };
        ring(-1.0, half[0], thick[0]);
        ring(0, half[0], thick[0]);
        ring(length[0], half[1], thick[1]);
        ring(length[0] + length[1], half[2], thick[2]);
        ring(total - thick[3], half[3], thick[3]);
        const Chain chain{
            {hand, joints[0], joints[1], joints[2]}, {0, length[0], length[0] + length[1]}, {0.5, 0.45, 0.4}};
        b.add(loft(sample(keys, chain, 2.2, 0.6).rings, 0, 0.01 * thick[3]), m.skin);
    };

    // The thumb from the palm's side near the wrist, down along the index finger and toward the palm (as
    // modelled on the batter's design-B skin, scaled by the hand) [D].
    const double hb = fingers.halfBreadthCm[0];
    const double ht = fingers.halfThicknessCm[0];
    finger(fingerNames[0], {0.8 * hb, -0.42 * lh, palm * ht},
           math::normalized(Vec3{0.45, -0.84, 0.33 * palm}), {1, 0, 0}, {0.46 * lh, 0.38 * lh, 0.32 * lh},
           {1.2 * ht, 1.05 * ht, 0.9 * ht, 0.8 * ht}, {1.0 * ht, 0.88 * ht, 0.75 * ht, 0.68 * ht});
    for (std::size_t i = 0; i < 4; ++i) {
        const double x = hb / 4 * fingerPlace[i];
        const double k = fingerLength[i];
        const auto& fl = fingers.lengthCm;
        const auto& fb = fingers.halfBreadthCm;
        const auto& ft = fingers.halfThicknessCm;
        // Each a quarter of the knuckles' breadth, with a little room between them.
        const double q = 0.92 / 4;
        finger(fingerNames[i + 1], {x, -lh, 0}, {0, -1, 0}, {1, 0, 0}, {fl[0] * k, fl[1] * k, fl[2] * k},
               {fb[0] * q, fb[1] * q, fb[2] * q, fb[2] * q * 0.9}, {ft[0], ft[1], ft[2], ft[2] * 0.85});
    }
}

} // namespace

model::Model batterModel(const biped::Body& body, const BatterLook& look) {
    const Frame f(body);
    ModelBuilder b("batter (generated)");
    const rig::Skeleton& skeleton = body.skeleton();
    for (int i = 0; i < skeleton.boneCount(); ++i) {
        b.joint(skeleton.bone(i).id, skeleton.bone(i).parent, f.model(i, Vec3{}));
    }
    const float cloth = look.clothRoughness;
    const Materials m{b.material("skin", look.skin, look.skinRoughness, 0),
                      b.material("top", look.top, cloth, 0),
                      b.material("trousers", look.pants, cloth, 0),
                      b.material("shoes", look.shoe, 0.7f, 0),
                      b.material("soles", look.sole, 0.8f, 0),
                      b.material("stubble", look.hair, 1, 0),
                      b.material("mohawk", look.crest, 0.75f, 0),
                      b.material("eyes", look.eye, 0.3f, 0)};

    // Joints first, so that their order is the bones', the fingers', then the crest's.
    for (const Side s : biped::sides) {
        addFingers(b, f, m, s);
    }
    addCrest(b, f, m);
    addTorso(b, f, m);
    addNeck(b, f, m);
    addHead(b, f, m);
    for (const Side s : biped::sides) {
        addArm(b, f, m, s);
        addLeg(b, f, m, s);
        addFoot(b, f, m, s);
    }
    model::Model out = b.finish();
    setDown(out);
    return out;
}

model::Model batModel(const biped::Body& body, const BatterLook& look) {
    const int held = body.attachment("bat");
    const rig::AttachmentSpec* bat =
        held >= 0 ? &body.skeleton().attachments()[static_cast<std::size_t>(held)].spec : biped::item("bat");
    ModelBuilder b("bat (generated)");
    b.joint("root", -1, {});
    const int wood = b.material("bat", look.bat, look.batRoughness, 0);
    const std::vector<Vec2>& radii = bat->profile;
    const double length = bat->lengthCm;
    const auto radius = [&](double s) {
        for (std::size_t i = 1; i < radii.size(); ++i) {
            if (s <= radii[i].x) {
                const Vec2 a = radii[i - 1];
                const Vec2 c = radii[i];
                return a.y + (c.y - a.y) * (s - a.x) / (c.x - a.x != 0 ? c.x - a.x : 1);
            }
        }
        return radii.empty() ? 1.0 : radii.back().y;
    };
    // The profile turned about +Y: a bevelled knob, the handle, the taper, the barrel's round end.
    const double end = std::min(0.7 * radius(length), length / 4);
    std::vector<double> at{0.4};
    for (const Vec2 r : radii) {
        if (r.x > 0.4 && r.x < length - end) {
            at.push_back(r.x);
        }
    }
    for (double s = 2; s < length - end; s += 2) {
        at.push_back(s);
    }
    at.push_back(length - end);
    std::sort(at.begin(), at.end());
    at.erase(std::unique(at.begin(), at.end(), [](double a, double c) { return std::abs(a - c) < 0.5; }),
             at.end());
    std::vector<Vec2> profile{{0, 0}, {0, 0.75 * radius(0) / 100}};
    for (const double s : at) {
        profile.push_back({s / 100, radius(s) / 100});
    }
    const double r = radius(length - end);
    for (const double th : {pi / 6, pi / 3}) {
        profile.push_back({(length - end + end * std::sin(th)) / 100, r * std::cos(th) / 100});
    }
    profile.push_back({length / 100, 0});
    b.add(revolve({}, {0, 1, 0}, {0, 0, 1}, profile, 16, rigid(0)), wood, 50);
    return b.finish();
}

} // namespace prkos::figures
