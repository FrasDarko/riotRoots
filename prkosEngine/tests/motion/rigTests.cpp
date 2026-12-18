// engine.rig.reference: prkos::rig and the core of prkos::biped (skeleton, joint parameters, forward
// kinematics, items, IK) against values recorded from the animation prototype.
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/selfTest.hpp"
#include "prkos/motion/rig/ik.hpp"
#include "prkos/motion/rig/pose.hpp"
#include "prkos/motion/rig/skeleton.hpp"
#include "reference.hpp"

#include <string>

using namespace prkos;
using reference::Json;
using reference::number;
using reference::quat;
using reference::vec3;

namespace {

biped::Pose readPose(const Json& j, const biped::Body& body) {
    biped::Pose pose;
    for (std::size_t i = 0; i < j["j"].size(); ++i) {
        if (!j["j"][i].is_null()) {
            pose.joints[i] = vec3(j["j"][i]);
        }
        if (!j["q"][i].is_null()) {
            pose.setRotation(static_cast<int>(i), quat(j["q"][i]));
        }
    }
    pose.root = vec3(j["root"]);
    pose.yawDeg = number(j["yaw"]);
    pose.spin = number(j["spin"]);
    pose.tilt = number(j["tilt"]);
    pose.wspin = number(j["wspin"]);
    if (!j["curl"].is_null()) {
        pose.curl = {number(j["curl"][0]), number(j["curl"][1])};
    }
    if (!j["grip"].is_null()) {
        pose.attachmentDirection[static_cast<std::size_t>(body.attachment("bat"))] = vec3(j["grip"]);
    }
    return pose;
}

biped::SolveOptions readOptions(const Json& j) {
    biped::SolveOptions options;
    if (!j["cheat"].is_null()) {
        options.cheat = biped::Cheat{number(j["cheat"][0]), number(j["cheat"][1]), number(j["cheat"][2])};
    }
    options.rhythm = j["rhythm"].get<bool>();
    options.limits = j["limits"].get<bool>();
    return options;
}

void compare(reference::Check& check, const biped::Body& body, const biped::Solved& r, const Json& out,
             const std::string& what) {
    for (std::size_t i = 0; i < out["bones"].size(); ++i) {
        const Json& b = out["bones"][i];
        const std::string at = what + " " + body.skeleton().bone(static_cast<int>(i)).id;
        check.near(r.bones[i].start, b["p"], at + " start");
        check.near(r.bones[i].end, b["e"], at + " end");
        check.near(r.bones[i].rotation, b["R"], at + " rotation");
        check.near(r.bones[i].local, b["q"], at + " local");
    }
    for (std::size_t i = 0; i < out["points"].size(); ++i) {
        check.near(r.points[i], out["points"][i], what + " point " + body.skeleton().points()[i].id);
    }
    for (const auto& [name, prop] : out["props"].items()) {
        const int index = body.attachment(name);
        check.require(index >= 0, what + " attachment " + name);
        if (index < 0) {
            continue;
        }
        const rig::AttachmentState& a = r.attachments[static_cast<std::size_t>(index)];
        check.near(a.start, prop["start"], what + " " + name + " start");
        check.near(a.end, prop["end"], what + " " + name + " end");
        check.near(a.direction, prop["dir"], what + " " + name + " direction");
        check.near(a.grip, prop["grip"], what + " " + name + " grip");
    }
    check.near(r.centreOfMass, out["com"], what + " com");
    check.near(r.bodyCentreOfMass, out["comBody"], what + " comBody");
    check.near(r.mass, out["mass"], what + " mass");
    check.near(r.bodyMass, out["bodyMass"], what + " bodyMass");
    check.near(r.worldRotation, out["Rw"], what + " Rw");
    for (std::size_t s = 0; s < 2; ++s) {
        check.require(r.fingertip[s].has_value() == !out["fingertip"][s].is_null(),
                      what + " fingertip presence");
        if (r.fingertip[s] && !out["fingertip"][s].is_null()) {
            check.near(*r.fingertip[s], out["fingertip"][s], what + " fingertip");
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: rig_reference_tests <rig-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-11);
    const auto& doc = check.doc();
    const biped::Body body(biped::defaultBodySpec());
    const rig::Skeleton& skeleton = body.skeleton();

    // The skeleton as built: order, parents, mirrored offsets and signs.
    check.equal(skeleton.boneCount(), static_cast<int>(doc["bones"].size()), "bone count");
    for (std::size_t i = 0; i < doc["bones"].size(); ++i) {
        const Json& e = doc["bones"][i];
        const rig::Bone& b = skeleton.bone(static_cast<int>(i));
        check.require(b.id == e["id"].get<std::string>(), "bone id " + b.id);
        check.equal(b.parent, e["parent"].get<int>(), b.id + " parent");
        check.near(b.at, e["at"], b.id + " at");
        check.near(b.to, e["to"], b.id + " to");
        check.near(b.unitAxis, e["u"], b.id + " axis");
        check.near(b.com, e["com"], b.id + " com");
        check.near(b.mass, e["mass"], b.id + " mass");
        const rig::Dof& d = *b.dof;
        const double dof[9] = {d.a.sign,   d.a.minDeg, d.a.maxDeg, d.b.sign,  d.b.minDeg,
                               d.b.maxDeg, d.t.sign,   d.t.minDeg, d.t.maxDeg};
        for (std::size_t k = 0; k < 9; ++k) {
            check.near(dof[k], e["dof"][k], b.id + " dof");
        }
    }

    for (const auto& c : doc["params"]) {
        const rig::Bone& b = skeleton.bone(c["bone"].get<int>());
        check.near(rig::paramsToQuat(b, vec3(c["p"])), c["toQuat"], b.id + " paramsToQuat");
        check.near(rig::quatToParams(b, quat(c["q"])), c["toParams"], b.id + " quatToParams");
        check.near(rig::clampParams(b, vec3(c["p"])), c["clamp"], b.id + " clampParams");
        check.near(rig::clampQuat(b, quat(c["q"])), c["clampQuat"], b.id + " clampQuat");
    }

    const biped::SolveOptions cheated{.cheat = biped::Cheat{10, 20, 25}};
    for (const auto& c : doc["named"]) {
        const std::string name = c["name"].get<std::string>();
        biped::Pose pose;
        pose.joints = biped::namedPose(name);
        pose.yawDeg = number(c["yaw"]);
        compare(check, body, biped::solve(body, pose, cheated), c["out"], "pose " + name);
        check.near(biped::grounded(body, pose, 12, 300, cheated).root, c["ground"], "grounded " + name);
    }
    int index = 0;
    for (const auto& c : doc["fk"]) {
        const biped::Pose pose = readPose(c["pose"], body);
        const biped::SolveOptions options = readOptions(c["opts"]);
        const std::string what = "fk " + std::to_string(index++);
        compare(check, body, biped::solve(body, pose, options), c["out"], what);
        check.near(biped::grounded(body, pose, -40, 55, options).root, c["ground"], what + " grounded");
    }

    // A bottle in the left hand beside the bat, then in the right hand instead of it.
    const biped::Body withBottle(biped::hold(biped::defaultBodySpec(), "bottle", biped::Side::Left));
    const biped::Body bottleOnly(biped::hold(biped::defaultBodySpec(), "bottle", biped::Side::Right));
    check.require(withBottle.held(biped::Side::Left) != nullptr &&
                      withBottle.held(biped::Side::Right) != nullptr,
                  "bottle and bat held");
    check.require(bottleOnly.attachment("bat") < 0 && bottleOnly.held(biped::Side::Left) == nullptr,
                  "the bottle replaces the bat");
    check.require(biped::Body(biped::release(biped::defaultBodySpec(), biped::Side::Right))
                      .skeleton()
                      .attachments()
                      .empty(),
                  "release empties the hand");
    index = 0;
    for (const auto& c : doc["items"]) {
        const biped::Body& b = c["hand"].get<std::string>() == "left" ? withBottle : bottleOnly;
        compare(check, b, biped::solve(b, readPose(c["pose"], b), cheated), c["out"],
                "items " + std::to_string(index++));
    }
    for (const auto& c : doc["fingerTip"]) {
        const double curl = number(c["curl"]);
        check.near(biped::fingerTip(body.spec(), biped::Side::Right, curl), c["R"], "fingerTip R");
        check.near(biped::fingerTip(body.spec(), biped::Side::Left, curl), c["L"], "fingerTip L");
    }

    index = 0;
    for (const auto& c : doc["ik"]) {
        const biped::Solved r = biped::solve(body, readPose(c["pose"], body), readOptions(c["opts"]));
        const int upper = c["upper"].get<int>();
        const int lower = c["lower"].get<int>();
        const std::string what = "ik " + std::to_string(index++);
        const rig::LimbRotations limb =
            rig::twoBone(skeleton, r, upper, lower, vec3(c["target"]), vec3(c["pole"]), number(c["bend"]));
        check.near(limb.upper, c["qUpper"], what + " upper");
        check.near(limb.lower, c["qLower"], what + " lower");
        check.near(limb.middle, c["knee"], what + " middle");
        check.near(limb.end, c["end"], what + " end");
        check.near(rig::orient(skeleton, r, lower, quat(c["world"])), c["orient"], what + " orient");
        check.near(rig::orient(skeleton, r, biped::Pelvis, quat(c["world"])), c["orientRoot"],
                   what + " orient root");
    }

    // The module's own checks, and the same verdicts as the prototype's.
    const std::vector<biped::SelfTestResult> tests = biped::selfTestBody();
    check.equal(static_cast<int>(tests.size()), static_cast<int>(doc["selfTest"].size()), "self test count");
    for (std::size_t i = 0; i < tests.size() && i < doc["selfTest"].size(); ++i) {
        check.require(tests[i].ok, "self test: " + tests[i].name + " (" + tests[i].info + ")");
        check.require(tests[i].name == doc["selfTest"][i]["name"].get<std::string>(),
                      "self test name " + tests[i].name);
    }

    // A skeleton of a different creature: sided chains, a point per side, and its errors.
    rig::SkeletonSpec spec;
    spec.bones.push_back({.name = "hull", .to = {0, 10, 0}, .free = true});
    spec.bones.push_back(
        {.name = "leg", .side = rig::Side::Right, .parent = "hull", .at = {0, 0, 5}, .to = {0, -20, 0}});
    spec.bones.push_back(
        {.name = "claw", .side = rig::Side::Right, .parent = "leg", .at = {0, -20, 0}, .to = {4, 0, 0}});
    spec.points.push_back({"tip", "claw", {4, 0, 1}});
    spec.points.push_back({"top", "hull", {0, 10, 0}});
    const rig::Skeleton creature(spec);
    check.equal(creature.boneCount(), 5, "creature bones");
    check.equal(creature.bone(creature.require("claw_L")).parent, creature.find("leg_L"),
                "creature left chain");
    check.near(creature.points()[static_cast<std::size_t>(creature.findPoint("tip_L"))].offset,
               Json::array({4, 0, -1}), "creature mirrored point");
    check.require(creature.findPoint("top") >= 0 && creature.findPoint("top_L") < 0,
                  "creature midline point");
    const rig::Solved standing = rig::solve(creature, rig::Pose{});
    check.near(standing.bones[static_cast<std::size_t>(creature.find("claw_L"))].end,
               Json::array({1, 5, 1.25}), "creature fk");
    bool threw = false;
    try {
        rig::SkeletonSpec broken = spec;
        broken.bones[2].parent = "arm";
        const rig::Skeleton bad(broken);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    check.require(threw, "a missing parent is an error");

    return check.finish("engine.rig.reference");
}
