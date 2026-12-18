// engine.biped.cartwheel.*: prkos::biped's front aerial frame after frame from the take-off until it is done,
// its state carried, against values recorded from the animation prototype
// (.local/player-port/traces/bipedCartwheel.js): forward either way from a run onto flat and stepped ground,
// a long fall (done in the air), backward off a wall jump with the wall behind and toward a wall across,
// uneven dt and dt = 0 with the drawn box lagging at the contact.
#include "bipedReference.hpp"
#include "bipedWallScenery.hpp"
#include "prkos/motion/biped/cartwheel.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

using namespace prkos;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::vec3;

namespace {

void compareOptional(reference::Check& check, const std::optional<double>& v, const Json& j,
                     const std::string& at) {
    check.require(v.has_value() == !j.is_null(), at + " given");
    if (v && !j.is_null()) {
        check.near(*v, j, at);
    }
}

void compareState(reference::Check& check, const biped::Body& body, const biped::CartwheelState& st,
                  const Json& j, const std::string& at) {
    check.near(st.tSeconds, j["t"], at + " t");
    check.near(st.s, j["s"], at + " s");
    check.require(st.done == j["done"].get<bool>(), at + " done");
    bipedScenery::compareKept(check, body, st.prop, j["prop"], at);
    check.require(st.prevRel.has_value() == !j["prevRel"].is_null(), at + " prevRel given");
    check.require(st.carry.has_value() == !j["carry"].is_null(), at + " carry given");
    if (st.carry && !j["carry"].is_null()) {
        check.near(*st.carry, j["carry"], at + " carry");
    }
    check.near(st.groundSeconds, j["gT"], at + " gT");
    compareOptional(check, st.landSeconds, j["tl"], at + " tl");
    compareOptional(check, st.footSlope, j["gk"], at + " gk");
    compareOptional(check, st.wallWeight, j["wW"], at + " wW");
    // The prototype keys a tip held out of a wall by the wall's side and the leg ("1R", "-1L"); a key it has
    // not made yet is 0 here.
    for (std::size_t w = 0; w < 2; ++w) {
        for (std::size_t s = 0; s < 2; ++s) {
            const std::string key = std::string(w == 0 ? "1" : "-1") + (s == 0 ? "R" : "L");
            const double recorded = j["push"].contains(key) ? number(j["push"][key]) : 0;
            check.near(st.push[w][s], recorded, at + " push " + key);
        }
    }
    for (std::size_t s = 0; s < 2; ++s) {
        compareOptional(check, st.wallX[s], j["wsx"].is_null() ? Json() : j["wsx"][s], at + " wall x");
    }
    check.require(st.feet.has_value(), at + " feet given");
    if (st.feet) {
        check.near((*st.feet)[0], j["feet"][0], at + " feet R");
        check.near((*st.feet)[1], j["feet"][1], at + " feet L");
    }
    check.near(st.yawDeg, j["yaw"], at + " yaw");
    const Json& p = j["params"];
    check.near(st.params.s, p[0], at + " params s");
    check.near(st.params.tLand, p[1], at + " params tl");
    check.require(st.params.contact == (number(p[2]) != 0), at + " params contact");
    check.near(st.params.wallWeight, p[3], at + " params wWall");
}

void aerials(reference::Check& check, const bipedReference::Bodies& bodies, const Json& doc) {
    const biped::Tuning tuning;
    for (const Json& seq : doc["sequences"]) {
        const biped::Body& body = bodies.get(seq["body"]);
        const std::string name = seq["name"].get<std::string>();
        const Json& s = seq["start"];
        biped::CartwheelState state;
        biped::cartStart(body, tuning, state,
                         {.prevPose = s["prevPose"].is_null()
                                          ? std::nullopt
                                          : std::optional(bipedReference::readPose(s["prevPose"], body)),
                          .prevX = bipedScenery::optionalNumber(s["prevX"]),
                          .prevY = bipedScenery::optionalNumber(s["prevY"]),
                          .dir = s["dir"].is_null() ? 1 : number(s["dir"]),
                          .back = s["back"].get<bool>(),
                          .wallSeconds = bipedScenery::optionalNumber(s["wallT"]),
                          .yawDeg = s["yaw"].is_null() ? 0 : number(s["yaw"])});
        const Json& h = seq["head"];
        check.require(state.lead == bipedReference::side(h["lead"]), name + " lead");
        check.require(state.kick == bipedReference::side(h["kick"]), name + " kick");
        check.near(state.dir, h["dir"], name + " dir");
        check.require(state.back == h["back"].get<bool>(), name + " back");
        check.near(state.yaw0, h["Y0"], name + " Y0");
        check.near(state.yaw1, h["Y1"], name + " Y1");
        compareOptional(check, state.wallSeconds, h["wallT"], name + " wallT");
        // A joint the take-off pose does not list (the gait sets no clavicle) is not blended from in the
        // prototype; a Pose has every joint, so here it is blended from zero (the documented difference).
        std::array<bool, rig::maxBones> blended{};
        if (!s["prevPose"].is_null()) {
            for (const biped::Bone b : tuning.limb) {
                blended[b] = true;
            }
            for (const biped::Bone b : tuning.trunk) {
                blended[b] = true;
            }
            for (const biped::Bone b : tuning.cartRest) {
                blended[b] = true;
            }
        }
        for (std::size_t b = 0; b < seq["from"].size(); ++b) {
            const bool listed = !seq["from"][b].is_null();
            check.require(state.from[b].has_value() == blended[b], name + " from given");
            check.require(!listed || blended[b], name + " from listed");
            if (state.from[b]) {
                if (listed) {
                    check.near(*state.from[b], seq["from"][b], name + " from");
                } else {
                    check.require(state.from[b]->x == 0 && state.from[b]->y == 0 && state.from[b]->z == 0,
                                  name + " from an unlisted joint: zero");
                }
            }
        }
        const bipedScenery::Segments ground(seq["ground"]);
        std::optional<bipedScenery::Wall> wall;
        std::optional<bipedScenery::Wall> wallBack;
        biped::CartwheelInput input;
        if (!seq["wall"].is_null()) {
            wall.emplace(seq["wall"]["segs"]);
            input.wall = biped::CartwheelWall{number(seq["wall"]["side"]), biped::WallQuery(*wall)};
        }
        if (!seq["wallBack"].is_null()) {
            wallBack.emplace(seq["wallBack"]["segs"]);
            input.wallBack =
                biped::CartwheelWall{number(seq["wallBack"]["side"]), biped::WallQuery(*wallBack)};
        }
        input.yawDeg = number(seq["yaw"]);
        input.cheat = bipedScenery::cheatOf(seq["cheat"]);
        input.base = bipedScenery::baseOf(seq["base"]);
        input.g = number(seq["g"]);
        input.maxFall = number(seq["maxFall"]);
        input.halfWidth = bipedScenery::optionalNumber(seq["hw"]);
        input.ground = biped::GroundQuery(ground);
        int frame = 0;
        for (const Json& f : seq["frames"]) {
            const std::string at = name + " frame " + std::to_string(frame++);
            const Json& in = f["in"];
            input.x = number(in[0]);
            input.y = number(in[1]);
            input.vx = number(in[2]);
            input.vy = number(in[3]);
            input.dtSeconds = number(in[4]);
            input.onGround = number(in[5]) != 0;
            input.lag = number(in[6]);
            const biped::Pose pose = biped::cartwheel(body, tuning, state, input);
            bipedReference::comparePose(check, body, pose, f["out"], at);
            compareState(check, body, state, f["st"], at);
        }
        check.require(state.done, name + " done at the end");
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_cartwheel_tests <biped-cartwheel-*.json>\n");
        return 2;
    }
    reference::Check check(argv[1]);
    const bipedReference::Bodies bodies;
    aerials(check, bodies, check.doc());
    return check.finish("engine.biped.cartwheel");
}
