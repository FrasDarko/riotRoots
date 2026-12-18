// engine.biped.wall.*: prkos::biped's wall slide frame after frame, its state carried, against values
// recorded from the animation prototype (.local/player-port/traces/bipedWall.js): the wall on either side,
// faced or at her back, straight, slanted and below the shoulders (the edge), entered from a run and from
// the air with a turn left, every combination of held items, uneven dt and dt = 0; and the prototype's own
// rule for it (motion.js selfTest).
#include "bipedReference.hpp"
#include "bipedWallScenery.hpp"
#include "motion/biped/src/surface.hpp"
#include "prkos/motion/biped/tuning.hpp"
#include "prkos/motion/biped/wall.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>

using namespace prkos;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::vec3;

namespace {

void compareState(reference::Check& check, const biped::Body& body, const biped::WallState& st, const Json& j,
                  const std::string& at) {
    check.near(st.tSeconds, j["t"], at + " t");
    check.require(st.arm.has_value() && *st.arm == bipedReference::side(j["arm"]), at + " arm");
    check.require(st.palm.has_value() == !j["palm"].is_null(), at + " palm given");
    if (st.palm && !j["palm"].is_null()) {
        check.near(st.palm->f, j["palm"][0], at + " palm f");
        check.near(st.palm->d, j["palm"][1], at + " palm d");
        check.near(st.palm->w, j["palm"][2], at + " palm w");
    }
    bipedScenery::compareKept(check, body, st.prop, j["prop"], at);
    check.near(st.params.side, j["params"][0], at + " params side");
    check.require(st.params.arm == bipedReference::side(j["params"][1]), at + " params arm");
    check.require(st.from.has_value() == !j["from"].is_null(), at + " from given");
    if (st.from && !j["from"].is_null()) {
        const Json& F = j["from"];
        for (std::size_t s = 0; s < 2; ++s) {
            check.near(st.from->tip[s], F["tip"][s], at + " from tip");
            check.near(st.from->pitchDeg[s], F["pitch"][s], at + " from pitch");
            check.near(st.from->toesDeg[s], F["toes"][s], at + " from toes");
            check.require(st.from->knee[s].has_value() == !F["knee"][s].is_null(), at + " from knee given");
            if (st.from->knee[s] && !F["knee"][s].is_null()) {
                check.near(*st.from->knee[s], F["knee"][s], at + " from knee");
            }
        }
        check.near(st.from->pelvis, F["pelvis"], at + " from pelvis");
        check.require(st.from->root.has_value() == !F["root"].is_null(), at + " from root given");
        if (st.from->root && !F["root"].is_null()) {
            check.near(*st.from->root, F["root"], at + " from root");
        }
    }
}

void slides(reference::Check& check, const bipedReference::Bodies& bodies, const Json& doc) {
    const biped::Tuning tuning;
    for (const Json& seq : doc["sequences"]) {
        const biped::Body& body = bodies.get(seq["body"]);
        biped::WallState state;
        std::optional<biped::WallEntry> entry;
        if (!seq["entry"].is_null()) {
            const Json& e = seq["entry"];
            entry = biped::WallEntry{bipedReference::readPose(e["pose"], body), number(e["x"]),
                                     number(e["y"]), number(e["spin"]), number(e["spinT"])};
        }
        biped::wallStart(state, entry);
        std::optional<bipedScenery::Wall> walls;
        if (!seq["walls"].is_null()) {
            walls.emplace(seq["walls"]);
        }
        biped::WallInput input;
        input.side = seq["side"].is_null() ? 0 : number(seq["side"]);
        input.edge = bipedScenery::optionalNumber(seq["edge"]);
        input.yawDeg = number(seq["yaw"]);
        input.cheat = bipedScenery::cheatOf(seq["cheat"]);
        input.base = bipedScenery::baseOf(seq["base"]);
        if (!seq["proj"].is_null()) {
            input.projection = math::ObliqueProjection{number(seq["proj"][0]), number(seq["proj"][1]), 0};
        }
        if (walls) {
            input.surface = biped::WallQuery(*walls);
        }
        int frame = 0;
        for (const Json& f : seq["frames"]) {
            const std::string at = seq["name"].get<std::string>() + " frame " + std::to_string(frame++);
            input.x = number(f["in"][0]);
            input.y = number(f["in"][1]);
            input.dtSeconds = number(f["in"][2]);
            const biped::Pose pose = biped::wall(body, tuning, state, input);
            bipedReference::comparePose(check, body, pose, f["out"], at);
            compareState(check, body, state, f["st"], at);
        }
    }
}

/// The prototype's rule (motion.js selfTest): on a wall on either side, faced, at once (no entry): the
/// shoe tips `wall.off` from the surface at their heights, the planted arm's wrist `wall.offArm` off it (an
/// empty hand's `wall.palm`), nothing of the body or the props in the wall, the centre of mass the
/// standing one's - each within 1 cm.
void rules(reference::Check& check, const biped::Body& body) {
    const biped::Tuning tuning;
    const double S = body.unitsPerCm();
    const biped::SolveOptions fo{.cheat = biped::Cheat{10, 20, 25}};
    for (const double side : {1.0, -1.0}) {
        const double x = 0;
        const double y = 0;
        const double edge = x + side * 9;
        const double yaw = side > 0 ? 0 : -180;
        biped::WallState st;
        biped::wallStart(st);
        const biped::Pose pose = biped::wall(body, tuning, st,
                                             {.x = x,
                                              .y = y,
                                              .side = side,
                                              .edge = edge,
                                              .dtSeconds = 1.0 / 60,
                                              .yawDeg = yaw,
                                              .cheat = fo.cheat,
                                              .base = biped::namedPose("stand")});
        const biped::Solved r = biped::solve(body, pose, fo);
        biped::Pose standing;
        standing.joints = biped::namedPose("stand");
        standing.yawDeg = yaw;
        const math::Vec3 tc = biped::solve(body, biped::grounded(body, standing, x, y, fo), fo).centreOfMass;
        const auto gap = [&](math::Vec3 p) { return (edge - p.x) * side / S; };
        std::array<math::Vec3, 2> tips{r.points[biped::TipR], r.points[biped::TipL]};
        std::sort(tips.begin(), tips.end(), [](math::Vec3 a, math::Vec3 b) { return a.y < b.y; });
        double feet = 0;
        for (std::size_t i = 0; i < 2; ++i) {
            feet = std::max({feet, std::abs(gap(tips[i]) - tuning.wall.off),
                             std::abs(-tips[i].y / S - tuning.wall.feet[i])});
        }
        const biped::Side arm = *st.arm;
        const double wrist = std::abs(gap(r.bones[biped::sided(biped::ForearmR, arm)].end) -
                                      (body.held(arm) != nullptr ? tuning.wall.offArm : tuning.wall.palm));
        double pen = -std::numeric_limits<double>::infinity();
        double penP = -std::numeric_limits<double>::infinity();
        biped::detail::forEachBodySphere(body, r, true, [&](const biped::detail::BodySphere& sp) {
            const double v = sp.radiusCm - gap(sp.centre);
            const bool prop = sp.kind == biped::detail::SphereKind::AttachmentStart ||
                              sp.kind == biped::detail::SphereKind::AttachmentEnd;
            (prop ? penP : pen) = std::max(prop ? penP : pen, v);
        });
        const double com = math::length(r.centreOfMass - tc) / S;
        check.require(feet < 1 && wrist < 1 && pen < 1 && penP < 1 && com < 1,
                      std::string("rule: wall slide, the wall on the ") + (side > 0 ? "right" : "left") +
                          ": feet and hand on it, nothing in it");
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_wall_tests <biped-wall-*.json>\n");
        return 2;
    }
    reference::Check check(argv[1]);
    const bipedReference::Bodies bodies;
    slides(check, bodies, check.doc());
    rules(check, bodies.bat);
    return check.finish("engine.biped.wall");
}
