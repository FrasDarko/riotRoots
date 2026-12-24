// Characters (prkos/character): a skin made on the body's skeleton stands undeformed in its bind pose and
// follows the rig in any other; a model in another stance is turned into the rig's; fingers curl and the
// crest sweeps; an item lies along its attachment; skins are found on disk by their folders, and their models
// read from files or made by the generators they name pass the same checks.
#include "figurePoses.hpp"
#include "prkos/character/bipedSkin.hpp"
#include "prkos/character/skinModel.hpp"

#include "prkos/character/skins.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos;
using math::Vec3;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
Vec3 bindOf(const model::Model& m, const char* joint) {
    return m.joints[static_cast<std::size_t>(m.findJoint(joint))].bind.t;
}
// A model point in the world's axes (metres): the model faces +Z, the world +x; up is +Y and -y.
Vec3 worldOfModel(Vec3 v) {
    return {v.z, -v.y, v.x};
}
Vec3 vertex(const model::Model& m, std::size_t i) {
    return {m.vertices[i].position[0], m.vertices[i].position[1], m.vertices[i].position[2]};
}

// A two-bone arm modelled hanging straight down from a shoulder at (0.2, 1.4, 0), for a rig whose bind pose
// holds it 45 degrees out: joints named like the body's left arm, and one vertex in the middle of each bone.
model::Model hangingArm() {
    model::Model m;
    const auto joint = [&](const char* name, int parent, Vec3 at) {
        model::Joint j;
        j.name = name;
        j.parent = parent;
        j.bind = math::Affine::translation(at);
        j.inverseBind = math::Affine::translation(-at);
        m.joints.push_back(j);
    };
    joint("upperarm_L", -1, {0.2, 1.4, 0});
    joint("forearm_L", 0, {0.2, 1.4 - 0.277, 0});
    joint("hand_L", 1, {0.2, 1.4 - 0.277 - 0.267, 0});
    for (const int j : {0, 1}) {
        model::Vertex v;
        const Vec3 mid = (m.joints[static_cast<std::size_t>(j)].bind.t +
                          m.joints[static_cast<std::size_t>(j) + 1].bind.t) *
                         0.5;
        v.position = {static_cast<float>(mid.x), static_cast<float>(mid.y), static_cast<float>(mid.z)};
        v.joints = {static_cast<std::uint8_t>(j), 0, 0, 0};
        m.vertices.push_back(v);
    }
    return m;
}

} // namespace

int main(int argc, char** argv) try {
    const biped::Body body(biped::defaultBodySpec());
    const rig::Solved bind = biped::bindPose(body);
    const double unitsPerMetre = body.unitsPerCm() * 100;

    // A model in another stance: its bones are turned onto the rig's, its joints put on the rig's.
    {
        const model::Model arm = hangingArm();
        const character::SkinBinding fitted(arm, body.skeleton(), bind);
        character::SkinPose placed;
        fitted.pose(bind, unitsPerMetre, {}, placed);
        const Vec3 shoulder = bind.bones[biped::UpperarmL].start * (1 / unitsPerMetre) - placed.originM;
        const Vec3 elbow = bind.bones[biped::ForearmL].start * (1 / unitsPerMetre) - placed.originM;
        const Vec3 wrist = bind.bones[biped::HandL].start * (1 / unitsPerMetre) - placed.originM;
        require(math::length(model::skinned(arm, placed.palette, 0) - (shoulder + elbow) * 0.5) < 1e-3,
                "a bone modelled in another stance lies along the rig's bone");
        require(math::length(model::skinned(arm, placed.palette, 1) - (elbow + wrist) * 0.5) < 1e-3,
                "and so does the next one down the chain");
        require(fitted.jointOf(biped::ForearmL) == 1 && fitted.boneOf(2) == biped::HandL &&
                    fitted.unmatchedBones().size() == 19,
                "joints and bones are matched by name");
        const character::SkinBinding unfitted(arm, body.skeleton(), bind,
                                              {.jointOfBone = {}, .fitDirections = false});
        unfitted.pose(bind, unitsPerMetre, {}, placed);
        require(math::length(model::skinned(arm, placed.palette, 0) - (shoulder + elbow) * 0.5) > 0.05,
                "without the fit the model keeps its own stance");
        // Renamed joints are found through the options.
        model::Model renamed = arm;
        renamed.joints[1].name = "lowerarm_l";
        const character::SkinBinding mapped(
            renamed, body.skeleton(), bind,
            {.jointOfBone = {{"forearm_L", "lowerarm_l"}}, .fitDirections = true});
        require(mapped.jointOf(biped::ForearmL) == 1,
                "a joint with another name is matched through the options");
    }

    // An item lies along its attachment, from its start.
    {
        biped::Pose pose;
        pose.joints = biped::namedPose("raiseRight");
        pose.root = {250, 100, 0};
        const biped::Solved solved = biped::solve(body, pose);
        const rig::AttachmentState& bat =
            solved.attachments[static_cast<std::size_t>(body.attachment("bat"))];
        const character::SkinPose placed =
            character::itemPose(bat, solved.bones[biped::HandR].rotation, unitsPerMetre);
        model::Model stick;
        stick.joints.push_back({"root", -1, {}, {}});
        model::Vertex tip;
        tip.position = {0, 0.84f, 0};
        stick.vertices.push_back(tip);
        require(math::length(placed.originM + model::skinned(stick, placed.palette, 0) -
                             bat.end * (1 / unitsPerMetre)) < 1e-6,
                "an item's +Y runs from the attachment's start to its end");
    }

    if (argc > 1) {
        // The skins on disk.
        const std::filesystem::path assets = argv[1];
        const auto skins = character::listSkins(assets / "characters/batter/skins");
        require(!skins.empty(), "the batter has at least one skin on disk");
        require(character::listSkins(assets / "characters/nobody/skins").empty(),
                "a missing folder has no skins");
        for (const character::SkinInfo& info : skins) {
            const auto model =
                std::make_shared<const model::Model>(character::skinModel(info, {.body = &body}));
            const character::BipedSkin skin(model, body,
                                            {.jointOfBone = info.jointOfBone, .fitDirections = true});
            require(skin.binding().unmatchedBones().empty(), info.id + ": every bone has a joint");
            // The model's joint for a name the body uses, as the descriptor renames it.
            const auto jointNamed = [&](const std::string& name) {
                const auto renamed = info.jointOfBone.find(name);
                const int j = model->findJoint(renamed != info.jointOfBone.end() ? renamed->second : name);
                require(j >= 0, info.id + ": no joint for " + name);
                return j;
            };
            const auto owners = skin.shadowJoints();
            const auto owner = [&](const std::string& name) {
                return owners.at(std::size_t(jointNamed(name)));
            };
            require(owners.size() == model->joints.size() && owner("head") == jointNamed("head") &&
                        owner("neck") == jointNamed("head") && owner("pelvis") == jointNamed("pelvis"),
                    info.id + ": the head and pelvis need independent shadow capsules");
            for (const auto bone : {"spine1", "spine2", "spine3", "clavicle_L", "clavicle_R"}) {
                require(owner(bone) == jointNamed("spine2"), info.id + ": disconnected chest shadow");
            }
            for (const std::string side : {"_L", "_R"}) {
                for (const std::string bone : {"upperarm", "forearm", "hand", "thigh", "shank", "foot"}) {
                    require(owner(bone + side) == jointNamed(bone + side),
                            info.id + ": missing limb shadow " + bone + side);
                }
                require(owner("toes" + side) == jointNamed("foot" + side),
                        info.id + ": toes need to follow the foot shadow");
                if (skin.hasFingers()) {
                    for (const std::string finger : {"thumb", "index", "middle", "ring", "pinky"}) {
                        for (int k = 1; k <= 3; ++k) {
                            require(owner(finger + std::to_string(k) + side) == jointNamed("hand" + side),
                                    info.id + ": fingers need to follow the hand shadow");
                        }
                    }
                }
            }
            // What the descriptor hides is not in the model.
            for (const model::Part& part : model->parts) {
                for (const std::string& pattern : info.hide) {
                    require(pattern.back() != '*' ||
                                part.name.rfind(pattern.substr(0, pattern.size() - 1), 0) != 0,
                            info.id + ": the part " + part.name + " is hidden by " + pattern);
                }
            }

            // In the bind pose the skin stands as modelled, pelvis on the rig's root.
            biped::Pose aPose;
            aPose.joints[biped::UpperarmR] = aPose.joints[biped::UpperarmL] = {0, 45, 0};
            aPose.curl = {0.0, 0.0};
            const biped::Body emptyHanded(biped::release(body.spec(), biped::Side::Right));
            const biped::Solved atBind =
                biped::solve(emptyHanded, aPose, {.cheat = {}, .rhythm = false, .limits = false});
            character::SkinPose placed;
            skin.pose(emptyHanded, atBind, placed);
            const Vec3 pelvis = bindOf(*model, "pelvis");
            double worst = 0;
            for (std::size_t i = 0; i < model->vertices.size(); ++i) {
                worst = std::max(worst, math::length(model::skinned(*model, placed.palette, i) -
                                                     worldOfModel(vertex(*model, i) - pelvis)));
            }
            // (a model made on the rig; one made elsewhere is fitted to it, and moves)
            require(!info.jointOfBone.empty() || worst < 2e-3,
                    info.id + ": the bind pose leaves the skin as modelled (worst " +
                        std::to_string(worst * 1000) + " mm)");

            // In any pose every joint is on its bone, and the skin stays in one piece around it.
            biped::Pose stride;
            stride.joints = biped::namedPose("stride");
            stride.root = {1000, 400, 5};
            stride.yawDeg = -180;
            const biped::Solved moving = biped::solve(body, stride);
            skin.pose(body, moving, placed);
            require(math::length(placed.originM - Vec3{40, 16, 0.2}) < 1e-9,
                    info.id + ": the origin is the root, in metres");
            // In a spread of poses (the bind pose, standing, a frame of her gait, her swing, crouched)
            // every joint of a bone is on it.
            const biped::Solved spread[] = {atBind,
                                            figurePoses::standing(body, "stand"),
                                            figurePoses::walking(body, 0.9, 35),
                                            figurePoses::swinging(body, 0.38),
                                            figurePoses::crouched(body),
                                            moving};
            const char* const spreadNames[] = {"bind", "stand", "gait", "swing", "crouch", "stride"};
            double worstOnBone = 0;
            for (std::size_t p = 0; p < std::size(spread); ++p) {
                const biped::Body& who = p == 0 ? emptyHanded : body;
                character::SkinPose posed;
                skin.pose(who, spread[p], posed);
                double worstHere = 0;
                for (int b = 0; b < biped::boneCount; ++b) {
                    const auto joint = static_cast<std::size_t>(skin.binding().jointOf(b));
                    const auto& row = posed.palette[joint];
                    const Vec3 at = model->joints[joint].bind.t;
                    const Vec3 now{row[0] * at.x + row[1] * at.y + row[2] * at.z + row[3],
                                   row[4] * at.x + row[5] * at.y + row[6] * at.z + row[7],
                                   row[8] * at.x + row[9] * at.y + row[10] * at.z + row[11]};
                    worstHere =
                        std::max(worstHere, math::length(posed.originM + now -
                                                         spread[p].bones[static_cast<std::size_t>(b)].start *
                                                             (1 / unitsPerMetre)));
                }
                require(worstHere < 1e-5, info.id + ": in the " + spreadNames[p] +
                                              " pose every joint is on its bone (worst " +
                                              std::to_string(worstHere * 1000) + " mm)");
                worstOnBone = std::max(worstOnBone, worstHere);
            }
            Vec3 lo{1e9, 1e9, 1e9};
            Vec3 hi{-1e9, -1e9, -1e9};
            for (std::size_t i = 0; i < model->vertices.size(); ++i) {
                const Vec3 p = model::skinned(*model, placed.palette, i);
                for (std::size_t k = 0; k < 3; ++k) {
                    lo[k] = std::min(lo[k], p[k]);
                    hi[k] = std::max(hi[k], p[k]);
                }
            }
            require(hi.y - lo.y > 1.2 && hi.y - lo.y < 2.1 && hi.x - lo.x < 1.6 && hi.z - lo.z < 1.2,
                    info.id + ": the posed skin is still the size of a person");

            // Fingers curl with the pose, and close round what the hand holds; the crest sweeps.
            if (skin.hasFingers()) {
                const auto tipOf = [&](const biped::Body& who, const biped::Pose& pose, const char* joint) {
                    character::SkinPose p;
                    skin.pose(who, biped::solve(who, pose), p);
                    const auto j = static_cast<std::size_t>(jointNamed(joint));
                    const auto& row = p.palette[j];
                    const Vec3 at = model->joints[j].bind.t;
                    return Vec3{row[0] * at.x + row[1] * at.y + row[2] * at.z + row[3],
                                row[4] * at.x + row[5] * at.y + row[6] * at.z + row[7],
                                row[8] * at.x + row[9] * at.y + row[10] * at.z + row[11]};
                };
                biped::Pose flat = stride;
                flat.curl = {0.0, 0.0};
                biped::Pose curled = stride;
                curled.curl = {1.0, 1.0};
                const double leftMoved =
                    math::length(tipOf(body, flat, "middle3_L") - tipOf(body, curled, "middle3_L"));
                require(leftMoved > 0.01 && leftMoved < 0.09, info.id + ": an empty hand's fingers curl (" +
                                                                  std::to_string(leftMoved * 100) + " cm)");
                require(math::length(tipOf(body, flat, "middle3_R") - tipOf(body, curled, "middle3_R")) <
                            1e-9,
                        info.id + ": a hand that holds something stays closed whatever the curl");
                require(math::length(tipOf(body, flat, "middle3_R") - tipOf(emptyHanded, flat, "middle3_R")) >
                            0.02,
                        info.id + ": and is more closed than a flat hand");
            }
            if (skin.crestJoints() > 0) {
                biped::Pose swept = stride;
                swept.hairBend = 15;
                character::SkinPose a;
                character::SkinPose b;
                skin.pose(body, moving, a);
                skin.pose(body, biped::solve(body, swept), b);
                const auto j = static_cast<std::size_t>(jointNamed("crest1"));
                require(a.palette[j] != b.palette[j] &&
                            a.palette[static_cast<std::size_t>(jointNamed("head"))] ==
                                b.palette[static_cast<std::size_t>(jointNamed("head"))],
                        info.id + ": the crest sweeps and the head does not");
            }
            std::printf(
                "  skin %s (%s): %zu triangles, fingers %s, crest joints %d, bind pose within %.2f mm\n",
                info.id.c_str(), info.label.c_str(), model->triangleCount(), skin.hasFingers() ? "yes" : "no",
                skin.crestJoints(), worst * 1000);
            std::printf("    %zu joints, %zu parts, joints within %.4f mm of their bones in all poses\n",
                        model->joints.size(), model->parts.size(), worstOnBone * 1000);
        }
        for (const character::SkinInfo& info : character::listSkins(assets / "items/bat/skins")) {
            const model::Model bat = character::skinModel(info, {.body = &body});
            require(bat.joints.size() == 1 && std::abs(bat.highest.y - 0.84) < 0.02 &&
                        std::abs(bat.lowest.y) < 0.01,
                    "bat skin " + info.id + ": 84 cm along +Y from the knob");
        }
    }

    std::printf("engine.character.skins: passed\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "engine.character.skins FAILED: %s\n", error.what());
    return 1;
}
