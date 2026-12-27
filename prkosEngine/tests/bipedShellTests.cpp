// The section study, fit, live contacts and the two V16 recordings supplied with the design.
#include "figurePoses.hpp"

#include "prkos/character/bipedSkin.hpp"
#include "prkos/character/skinModel.hpp"
#include "prkos/motion/biped/landing.hpp"
#include "prkos/procgen/bipedShell/shell.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
using namespace prkos;
using namespace prkos::biped;
using math::Vec3;
namespace shell = bipedShell;

void require(bool ok, const std::string& message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

Vec3 point(const model::JointMatrix& m, Vec3 p) {
    return {m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7],
            m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]};
}

Vec3 position(const model::Vertex& v) {
    return {v.position[0], v.position[1], v.position[2]};
}

// Read the actual tips in profile. The fan must stay open when editing the mask or hair.
void checkCrest(const model::Model& model, const shell::Measurements& shape) {
    std::array<Vec3, 9> tips{};
    for (const auto& v : model.vertices) {
        const auto j = v.joints[0];
        if (j < boneCount) {
            continue;
        }
        const auto root = model.joints.at(j).bind.t;
        auto& tip = tips.at(j - boneCount);
        const auto p = position(v);
        if (tip.y == 0 || math::length(p - root) > math::length(tip - root)) {
            tip = p;
        }
    }
    const auto z = model.joints.at(Head).bind.t.z;
    require(std::abs((tips.front().z - z) * 100 - shape.crestFront) < .25 &&
                std::abs((z - tips.back().z) * 100 - shape.crestReach) < .25,
            "fan reach in cm");
    for (std::size_t i = 1; i < tips.size(); ++i) {
        const auto gap = tips[i] - tips[i - 1];
        require(gap.z < 0 && std::hypot(gap.y, gap.z) > .05, "crest tips overlap in profile");
    }
}

// V16 gives 2D landmark positions, without rotations, foot soles or item transforms.
// Inject them as solved global pivots in a test pose. Preserve native lateral separation.
// This tests the palette and origin convention without asking the game's different-length
// bones to satisfy the reference reach, or running an extra IK solver.
void cycle(const Body& body, const character::BipedSkin& skin, const std::filesystem::path& file) {
    std::ifstream input(file);
    const auto doc = nlohmann::json::parse(input);
    require(doc.at("frames").size() == 25, "incomplete reference cycle");
    double worst = 0;
    character::SkinPose placed;
    for (const auto& frame : doc.at("frames")) {
        const auto& landmarks = frame.at("landmarks_px");
        auto pose = figurePoses::standing(body, "zero");
        const auto at = [&](const std::string& label) {
            const auto& p = landmarks.at(label);
            return Vec3{p.at(0), p.at(1), 0};
        };
        const auto set = [&](Bone b, const std::string& label) {
            const Vec3 v = at(label) * (100 * pose.unitsPerCm / 180);
            auto& start = pose.bones[b].start;
            start = {v.x, v.y, start.z};
        };
        const auto check = [&](Bone b, const std::string& label) {
            const auto j = skin.binding().jointOf(b);
            Vec3 v = (placed.originM + point(placed.palette.at(j), skin.model().joints.at(j).bind.t)) * 180;
            v.z = 0;
            worst = std::max(worst, math::length(v - at(label)));
        };
        const auto map = [&](auto visit) {
            visit(Pelvis, "hip");
            visit(Spine2, "waist");
            visit(Neck, "chest");
            visit(Head, "neck");
            for (const auto side : sides) {
                const std::string prefix = side == Side::Right ? "near_" : "far_";
                visit(sided(UpperarmR, side), prefix + "shoulder");
                visit(sided(ForearmR, side), prefix + "elbow");
                visit(sided(HandR, side), prefix + "wrist");
                visit(sided(ThighR, side), prefix + "hip");
                visit(sided(ShankR, side), prefix + "knee");
                visit(sided(FootR, side), prefix + "ankle");
            }
        };
        map(set);
        skin.pose(body, pose, placed);
        map(check);
    }
    std::cout << file.filename() << " maximum pivot error " << worst << " px\n";
    require(worst < .1, "reference pivot drift");
}

// A socket may follow the right bone yet float outside its palm. A closed hand
// around the grip subtends a full sphere there. All of it moves rigidly with the hand.
void checkPalms(const Body& body, const model::Model& model) {
    const auto bind = bindPose(body);
    for (const auto side : sides) {
        const auto hand = sided(HandR, side);
        const auto point = bind.attachments[body.heldIndex(side)].grip;
        const auto grip =
            model.joints[Pelvis].bind.t + Vec3{point.z, -point.y, point.x} * (1 / (body.unitsPerCm() * 100));
        double solidAngle = 0;
        for (std::size_t i = 0; i < model.indices.size(); i += 3) {
            const auto& first = model.vertices[model.indices[i]];
            if (first.joints[0] != hand)
                continue;
            const auto ray = [&](std::size_t k) {
                const auto& v = model.vertices[model.indices[i + k]];
                require(v.joints[0] == hand && v.weights[0] == 1, "palm is not rigid");
                return math::normalized(position(v) - grip);
            };
            const auto a = ray(0), b = ray(1), c = ray(2);
            solidAngle += 2 * std::atan2(math::dot(a, math::cross(b, c)),
                                         1 + math::dot(a, b) + math::dot(b, c) + math::dot(c, a));
        }
        require(std::abs(solidAngle - 4 * std::numbers::pi) < .001, "grip outside palm");
    }
}

void native(const Body& body, const character::BipedSkin& skin) {
    const auto& model = skin.model();
    const auto bind = bindPose(body);
    const auto units = body.unitsPerCm() * 100;
    const auto modelPoint = [&](Vec3 p) {
        return model.joints[Pelvis].bind.t + Vec3{p.z, -p.y, p.x} * (1 / units);
    };
    // Track actual mesh vertices, including the ball at the toe hinge, through each pose.
    std::array<std::size_t, pointCount> contacts{};
    for (const auto side : sides) {
        for (const auto p : {HeelR, BallR, TipR}) {
            const auto k = sided(p, side);
            const Vec3 goal = modelPoint(bind.points[k]);
            const auto found = std::ranges::find_if(
                model.vertices, [&](const auto& v) { return math::length(position(v) - goal) < 1e-6; });
            require(found != model.vertices.end(), "missing sole contact");
            contacts[k] = std::size_t(found - model.vertices.begin());
        }
    }
    character::SkinPose placed, item;
    double joints = 0, feet = 0, grips = 0;
    const auto inspect = [&](const Solved& pose) {
        skin.pose(body, pose, placed);
        for (const auto& b : body.skeleton().bones()) {
            const auto& state = pose.bones[b.index];
            const int j = skin.binding().jointOf(b.index);
            const auto world = [&](Vec3 v) {
                return placed.originM + point(placed.palette.at(j), modelPoint(v));
            };
            const auto a = world(bind.bones[b.index].start);
            const auto z = world(bind.bones[b.index].end);
            joints = std::max(joints, math::length(a - state.start * (1 / units)) * 180);
            require(std::abs(math::length(z - a) - math::length(state.end - state.start) / units) < 1e-6,
                    b.id + " changed length");
        }
        for (const auto side : sides) {
            for (const auto p : {HeelR, BallR, TipR}) {
                const auto k = sided(p, side);
                const auto v = placed.originM + model::skinned(model, placed.palette, contacts[k]);
                feet = std::max(feet, math::length(v - pose.points[k] * (1 / units)) * 180);
            }
            const auto k = body.heldIndex(side);
            const auto hand = sided(HandR, side);
            const auto& target = pose.attachments[k];
            const auto handGrip = placed.originM + point(placed.palette[skin.binding().jointOf(hand)],
                                                         modelPoint(bind.attachments[k].grip));
            character::itemPose(target, pose.bones[hand].rotation, units, item);
            const auto itemGrip =
                item.originM + point(item.palette.front(), {0, body.held(side)->gripAtCm / 100, 0});
            for (const auto v : {handGrip, itemGrip}) {
                grips = std::max(grips, math::length(v - target.grip * (1 / units)) * 180);
            }
        }
    };
    inspect(figurePoses::standing(body, "stand", 2500));
    inspect(figurePoses::crouched(body));
    const Tuning tuning;
    const auto impact = landing(tuning, 1100, 1800);
    IdleState idleState;
    for (int i = 0; i <= 24; ++i) {
        const double t = i / 24.;
        inspect(figurePoses::walking(body, t, 35));
        inspect(figurePoses::walking(body, t, 225));
        inspect(figurePoses::swinging(body, t * .65));
        inspect(figurePoses::standing(body, "stride", 0, -180 * t));
        const auto pose =
            idle(body, tuning, idleState, {.timeSeconds = t, .brake = landAt(tuning, t, impact)});
        inspect(solve(body, pose));
    }
    std::cout << "Native maximum errors in px: joints " << joints << ", soles " << feet << ", grips " << grips
              << '\n';
    require(std::max({joints, feet, grips}) < .1, "pose drift");
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 3, "expected skin folder and fixture directory");
    const auto info = character::readSkinInfo(argv[1]);
    const auto design = shell::read(info.folder / "sections.json");
    auto damaged = design;
    damaged.parts.front().rings.clear();
    bool rejected = false;
    try {
        shell::study(damaged);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "empty surface accepted after an edit");
    const auto study = shell::study(design);
    require(design.parts.size() == 63 && study.triangleCount() == 4988, "section study topology");
    require(std::abs(study.highest.y * 180 - 369) < 1e-4 && std::abs(study.lowest.y * 180 + 14) < 1e-4,
            "study scale");
    const Body body(hold(defaultBodySpec(), "bottle", Side::Left));
    const auto m = std::make_shared<const model::Model>(character::skinModel(info, {.body = &body}));
    const character::BipedSkin skin(m, body);
    require(!skin.hasFingers() && skin.crestJoints() == 9 && m->joints.size() == boneCount + 9 &&
                skin.binding().unmatchedBones().empty(),
            "skin joints");
    checkPalms(body, *m);
    checkCrest(*m, design.cm);
    require(m->parts.size() == 10 && m->images.empty(), "one batch per palette colour and no decals");
    require(std::abs(m->lowest.y) < 1e-6, "soles on floor");
    for (const auto& v : m->vertices) {
        double sum = 0;
        for (std::size_t i = 0; i < 4; i++) {
            require(v.joints[i] < m->joints.size() && v.weights[i] >= 0, "invalid influence");
            sum += v.weights[i];
        }
        require(std::abs(sum - 1) < 1e-6, "weights do not add up to one");
    }
    for (const auto& dimension : shell::dimensions) {
        const auto member = dimension.value;
        for (const float direction : {-1.f, 1.f}) {
            auto shape = design.cm;
            shape.*member *= 1 + direction * shell::editLimit;
            const auto edited = shell::build(body, design, shape);
            checkCrest(edited, shape);
            if (member == &shell::Measurements::handLength || member == &shell::Measurements::handWidth) {
                checkPalms(body, edited);
            }
            for (std::size_t i = 0; i < m->joints.size(); ++i) {
                const auto& joint = m->joints[i];
                // The roots of the nine blades sit on the adjusted mask. The body and hand
                // pivots stay fixed, including for edits that resize the head shell.
                const bool maskEdit =
                    member == &shell::Measurements::maskHeight || member == &shell::Measurements::maskDepth;
                if (maskEdit && joint.name.starts_with("crest")) {
                    require(edited.joints.at(i).parent == Head, "crest detached from head");
                } else {
                    require(joint.bind == edited.joints.at(i).bind,
                            std::string(dimension.key) + " moved " + joint.name);
                }
            }
            require(!std::ranges::equal(m->vertices, edited.vertices, {}, position, position),
                    std::string("ineffective control: ") + dimension.key);
            // Check the physical units of the crown and brow after each independent edit.
            double width = 0;
            for (const auto& v : edited.vertices) {
                if (v.joints[0] == Head && v.weights[0] == 1) {
                    width = std::max(width, std::abs(position(v).x) * 200);
                }
            }
            require(std::abs(width - shape.maskWidth) < .001, "mask width in cm");
            require(std::abs(edited.highest.y * 100 - 175 - shape.crestHeight) < .001, "crest height in cm");
            shape.*member *= 1 + direction * .5f;
            require(std::ranges::equal(edited.vertices, shell::build(body, design, shape).vertices, {},
                                       position, position),
                    "edit exceeded five percent");
        }
    }
    for (const char* cycleName : {"walk.json", "sprint.json"}) {
        cycle(body, skin, std::filesystem::path(argv[2]) / cycleName);
    }
    native(body, skin);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
