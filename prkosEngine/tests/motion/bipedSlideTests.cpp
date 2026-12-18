// engine.biped.slide.*: prkos::biped's slide down steep ground frame after frame, its state carried, against
// values recorded from the animation prototype (.local/player-port/traces/bipedSlide.js): either way, 30 to
// 60 deg, into the slide from a run's pose, down over the slope's end, a surface with gaps, every combination
// of held items, uneven dt and dt = 0; and the prototype's own rule for it (motion.js selfTest).
#include "bipedReference.hpp"
#include "bipedWallScenery.hpp"
#include "motion/biped/src/surface.hpp"
#include "prkos/motion/biped/slide.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <vector>

using namespace prkos;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::vec3;

namespace {

void compareFrom(reference::Check& check, const biped::Tuning& tuning, const biped::SlideState& st,
                 const Json& j, const std::string& at) {
    check.require(st.from.has_value() == !j.is_null(), at + " from given");
    if (!st.from || j.is_null()) {
        return;
    }
    for (const biped::Bone b : tuning.slideIds) {
        check.near(st.from->rotation[b], j["q"][b], at + " from rotation");
    }
    for (const biped::Bone b : tuning.trunkIds) {
        check.near(st.from->joints[b], j["j"][b], at + " from joints");
    }
    for (std::size_t s = 0; s < 2; ++s) {
        check.near(st.from->tip[s], j["tip"][s], at + " from tip");
    }
    check.near(st.from->root, j["rel"], at + " from root");
}

void compareState(reference::Check& check, const biped::Body& body, const biped::SlideState& st,
                  const Json& j, const std::string& at) {
    check.near(st.tSeconds, j["t"], at + " t");
    check.require(st.angleRad.has_value(), at + " angle given");
    if (st.angleRad) {
        check.near(*st.angleRad, j["ang"], at + " angle");
    }
    bipedScenery::compareKept(check, body, st.prop, j["prop"], at);
    check.require(st.feet.has_value() && !j["feet"].is_null(), at + " feet given");
    if (st.feet) {
        check.near((*st.feet)[0], j["feet"][0], at + " feet R");
        check.near((*st.feet)[1], j["feet"][1], at + " feet L");
    }
    check.near(st.params.angleDeg, j["params"][0], at + " params angle");
    check.near(st.params.kE, j["params"][1], at + " params kE");
}

void slides(reference::Check& check, const bipedReference::Bodies& bodies, const Json& doc) {
    const biped::Tuning tuning;
    for (const Json& seq : doc["sequences"]) {
        const biped::Body& body = bodies.get(seq["body"]);
        const std::string name = seq["name"].get<std::string>();
        const Json& s = seq["start"];
        biped::SlideState state;
        biped::slideStart(body, tuning, state,
                          {.prevPose = s["prevPose"].is_null()
                                           ? std::nullopt
                                           : std::optional(bipedReference::readPose(s["prevPose"], body)),
                           .prevX = bipedScenery::optionalNumber(s["prevX"]),
                           .prevY = bipedScenery::optionalNumber(s["prevY"]),
                           .cheat = bipedScenery::cheatOf(s["cheat"])});
        compareFrom(check, tuning, state, seq["from"], name + " start");
        const bipedScenery::Segments ground(seq["ground"]);
        biped::SlideInput input;
        input.side = seq["side"].is_null() ? 0 : number(seq["side"]);
        input.yawDeg = number(seq["yaw"]);
        input.cheat = bipedScenery::cheatOf(seq["cheat"]);
        input.base = bipedScenery::baseOf(seq["base"]);
        if (!seq["proj"].is_null()) {
            input.projection = math::ObliqueProjection{number(seq["proj"][0]), number(seq["proj"][1]), 0};
        }
        input.surface = biped::GroundQuery(ground);
        int frame = 0;
        for (const Json& f : seq["frames"]) {
            const std::string at = name + " frame " + std::to_string(frame++);
            input.x = number(f["in"][0]);
            input.y = number(f["in"][1]);
            input.dtSeconds = number(f["in"][2]);
            const biped::Pose pose = biped::slide(body, tuning, state, input);
            bipedReference::comparePose(check, body, pose, f["out"], at);
            compareState(check, body, state, f["st"], at);
        }
    }
}

/// The prototype's rule (motion.js selfTest): down a straight slope at 4 m/s along it (60 Hz, 2 s; 45 and
/// 60 deg, either way), after 0.5 s: both heels on the slope within 2 cm (perpendicular), nothing of the
/// body or the props more than 2.5 cm in it, no hand, foot, head or pelvis jumping (its second difference
/// against the box under 35 cm).
void rules(reference::Check& check, const biped::Body& body) {
    const biped::Tuning tuning;
    const double S = body.unitsPerCm();
    const biped::SolveOptions fo{.cheat = biped::Cheat{10, 20, 25}};
    const double pi = 3.14159265358979323846;
    for (const auto& [a, side] :
         std::array<std::array<double, 2>, 4>{{{45, 1}, {45, -1}, {60, 1}, {60, -1}}}) {
        const double dt = 1.0 / 60;
        const double ta = std::tan(a * pi / 180);
        const double ca = std::cos(a * pi / 180);
        const double yaw = side > 0 ? 0 : -180;
        const auto surf = [&](double xx) { return side * xx * ta; };
        const auto surface = [&](double xx, double /*yNear*/) -> std::optional<double> { return surf(xx); };
        biped::SlideState st;
        biped::slideStart(body, tuning, st, {});
        double x = 0;
        double heel = 0;
        double pen = -std::numeric_limits<double>::infinity();
        double d2 = 0;
        std::vector<std::array<math::Vec2, 6>> prev;
        for (int i = 0; i < 120; ++i) {
            x += side * 4 * 100 * S * ca * dt;
            const double y = surf(x - side * 9);
            const biped::Pose pose = biped::slide(body, tuning, st,
                                                  {.x = x,
                                                   .y = y,
                                                   .side = side,
                                                   .surface = surface,
                                                   .dtSeconds = dt,
                                                   .yawDeg = yaw,
                                                   .cheat = fo.cheat,
                                                   .base = biped::namedPose("stand")});
            const biped::Solved r = biped::solve(body, pose, fo);
            const std::array<biped::Bone, 6> nm{biped::HandR, biped::HandL, biped::FootR,
                                                biped::FootL, biped::Head,  biped::Pelvis};
            std::array<math::Vec2, 6> rel{};
            for (std::size_t k = 0; k < nm.size(); ++k) {
                rel[k] = {(r.bones[nm[k]].end.x - x) / S, (r.bones[nm[k]].end.y - y) / S};
            }
            prev.push_back(rel);
            if (prev.size() > 3) {
                prev.erase(prev.begin());
            }
            if (i < 30) {
                continue;
            }
            for (std::size_t k = 0; k < rel.size(); ++k) {
                d2 = std::max(d2, std::hypot(rel[k].x - 2 * prev[1][k].x + prev[0][k].x,
                                             rel[k].y - 2 * prev[1][k].y + prev[0][k].y));
            }
            for (const biped::Side s2 : biped::sides) {
                const math::Vec3 hp = r.points[biped::sided(biped::HeelR, s2)];
                heel = std::max(heel, std::abs((surf(hp.x) - hp.y) / S * ca));
            }
            biped::detail::forEachBodySphere(body, r, true, [&](const biped::detail::BodySphere& sp) {
                pen = std::max(pen, sp.radiusCm - (surf(sp.centre.x) - sp.centre.y) / S * ca);
            });
        }
        check.require(heel < 2 && pen < 2.5 && d2 < 35,
                      "rule: slide, " + std::to_string(static_cast<int>(a)) + " deg down to the " +
                          (side > 0 ? "right" : "left") +
                          " at 4 m/s: on the heels, nothing in the slope, smooth");
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_slide_tests <biped-slide-*.json>\n");
        return 2;
    }
    reference::Check check(argv[1]);
    const bipedReference::Bodies bodies;
    slides(check, bodies, check.doc());
    rules(check, bodies.bat);
    return check.finish("engine.biped.slide");
}
