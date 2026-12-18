// engine.biped.helpers: the helpers shared by prkos::biped's motion generators (table lookups, the trunk's
// lean, the hash and the idle's weight shifts, a stop's absorption, the crouch's shape, what the hands
// hold, the body's spheres and their depth, the knee's direction, the foot's pitch, a leg to a shoe tip,
// an arm to a wrist target, coordinate descent, a palm laid flat, the landing prediction) against values
// recorded from the animation prototype (.local/player-port/traces/bipedHelpers.js).
#include "bipedReference.hpp"
#include "motion/biped/src/common.hpp"
#include "motion/biped/src/landingPrediction.hpp"
#include "motion/biped/src/limbs.hpp"
#include "motion/biped/src/surface.hpp"
#include "prkos/motion/biped/brake.hpp"
#include "prkos/motion/biped/crouch.hpp"
#include "prkos/motion/biped/idle.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

using namespace prkos;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::quat;
using bipedReference::vec3;
namespace detail = biped::detail;

namespace {

void compareRows(reference::Check& check, const auto& rows, const Json& j, const std::string& what) {
    for (std::size_t r = 0; r < rows.size(); ++r) {
        for (std::size_t c = 0; c < rows[r].size(); ++c) {
            check.near(rows[r][c], j[r][c], what);
        }
    }
}

void compareValues(reference::Check& check, const auto& values, const Json& j, const std::string& what) {
    check.equal(static_cast<int>(values.size()), static_cast<int>(j.size()), what + " size");
    for (std::size_t i = 0; i < values.size() && i < j.size(); ++i) {
        check.near(values[i], j[i], what);
    }
}

void tables(reference::Check& check, const biped::Tuning& tuning, const Json& doc) {
    for (const Json& c : doc["lerp"]) {
        const double v = number(c["v"]);
        const std::string at = "lerp " + std::to_string(v);
        check.near(detail::lerpTable(tuning.slope.hip, v), c["tab"], at + " tab");
        compareValues(check, detail::lerpTable(tuning.gait.run.ic, v), c["vec2"], at + " vec2");
        compareValues(check, detail::lerpTable(tuning.gait.run.ms, v), c["vec3"], at + " vec3");
        compareRows(check, detail::lerpTable(tuning.gait.run.swingKeys, v), c["keys"], at + " keys");
    }
    const biped::Body body(biped::defaultBodySpec());
    for (const Json& c : doc["leanTrunk"]) {
        std::array<rig::JointParams, rig::maxBones> joints{};
        detail::leanTrunk(joints, number(c["lean"]));
        for (std::size_t i = 0; i < c["j"].size(); ++i) {
            const std::string at = "leanTrunk " + body.skeleton().bone(static_cast<int>(i)).id;
            if (c["j"][i].is_null()) {
                check.require(joints[i].x == 0 && joints[i].y == 0 && joints[i].z == 0, at);
            } else {
                check.near(joints[i], c["j"][i], at);
            }
        }
    }
    for (const Json& c : doc["hash"]) {
        check.near(detail::hash01(number(c[0]), number(c[1])), c[2], "hash01");
    }
    for (const Json& c : doc["weight"]) {
        check.near(biped::idleWeight(tuning.idle.shift, number(c[0]), number(c[1])), c[2], "weight");
    }
    for (const Json& c : doc["brake"]) {
        const std::optional<biped::Absorption> b = biped::brakeAt(tuning, number(c["t"]), number(c["v"]));
        const std::string at =
            "brakeAt " + std::to_string(number(c["t"])) + " " + std::to_string(number(c["v"]));
        check.require(b.has_value() == !c["out"].is_null(), at + " given");
        if (b && !c["out"].is_null()) {
            check.near(b->dropCm, c["out"][0], at + " drop");
            check.near(b->backCm, c["out"][1], at + " back");
            check.near(b->leanDeg, c["out"][2], at + " lean");
        }
    }
    for (const Json& c : doc["crouch"]) {
        biped::Tuning t = tuning;
        t.crouch.depth = number(c["depth"]);
        const biped::Tuning::Crouch s = biped::crouchShape(t);
        const std::string at = "crouchShape " + std::to_string(t.crouch.depth);
        check.near(s.lean, c["lean"], at + " lean");
        check.near(s.drop, c["drop"], at + " drop");
        check.near(s.ahead, c["ahead"], at + " ahead");
        check.near(s.elbow, c["elbow"], at + " elbow");
        check.near(s.dfMax, c["dfMax"], at + " dfMax");
        check.near(s.arm, c["arm"], at + " arm");
        check.near(s.width, c["width"], at + " width");
        check.near(s.stride, c["stride"], at + " stride");
        check.near(s.balance, c["balance"], at + " balance");
        check.near(s.heel.df, c["heelDf"], at + " heel.df");
        check.near(s.heel.soft, c["heelSoft"], at + " heel.soft");
    }
}

void held(reference::Check& check, const biped::Tuning& tuning, const bipedReference::Bodies& bodies,
          const Json& doc) {
    for (const Json& c : doc["held"]) {
        const biped::Body& body = bodies.get(c["body"]);
        const std::string at = "held " + c["body"].get<std::string>();
        for (const biped::Side s : biped::sides) {
            const std::size_t i = biped::index(s);
            check.near(detail::heldInertia(body, tuning, s), c["heldI"][i], at + " heldI");
            for (std::size_t d = 0; d < 3; ++d) {
                check.near(detail::armShare(body, tuning, s, 0.5 * static_cast<double>(d)),
                           c["armShare"][i][d], at + " armShare");
            }
        }
        check.near(detail::thoraxYaw(body, tuning), c["thoraxYaw"], at + " thoraxYaw");
    }
}

void surface(reference::Check& check, const bipedReference::Bodies& bodies, const bipedReference::Tops& tops,
             const Json& doc) {
    const biped::GroundQuery ground(tops);
    int index = 0;
    for (const Json& c : doc["spheres"]) {
        const biped::Body& body = bodies.get(c["body"]);
        const biped::Solved r = biped::solve(body, bipedReference::readPose(c["pose"], body),
                                             bipedReference::readOptions(c["opts"]));
        const std::string at = "spheres " + std::to_string(index++);
        std::size_t n = 0;
        detail::forEachBodySphere(body, r, true, [&](const detail::BodySphere& s) {
            if (n < c["spheres"].size()) {
                const Json& e = c["spheres"][n];
                check.near(s.centre, e[0], at + " " + e[2].get<std::string>() + " centre");
                check.near(s.radiusCm, e[1], at + " " + e[2].get<std::string>() + " radius");
            }
            ++n;
        });
        check.equal(static_cast<int>(n), static_cast<int>(c["spheres"].size()), at + " count");
        for (const Json& p : c["pen"]) {
            const std::optional<biped::GroundQuery> g =
                p[0].get<bool>() ? std::optional<biped::GroundQuery>(ground) : std::nullopt;
            check.near(detail::groundPen(body, r, g, number(p[1]), p[2].get<bool>()), p[3],
                       at + " groundPen");
        }
    }
}

void limbs(reference::Check& check, const bipedReference::Bodies& bodies, const Json& doc) {
    const biped::Body& bat = bodies.bat;
    int index = 0;
    for (const Json& c : doc["knee"]) {
        const biped::Solved r = biped::solve(bat, bipedReference::readPose(c["pose"], bat), {});
        for (const biped::Side s : biped::sides) {
            const Json& e = c["dir"][biped::index(s)];
            const std::optional<math::Vec3> d = detail::kneeDirection(r, s);
            const std::string at = "kneeDir " + std::to_string(index);
            check.require(d.has_value() == !e.is_null(), at + " given");
            if (d && !e.is_null()) {
                check.near(*d, e, at);
            }
        }
        ++index;
    }
    for (const Json& c : doc["footPitch"]) {
        check.near(detail::footPitch(bat, quat(c["q"]), bipedReference::side(c["side"]), number(c["toward"])),
                   c["deg"], "footPitch");
    }
    index = 0;
    for (const Json& c : doc["legToTip"]) {
        const biped::Body& body = bodies.get(c["body"]);
        const biped::Side s = bipedReference::side(c["side"]);
        biped::Pose pose = bipedReference::readPose(c["pose"], body);
        detail::LegToTip o;
        o.solve = bipedReference::readOptions(c["opts"]);
        const biped::Solved r = biped::solve(body, pose, o.solve);
        o.side = number(c["toward"]);
        if (!c["footR"].is_null()) {
            o.footWorld = quat(c["footR"]);
        }
        o.templateFoot = quat(c["tplFootR"]);
        o.pitchDeg = number(c["pitch"]);
        o.out = number(c["out"]);
        o.into = vec3(c["into"]);
        if (!c["pole0"].is_null()) {
            o.pole0 = vec3(c["pole0"]);
        }
        o.w = number(c["w"]);
        const double wall = number(c["wall"]);
        const double unitsPerCm = body.unitsPerCm();
        auto depth = [&](math::Vec3 p, double radiusCm) { return (p.x - wall) / unitsPerCm + radiusCm; };
        const detail::LegToTipResult b = detail::legToTip(body, r, pose, s, vec3(c["tip"]), o, depth);
        const Json& e = c["result"];
        const std::string at = "legToTip " + std::to_string(index++);
        check.near(b.cost, e["cost"], at + " cost");
        check.near(b.kneeDepthCm, e["kneeDepth"], at + " kneeDepth");
        check.near(b.tipOffCm, e["tipOff"], at + " tipOff");
        const auto bone = [&](biped::Bone id) { return static_cast<std::size_t>(biped::sided(id, s)); };
        check.near(pose.rotations[bone(biped::Bone::ThighR)], e["thigh"], at + " thigh");
        check.near(pose.rotations[bone(biped::Bone::ShankR)], e["shank"], at + " shank");
        check.near(pose.rotations[bone(biped::Bone::FootR)], e["foot"], at + " foot");
    }
    index = 0;
    for (const Json& c : doc["armToWrist"]) {
        const biped::Body& body = bodies.get(c["body"]);
        const biped::Side s = bipedReference::side(c["side"]);
        const biped::SolveOptions options = bipedReference::readOptions(c["opts"]);
        std::vector<double> ladder;
        for (const Json& k : c["ladder"]) {
            ladder.push_back(number(k));
        }
        detail::ArmMemo memo; // carried over the frames; the first may start with a turn-out kept
        if (c["memo"].get<bool>() && !c["frames"][0]["memoIn"]["k"].is_null()) {
            memo.k = number(c["frames"][0]["memoIn"]["k"]);
        }
        const std::size_t upperarm = static_cast<std::size_t>(biped::sided(biped::Bone::UpperarmR, s));
        const std::size_t forearm = static_cast<std::size_t>(biped::sided(biped::Bone::ForearmR, s));
        int frame = 0;
        for (const Json& f : c["frames"]) {
            biped::Pose pose = bipedReference::readPose(f["pose"], body);
            const biped::Solved r = biped::solve(body, pose, options);
            const math::Vec3 off = vec3(f["off"]);
            const math::Vec3 base = vec3(f["base"]);
            const math::Vec3 side = vec3(f["side"]);
            const bool follow = f["follow"].get<bool>();
            const double unitsPerCm = body.unitsPerCm();
            const math::Vec3 fixed = r.bones[upperarm].start + off * unitsPerCm;
            auto wrist = [&](const biped::Solved& ra) {
                return follow ? ra.bones[upperarm].start + off * unitsPerCm : fixed;
            };
            auto pole = [&](double k) { return base + side * k; };
            const double wall = f["wall"].is_null() ? 0 : number(f["wall"]);
            auto depthAt = [&](math::Vec3 p, double radiusCm) {
                return (p.x - wall) / unitsPerCm + radiusCm;
            };
            const std::optional<biped::DepthQuery> depth =
                f["wall"].is_null() ? std::nullopt : std::optional<biped::DepthQuery>(depthAt);
            const std::string at =
                "armToWrist " + std::to_string(index) + " frame " + std::to_string(frame++);
            if (c["memo"].get<bool>()) {
                memo.free = f["memoIn"]["free"].get<bool>();
                check.require(memo.k.has_value() == !f["memoIn"]["k"].is_null(), at + " memo in");
            }
            detail::armToWrist(body, r, pose, options, s, wrist, pole, ladder, depth,
                               c["memo"].get<bool>() ? &memo : nullptr);
            check.near(pose.rotations[upperarm], f["upper"], at + " upperarm");
            check.near(pose.rotations[forearm], f["lower"], at + " forearm");
            if (c["memo"].get<bool>()) {
                check.require(memo.k.has_value() == !f["memoK"].is_null(), at + " memo given");
                if (memo.k && !f["memoK"].is_null()) {
                    check.near(*memo.k, f["memoK"], at + " memo");
                }
            }
        }
        ++index;
    }
    for (const Json& c : doc["descend"]) {
        std::array<double, 3> a{number(c["a"][0]), number(c["a"][1]), number(c["a"][2])};
        std::array<std::array<double, 2>, 3> box{};
        for (std::size_t k = 0; k < 3; ++k) {
            box[k] = {number(c["box"][k][0]), number(c["box"][k][1])};
        }
        auto cost = [](const std::array<double, 3>& v) {
            return (v[0] - 3.3) * (v[0] - 3.3) + 2 * ((v[1] + 7.1) * (v[1] + 7.1)) + 0.5 * v[0] * v[1] +
                   std::abs(v[2] - 11);
        };
        std::vector<double> steps(detail::descendSteps.begin(), detail::descendSteps.end());
        if (!c["steps"].is_null()) {
            steps.clear();
            for (const Json& s : c["steps"]) {
                steps.push_back(number(s));
            }
        }
        const double result = detail::descend<3>(a, box, cost, steps);
        check.near(result, c["cost"], "descend cost");
        compareValues(check, a, c["out"], "descend");
    }
    for (const Json& c : doc["layPalm"]) {
        const biped::WristAngles ref{number(c["ref"][0]), number(c["ref"][1]), number(c["ref"][2])};
        const biped::WristAngles a =
            detail::layPalm(bodies.empty, bipedReference::side(c["side"]), quat(c["qU"]),
                            {number(c["fp"][0]), number(c["fp"][1])}, number(c["h2"]), vec3(c["up"]),
                            vec3(c["into"]), ref, number(c["lim"]));
        check.near(a.f, c["out"][0], "layPalm f");
        check.near(a.d, c["out"][1], "layPalm d");
        check.near(a.w, c["out"][2], "layPalm w");
    }
}

void landing(reference::Check& check, const bipedReference::Tops& tops, const Json& doc) {
    const biped::GroundQuery ground(tops);
    int index = 0;
    for (const Json& c : doc["landing"]) {
        std::vector<double> path;
        for (const Json& v : c["path"].is_null() ? Json::array() : c["path"]) {
            path.push_back(number(v));
        }
        auto vyPath = [&](int step, double) -> std::optional<double> {
            return step < static_cast<int>(path.size())
                       ? std::optional<double>(path[static_cast<std::size_t>(step)])
                       : std::nullopt;
        };
        detail::LandingQuery q;
        q.x = number(c["x"]);
        q.y = number(c["y"]);
        q.vx = number(c["vx"]);
        q.vy = number(c["vy"]);
        q.g = number(c["g"]);
        q.maxFall = number(c["maxFall"]);
        q.halfWidth = number(c["hw"]);
        if (c["ground"].get<bool>()) {
            q.ground = ground;
        }
        if (!c["path"].is_null()) {
            q.vyPath = vyPath;
        }
        const std::optional<detail::PredictedLanding> p = detail::predictLanding(q);
        const std::string at = "predictLanding " + std::to_string(index++);
        check.require(p.has_value() == !c["out"].is_null(), at + " given");
        if (p && !c["out"].is_null()) {
            check.near(p->t, c["out"][0], at + " t");
            check.near(p->x, c["out"][1], at + " x");
            check.near(p->y, c["out"][2], at + " y");
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_helpers_tests <biped-helpers-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1]);
    const Json& doc = check.doc();
    const biped::Tuning tuning;
    const bipedReference::Bodies bodies;
    const bipedReference::Tops tops(doc["tops"]);
    tables(check, tuning, doc);
    held(check, tuning, bodies, doc);
    surface(check, bodies, tops, doc);
    limbs(check, bodies, doc);
    landing(check, tops, doc);
    return check.finish("engine.biped.helpers");
}
