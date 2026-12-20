/// @file
/// @brief What the biped's reference tests share: the bodies the traces use, poses and solve options read
/// from a fixture, a pose compared with a recorded one, and the traces' ground of flat tops.
/// @details The traces (.local/player-port/traces/biped*.js) write poses by bone index, with null where
/// the prototype's pose has no entry; such a joint is zero here and such a rotation is not given.
///
/// @code
///   reference::Check check(argv[1]);
///   const bipedReference::Bodies bodies;
///   const biped::Body& body = bodies.get(c["body"]);
///   biped::Pose pose = bipedReference::readPose(c["pose"], body);
///   bipedReference::comparePose(check, body, pose, c["out"], "case 3");
/// @endcode
#pragma once
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "reference.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace bipedReference {
using reference::Json;
using reference::number;
using reference::quat;
using reference::vec3;
namespace biped = prkos::biped;

/// @brief The traces' bodies by name: `bat` (the default), `batBottle` (a bottle in the left hand as
/// well), `bottle` (a bottle in the right hand instead of the bat) and `empty` (both hands empty).
struct Bodies {
    biped::Body bat{biped::defaultBodySpec()};
    biped::Body batBottle{biped::hold(biped::defaultBodySpec(), "bottle", biped::Side::Left)};
    biped::Body bottle{biped::hold(biped::defaultBodySpec(), "bottle", biped::Side::Right)};
    biped::Body empty{biped::release(biped::defaultBodySpec(), biped::Side::Right)};

    const biped::Body& get(const Json& name) const {
        const std::string n = name.get<std::string>();
        return n == "batBottle" ? batBottle : n == "bottle" ? bottle : n == "empty" ? empty : bat;
    }
};

inline biped::Side side(const Json& j) {
    return j.get<std::string>() == "L" ? biped::Side::Left : biped::Side::Right;
}

inline biped::Pose readPose(const Json& j, const biped::Body& body) {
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
        for (std::size_t s = 0; s < 2; ++s) {
            if (!j["curl"][s].is_null()) {
                pose.curl[s] = number(j["curl"][s]);
            }
        }
    }
    if (!j["grip"].is_null()) {
        pose.attachmentDirection[static_cast<std::size_t>(body.attachment("bat"))] = vec3(j["grip"]);
    }
    if (j.contains("breath")) {
        pose.breath = number(j["breath"]);
    }
    if (j.contains("gripK") && !j["gripK"].is_null()) {
        pose.gripK = number(j["gripK"]);
    }
    return pose;
}

inline biped::SolveOptions readOptions(const Json& j) {
    biped::SolveOptions options;
    if (!j["cheat"].is_null()) {
        options.cheat = biped::Cheat{number(j["cheat"][0]), number(j["cheat"][1]), number(j["cheat"][2])};
    }
    options.rhythm = j["rhythm"].get<bool>();
    options.limits = j["limits"].get<bool>();
    return options;
}

/// @brief A pose against a recorded one (`flat` in the traces): every joint, every given rotation, the
/// root (unless `withRoot` is false) and the angles, the curl, the bat's grip, the breath and the grip's
/// share.
inline void comparePose(reference::Check& check, const biped::Body& body, const biped::Pose& pose,
                        const Json& j, const std::string& what, bool withRoot = true) {
    for (std::size_t i = 0; i < j["j"].size(); ++i) {
        const std::string at = what + " " + body.skeleton().bone(static_cast<int>(i)).id;
        if (j["j"][i].is_null()) {
            check.require(pose.joints[i].x == 0 && pose.joints[i].y == 0 && pose.joints[i].z == 0,
                          at + " no joint");
        } else {
            check.near(pose.joints[i], j["j"][i], at + " joint");
        }
        check.require(pose.hasRotation(static_cast<int>(i)) == !j["q"][i].is_null(), at + " rotation given");
        if (!j["q"][i].is_null() && pose.hasRotation(static_cast<int>(i))) {
            check.near(pose.rotations[i], j["q"][i], at + " rotation");
        }
    }
    if (withRoot) {
        check.near(pose.root, j["root"], what + " root");
    }
    check.near(pose.yawDeg, j["yaw"], what + " yaw");
    check.near(pose.spin, j["spin"], what + " spin");
    check.near(pose.tilt, j["tilt"], what + " tilt");
    check.near(pose.wspin, j["wspin"], what + " wspin");
    for (std::size_t s = 0; s < 2; ++s) {
        const bool recorded = !j["curl"].is_null() && !j["curl"][s].is_null();
        check.require(pose.curl[s].has_value() == recorded, what + " curl given");
        if (recorded && pose.curl[s]) {
            check.near(*pose.curl[s], j["curl"][s], what + " curl");
        }
    }
    const int bat = body.attachment("bat");
    const std::optional<prkos::math::Vec3> grip =
        bat >= 0 ? pose.attachmentDirection[static_cast<std::size_t>(bat)] : std::nullopt;
    check.require(grip.has_value() == !j["grip"].is_null(), what + " grip given");
    if (grip && !j["grip"].is_null()) {
        check.near(*grip, j["grip"], what + " grip");
    }
    check.near(pose.breath, j["breath"], what + " breath");
    check.require(pose.gripK.has_value() == !j["gripK"].is_null(), what + " gripK given");
    if (pose.gripK && !j["gripK"].is_null()) {
        check.near(*pose.gripK, j["gripK"], what + " gripK");
    }
}

/// @brief The traces' ground: flat tops `[x0, x1, y]` (y down); the highest top over x that is no more
/// than 4 units above yNear, or none.
struct Tops {
    std::vector<std::array<double, 3>> tops;

    explicit Tops(const Json& j) {
        for (const Json& t : j) {
            tops.push_back({number(t[0]), number(t[1]), number(t[2])});
        }
    }
    std::optional<double> operator()(double x, double yNear) const {
        std::optional<double> best;
        for (const auto& [a, b, y] : tops) {
            if (x >= a && x < b && y >= yNear - 4 && (!best || y < *best)) {
                best = y;
            }
        }
        return best;
    }
};

} // namespace bipedReference
