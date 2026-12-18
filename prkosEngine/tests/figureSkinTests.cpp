// Generated skins on the move (prkos/character with prkos/procgen/figures): the prototype skins on disk name
// generators, and their models follow the engine's motion as the loaded ones do.
//
// - batter: the generated batter in her bind pose stands as modelled; standing, in a frame of her walk, in
// her
//   swing and crouched every bone's joint is on its solved bone, her soles reach the ground, and her surface
//   stays in one piece (no edge stretched open at a bent joint); her bat lies along its attachment.
// - crawler: the generated Crawler stands as modelled in the rig's neutral stance; walked a second over a
//   floor, each leg's joints are on the pose's, each standing foot's claws reach its contact, and the gears
//   turn with the clock (a meshing one by the ratio of the teeth).
//
//     figure_skin_tests <assets> batter|crawler
#include "figurePoses.hpp"

#include "prkos/character/bipedSkin.hpp"
#include "prkos/character/crawlerSkin.hpp"
#include "prkos/character/skinModel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
using namespace prkos;
using math::Vec3;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

Vec3 placedAt(const model::JointMatrix& row, Vec3 at) {
    return {row[0] * at.x + row[1] * at.y + row[2] * at.z + row[3],
            row[4] * at.x + row[5] * at.y + row[6] * at.z + row[7],
            row[8] * at.x + row[9] * at.y + row[10] * at.z + row[11]};
}
Vec3 vertex(const model::Model& m, std::size_t i) {
    return {m.vertices[i].position[0], m.vertices[i].position[1], m.vertices[i].position[2]};
}
// A model point in the world's axes (metres): the model faces +Z, the world +x; up is +Y and -y.
Vec3 worldOfModel(Vec3 v) {
    return {v.z, -v.y, v.x};
}
const model::Joint& joint(const model::Model& m, const std::string& name) {
    const int j = m.findJoint(name);
    require(j >= 0, m.name + ": no joint " + name);
    return m.joints[static_cast<std::size_t>(j)];
}

// The most a triangle's edge grows from the model to the posed skin, beyond 1 cm: an edge pulled open at a
// bent joint would show as a gap.
double worstStretch(const model::Model& m, const character::SkinPose& placed) {
    double worst = 0;
    for (std::size_t t = 0; t < m.indices.size(); t += 3) {
        for (std::size_t k = 0; k < 3; ++k) {
            const std::uint32_t a = m.indices[t + k];
            const std::uint32_t b = m.indices[t + (k + 1) % 3];
            const double modelled = math::length(vertex(m, a) - vertex(m, b));
            const double posed =
                math::length(model::skinned(m, placed.palette, a) - model::skinned(m, placed.palette, b));
            worst = std::max(worst, posed - modelled * 2 - 0.01);
        }
    }
    return worst;
}

void batter(const std::filesystem::path& assets) {
    const biped::Body body(biped::defaultBodySpec());
    const double unitsPerMetre = body.unitsPerCm() * 100;
    const character::SkinInfo info = character::readSkinInfo(assets / "characters/batter/skins/prototype");
    require(info.generator == "batter" && info.model.empty(),
            "the prototype skin names the batter's generator");
    const auto model = std::make_shared<const model::Model>(character::skinModel(info, {.body = &body}));
    const character::BipedSkin skin(model, body, {.jointOfBone = info.jointOfBone, .fitDirections = true});
    require(skin.binding().unmatchedBones().empty() && skin.hasFingers() &&
                skin.crestJoints() == body.spec().crest->spikes,
            "the generated batter has a joint for every bone, finger joint and spike");

    // In the bind pose she stands as modelled.
    {
        const biped::Body emptyHanded(biped::release(body.spec(), biped::Side::Right));
        character::SkinPose placed;
        skin.pose(emptyHanded, figurePoses::aPose(emptyHanded), placed);
        const Vec3 pelvis = joint(*model, "pelvis").bind.t;
        double worst = 0;
        for (std::size_t i = 0; i < model->vertices.size(); ++i) {
            worst = std::max(worst, math::length(model::skinned(*model, placed.palette, i) -
                                                 worldOfModel(vertex(*model, i) - pelvis)));
        }
        require(worst < 1e-4, "the bind pose leaves the generated batter as modelled (worst " +
                                  std::to_string(worst * 1000) + " mm)");
    }

    struct Shot {
        const char* name;
        biped::Solved solved;
        double groundCm; ///< How near the ground her lowest point comes, at least.
    };
    const Shot shots[] = {{"standing", figurePoses::standing(body, "stand"), 1.5},
                          {"walking", figurePoses::walking(body, 1.0, 35), 2.5},
                          {"swinging", figurePoses::swinging(body, 0.4), 2.5},
                          {"crouched", figurePoses::crouched(body), 2.5}};
    for (const Shot& shot : shots) {
        const std::string at = std::string("the generated batter ") + shot.name;
        character::SkinPose placed;
        skin.pose(body, shot.solved, placed);
        for (int b = 0; b < biped::boneCount; ++b) {
            const auto j = static_cast<std::size_t>(skin.binding().jointOf(b));
            const Vec3 now = placed.originM + placedAt(placed.palette[j], model->joints[j].bind.t);
            require(math::length(now - shot.solved.bones[static_cast<std::size_t>(b)].start *
                                           (1 / unitsPerMetre)) < 1e-5,
                    at + ": the joint of " + body.skeleton().bone(b).id + " is on its bone");
        }
        double lowest = -1e9;
        for (std::size_t i = 0; i < model->vertices.size(); ++i) {
            lowest = std::max(lowest, placed.originM.y + model::skinned(*model, placed.palette, i).y);
        }
        require(std::abs(lowest) * 100 < shot.groundCm,
                at + ": her soles reach the ground (" + std::to_string(lowest * 100) + " cm)");
        const double stretch = worstStretch(*model, placed);
        require(stretch < 0.01, at + ": no edge is pulled open (" + std::to_string(stretch * 100) + " cm)");
        std::printf("  batter %s: soles %.2f cm off the ground, edges within %.2f cm\n", shot.name,
                    lowest * 100, stretch * 100);
    }

    // Her bat, generated too, along its attachment.
    const character::SkinInfo batInfo = character::readSkinInfo(assets / "items/bat/skins/prototype");
    require(info.items.at("bat") == batInfo.id && batInfo.generator == "bat",
            "the prototype batter's bat is the generated one");
    const model::Model bat = character::skinModel(batInfo, {.body = &body});
    const biped::Solved swing = shots[2].solved;
    const rig::AttachmentState& held = swing.attachments[static_cast<std::size_t>(body.attachment("bat"))];
    const character::SkinPose batPlaced =
        character::itemPose(held, swing.bones[biped::HandR].rotation, unitsPerMetre);
    require(math::length(batPlaced.originM + placedAt(batPlaced.palette[0], Vec3{0, bat.highest.y, 0}) -
                         held.end * (1 / unitsPerMetre)) < 1e-4,
            "the generated bat reaches the attachment's end");
}

void crawlerSkin(const std::filesystem::path& assets) {
    const crawler::Rig rig = crawler::build({});
    const character::SkinInfo info = character::readSkinInfo(assets / "characters/crawler/skins/prototype");
    require(info.generator == "crawler", "the prototype skin names the Crawler's generator");
    bool refused = false;
    try {
        character::skinModel(info);
    } catch (const std::runtime_error&) {
        refused = true;
    }
    require(refused, "the Crawler's generator asks for its rig");
    const auto model = std::make_shared<const model::Model>(character::skinModel(info, {.crawler = &rig}));
    const character::CrawlerSkin skin(model, rig);
    const double lift = rig.rideHeightCm / 100;

    // In the neutral stance it stands as modelled.
    character::SkinPose placed;
    skin.pose(crawler::neutralPose(rig), placed);
    double worst = 0;
    for (std::size_t i = 0; i < model->vertices.size(); ++i) {
        worst = std::max(worst, math::length(placed.originM + model::skinned(*model, placed.palette, i) -
                                             worldOfModel(vertex(*model, i) - Vec3{0, lift, 0})));
    }
    require(worst < 1e-5, "the neutral stance leaves the Crawler as modelled (worst " +
                              std::to_string(worst * 1000) + " mm)");

    // Walked a second over a floor: its legs where the pose has them.
    const crawler::Pose pose = figurePoses::crawled(rig, 1.0, 100);
    skin.pose(pose, placed);
    require(math::length(placed.originM - pose.position * (1.0 / 25)) < 1e-12,
            "the origin is the body's centre");
    const auto at = [&](const std::string& name, Vec3 modelled) {
        return placed.originM +
               placedAt(placed.palette[static_cast<std::size_t>(model->findJoint(name))], modelled);
    };
    int standing = 0;
    for (std::size_t i = 0; i < crawler::legCount; ++i) {
        const crawler::LegPose& leg = pose.legs[i];
        const std::string id = crawler::legName(i);
        const auto onPose = [&](const char* part, Vec3 world) {
            const std::string name = part + id;
            require(math::length(at(name, joint(*model, name).bind.t) - world * (1.0 / 25)) < 1e-6,
                    "the Crawler's joint " + name + " is where the pose puts it");
        };
        onPose("hip_", leg.hip);
        onPose("femur_", leg.base);
        onPose("tibia_", leg.knee);
        onPose("foot_", leg.foot);
        // The claws from under the ankle to their tips, spread along the surface or curled in by the grip, as
        // the prototype draws them (model: spread along the crawler's +x, glTF +Z).
        const Vec3 an{leg.contactNormal.x, leg.contactNormal.y, 0};
        const Vec3 tn{-an.y, an.x, 0};
        const double ankle = rig.ankleCm * 0.25;
        const double claw = rig.radii.clawLengthCm * 0.25;
        const Vec3 root = leg.ankle - an * (0.25 * ankle);
        const Vec3 contact = joint(*model, "foot_" + id).bind.t;
        for (const auto& [name, e] :
             {std::pair{"clawFore_", 1.0}, std::pair{"clawAft_", -1.0}, std::pair{"clawMid_", 0.0}}) {
            const Vec3 tip = math::lerp(root + tn * (0.3 * e * claw) - an * (0.45 * ankle),
                                        leg.foot + tn * (e * claw), std::clamp(leg.grip, 0.0, 1.0));
            require(math::length(at(name + id, contact + Vec3{0, 0, e * rig.radii.clawLengthCm / 100}) -
                                 tip * (1.0 / 25)) < 1e-6,
                    "the Crawler's claw " + std::string(name) + id + " ends where the pose's grip puts it");
        }
        if (leg.mode == crawler::FootMode::Stance) {
            require(math::length(at("clawMid_" + id, contact) - leg.foot * (1.0 / 25)) < 0.01,
                    "the Crawler's standing foot " + id + " has its middle claw on its contact");
            ++standing;
        }
    }
    require(standing >= 2, "the Crawler stands on two feet at least");

    // The gears turn with the clock: the main one half a turn a cycle (times its drive), a meshing one the
    // other way by the ratio of the teeth.
    require(std::abs(pose.gearTurns) > 0.5, "the Crawler's clock has run");
    const figures::CrawlerLook look;
    const auto turned = [&](const std::string& gear, double turns) {
        const Vec3 pivot = joint(*model, gear).bind.t;
        const Vec3 rim = pivot + Vec3{0, 0.05, 0.03}; // a point in the gear's plane (model x is its axle)
        const double a = 2 * std::numbers::pi * turns;
        // (about the model's -x: the crawler's +z)
        const Vec3 d = rim - pivot;
        const Vec3 expected =
            pivot + Vec3{d.x, d.y * std::cos(a) + d.z * std::sin(a), -d.y * std::sin(a) + d.z * std::cos(a)};
        return math::length(at(gear, rim) - at("body", expected));
    };
    const double half = rig.tuning.body.gearTurnsPerCycle;
    require(turned("gearFront", -half * look.gears[2].drive * pose.gearTurns) < 1e-6,
            "the front gear turns half a turn a gait cycle");
    require(turned("gearPinion", 10.0 / 8 * half * look.gears[3].drive * pose.gearTurns) < 1e-6,
            "the pinion turns the other way, by the ratio of the teeth");
    std::printf("  crawler: %zu triangles, %zu joints; after a second %.2f gait cycles, %d feet standing\n",
                model->triangleCount(), model->joints.size(), pose.gearTurns, standing);
}

} // namespace

int main(int argc, char** argv) try {
    const std::string group = argc > 2 ? argv[2] : "";
    if (group == "batter") {
        batter(argv[1]);
    } else if (group == "crawler") {
        crawlerSkin(argv[1]);
    } else {
        std::fprintf(stderr, "usage: figure_skin_tests <assets> batter|crawler\n");
        return 2;
    }
    std::printf("engine.character.%s-prototype: passed\n", group.c_str());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "engine.character figures FAILED: %s\n", error.what());
    return 1;
}
